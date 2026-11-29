// SPDX-License-Identifier: Apache-2.0
#pragma once

// Diagnostic builds only: no fault configuration is compiled into normal builds.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nixl::testing {

class CmxFaultMask {
public:
    explicit CmxFaultMask(std::string manifest) : manifest_(std::move(manifest)) { reload(); }

    // Default remains EXISTS masking; GET mode leaves queries unchanged and
    // injects a terminal failure into the host retrieve callback instead.
    bool
    getPhase() const {
        const char *phase = std::getenv("NIXL_CMX_FAULT_PHASE");
        return phase && std::strcmp(phase, "get") == 0;
    }

    // Called once per NIXL query/prepare batch, not once per object.
    void refresh() {
        std::lock_guard<std::mutex> guard(mutex_);
        reload();
    }

    // A true return replaces an actual positive EXIST response with NOT_FOUND.
    bool maskExists(const std::string &key, bool present) {
        std::lock_guard<std::mutex> guard(mutex_);
        auto it = entries_.find(key);
        if (!present || it == entries_.end()) return false;
        if (it->second.grace > 0) {
            --it->second.grace;
            trace("pass_exists", key);
            return false;
        }
        trace(getPhase() ? "armed_get" : "missing_exists", key);
        return !getPhase();
    }

    bool blockRead(const std::string &key) {
        std::lock_guard<std::mutex> guard(mutex_);
        auto it = entries_.find(key);
        // The grace lookup must not allow a GET to recover the virtually lost data.
        return it != entries_.end() && it->second.grace == 0;
    }

    void beginWrite(const void *request, std::vector<std::string> keys) {
        std::lock_guard<std::mutex> guard(mutex_);
        reload();
        if (!entries_.empty()) writes_[request] = {generation_, std::move(keys)};
    }

    void finishWrite(const void *request, bool success) {
        std::lock_guard<std::mutex> guard(mutex_);
        reload();
        auto it = writes_.find(request);
        if (it == writes_.end()) return;
        if (success && it->second.generation == generation_) {
            for (const auto &key : it->second.keys) {
                auto entry = entries_.find(key);
                if (entry == entries_.end()) continue;
                trace("restored_put", key);
                if (entry->second.repeat) {
                    entry->second.grace = 0;
                    trace("rearmed_loss", key);
                } else {
                    entries_.erase(entry);
                }
            }
        }
        writes_.erase(it);
    }

private:
    struct Entry {
        int grace;
        bool repeat;
    };

    struct Write {
        std::string generation;
        std::vector<std::string> keys;
    };

    void reload() {
        if (manifest_.empty()) return;
        std::ifstream in(manifest_);
        std::string label, generation;
        if (!(in >> label >> generation) || label != "generation")
            throw std::runtime_error("Invalid CMX fault manifest header");
        if (generation == generation_) return;
        std::unordered_map<std::string, Entry> entries;
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            std::string key, mode, extra;
            int grace;
            if (!(row >> key >> grace) || grace < 0 || key.empty() || key.size() % 2 ||
                key.find_first_not_of("0123456789abcdef") != std::string::npos)
                throw std::runtime_error("Invalid CMX fault manifest entry");
            row >> mode;
            if ((!mode.empty() && mode != "repeat") || (row >> extra) ||
                !entries.emplace(key, Entry{grace, mode == "repeat"}).second)
                throw std::runtime_error("Invalid CMX fault manifest entry");
        }
        entries_ = std::move(entries);
        generation_ = std::move(generation);
    }

    void trace(const char *event, const std::string &key) const {
        const char *enabled = std::getenv("NIXL_CMX_FAULT_TRACE");
        if (enabled && std::strcmp(enabled, "0") == 0) return;
        std::fprintf(stderr, "NIXL_CMX_FAULT %s generation=%s key=%s\n", event,
                     generation_.c_str(), key.c_str());
    }

    std::string manifest_;
    std::string generation_;
    std::mutex mutex_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<const void *, Write> writes_;
};

} // namespace nixl::testing
