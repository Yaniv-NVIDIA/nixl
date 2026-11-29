// SPDX-License-Identifier: Apache-2.0
#include "doca_memos_entry_results.h"
#include <cassert>
#include <thread>
#include <vector>

int
main() {
    // Three original descriptors: the middle object has three physical tasks.
    nixlDocaMemosEntryResults results({0, 1, 1, 1, 2}, 3);
    results.complete(1, NIXL_ERR_BACKEND);
    assert(results.take().empty()); // The other fragments still own buffers.
    results.complete(0, NIXL_SUCCESS);
    auto events = results.take();
    assert(events.size() == 1 && events.front().first == 0 &&
           events.front().second == NIXL_SUCCESS);
    results.complete(3, NIXL_SUCCESS);
    results.complete(2, NIXL_SUCCESS);
    results.complete(4, NIXL_SUCCESS);
    events = results.take();
    assert(events.size() == 2 && events[0].first == 1 && events[0].second == NIXL_ERR_BACKEND);
    assert(events[1].first == 2 && events[1].second == NIXL_SUCCESS);
    assert(results.take().empty());
    results.complete(4, NIXL_SUCCESS); // Never emit duplicate events.
    assert(results.take().empty());

    nixlDocaMemosEntryResults cancelled({0, 0, 1, 2}, 3);
    cancelled.complete(0, NIXL_SUCCESS);
    cancelled.failUnsubmitted(1, NIXL_ERR_BACKEND);
    events = cancelled.take();
    assert(events.size() == 3);
    for (const auto &event : events) {
        assert(event.second == NIXL_ERR_BACKEND);
    }

    nixlDocaMemosEntryResults concurrent({0, 0, 1, 1}, 2);
    std::vector<std::thread> threads;
    for (size_t i = 0; i < 4; ++i) {
        threads.emplace_back([&, i] { concurrent.complete(i, NIXL_SUCCESS); });
    }
    for (auto &thread : threads) {
        thread.join();
    }
    assert(concurrent.take().size() == 2);
    concurrent.reset();
    for (size_t i = 0; i < 4; ++i) {
        concurrent.complete(i, NIXL_SUCCESS);
    }
    assert(concurrent.take().size() == 2);
}
