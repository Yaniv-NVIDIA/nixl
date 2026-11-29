// SPDX-License-Identifier: Apache-2.0
#include "doca_memos_test_faults.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <unistd.h>

int main() {
    auto path = std::filesystem::temp_directory_path() /
                ("nixl-cmx-fault-" + std::to_string(getpid()));
    auto arm = [&](const char *generation, int grace, bool repeat = false) {
        std::ofstream out(path);
        out << "generation " << generation << "\naabb " << grace << (repeat ? " repeat" : "") << '\n';
    };
    arm("one", 1);
    nixl::testing::CmxFaultMask mask(path.string());
    assert(!mask.maskExists("aabb", true)); // Optimistic lookup.
    assert(mask.maskExists("aabb", true));  // Absent before retrieval.
    assert(mask.blockRead("aabb"));
    assert(!mask.maskExists("ccdd", true));
    int failed = 0;
    mask.beginWrite(&failed, {"aabb"});
    mask.finishWrite(&failed, false);
    assert(mask.maskExists("aabb", true));
    int old = 0;
    mask.beginWrite(&old, {"aabb"});
    arm("two", 0);
    mask.refresh();
    assert(mask.maskExists("aabb", true));
    mask.finishWrite(&old, true); // An old PUT cannot clear a newly armed loss.
    assert(mask.blockRead("aabb"));
    int committed = 0;
    mask.beginWrite(&committed, {"aabb"});
    mask.finishWrite(&committed, true);
    assert(!mask.maskExists("aabb", true));
    assert(!mask.blockRead("aabb"));
    arm("three", 0);
    mask.refresh();
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
        threads.emplace_back([&] { assert(mask.maskExists("aabb", true)); });
    for (auto &thread : threads) thread.join();
    // A genuine negative response never becomes a positive response.
    assert(!mask.maskExists("ccdd", false));
    arm("repeat", 0, true);
    mask.refresh();
    assert(mask.maskExists("aabb", true));
    mask.beginWrite(&committed, {"aabb"});
    mask.finishWrite(&committed, true);
    assert(mask.maskExists("aabb", true));
    setenv("NIXL_CMX_FAULT_PHASE", "get", 1);
    arm("get", 1);
    mask.refresh();
    assert(!mask.maskExists("aabb", true));
    assert(!mask.maskExists("aabb", true)); // EXISTS stays real/positive.
    assert(mask.blockRead("aabb"));
    mask.beginWrite(&committed, {"aabb"});
    mask.finishWrite(&committed, true);
    assert(!mask.blockRead("aabb"));
    unsetenv("NIXL_CMX_FAULT_PHASE");
    std::filesystem::remove(path);
    nixl::testing::CmxFaultMask disabled("");
    assert(!disabled.maskExists("aabb", true));
}
