// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nixl_types.h"
#include <algorithm>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

// DOCA callbacks identify physical tasks. NIXL #1274 events identify original
// descriptors. A descriptor settles only when all of its physical tasks settle.
class nixlDocaMemosEntryResults {
public:
    using Events = std::deque<std::pair<size_t, nixl_status_t>>;

    nixlDocaMemosEntryResults(std::vector<size_t> task_to_entry, size_t entry_count)
        : taskToEntry_(std::move(task_to_entry)),
          completed_(taskToEntry_.size(), false),
          remaining_(entry_count, 0),
          statuses_(entry_count, NIXL_SUCCESS) {
        for (size_t entry : taskToEntry_) {
            ++remaining_.at(entry);
        }
    }

    void
    reset() {
        std::lock_guard<std::mutex> guard(mutex_);
        std::fill(completed_.begin(), completed_.end(), false);
        std::fill(remaining_.begin(), remaining_.end(), 0);
        std::fill(statuses_.begin(), statuses_.end(), NIXL_SUCCESS);
        events_.clear();
        for (size_t entry : taskToEntry_) {
            ++remaining_[entry];
        }
    }

    void
    complete(size_t task, nixl_status_t status) {
        std::lock_guard<std::mutex> guard(mutex_);
        completeLocked(task, status);
    }

    // Unsubmitted tasks have no callback. Submitted tasks retain their normal
    // callback ownership, even when cancellation or submission failure occurs.
    void
    failUnsubmitted(size_t first, nixl_status_t status) {
        std::lock_guard<std::mutex> guard(mutex_);
        for (size_t task = first; task < taskToEntry_.size(); ++task) {
            completeLocked(task, status);
        }
    }

    Events
    take() {
        std::lock_guard<std::mutex> guard(mutex_);
        Events out;
        out.swap(events_);
        return out;
    }

private:
    void
    completeLocked(size_t task, nixl_status_t status) {
        if (completed_.at(task)) {
            return;
        }
        completed_[task] = true;
        size_t entry = taskToEntry_[task];
        if (status != NIXL_SUCCESS && statuses_[entry] == NIXL_SUCCESS) {
            statuses_[entry] = status;
        }
        if (--remaining_[entry] == 0) {
            events_.emplace_back(entry, statuses_[entry]);
        }
    }

    std::mutex mutex_;
    std::vector<size_t> taskToEntry_;
    std::vector<bool> completed_;
    std::vector<size_t> remaining_;
    std::vector<nixl_status_t> statuses_;
    Events events_;
};
