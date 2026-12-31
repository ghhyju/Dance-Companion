#pragma once
#include "DanceCore.h"
#include <array>
#include <atomic>

namespace dance {
// One audio-thread producer, one message-thread consumer. No locks or allocation.
// Latest stamped fields preserve the final state even if a burst fills the queue.
class MidiActions {
public:
    void push(Note action) {
        if (action.move < 0 && action.visible < 0) return;
        const auto stamp = ++serial;
        if (action.move >= 0)
            latestMove.store((stamp << 16) | static_cast<uint64_t>(action.move + 1) | (action.mirror ? 512u : 0u), std::memory_order_release);
        if (action.visible >= 0)
            latestVisible.store((stamp << 16) | static_cast<uint64_t>(action.visible + 1), std::memory_order_release);
        const auto write = head.load(std::memory_order_relaxed);
        if (write - tail.load(std::memory_order_acquire) == capacity) return;
        entries[write % capacity] = {action, stamp};
        head.store(write + 1, std::memory_order_release);
    }
    template <typename Apply> void drain(Apply apply) {
        const auto deliver = [&](Note action, uint64_t stamp) {
            if (action.move >= 0) {
                if (stamp <= appliedMove) action.move = -1;
                else appliedMove = stamp;
            }
            if (action.visible >= 0) {
                if (stamp <= appliedVisible) action.visible = -1;
                else appliedVisible = stamp;
            }
            if (action.move >= 0 || action.visible >= 0) apply(action);
        };
        auto read = tail.load(std::memory_order_relaxed);
        const auto end = head.load(std::memory_order_acquire);
        while (read != end) {
            const auto event = entries[read % capacity];
            ++read;
            deliver(event.action, event.stamp);
        }
        tail.store(read, std::memory_order_release);
        const auto move = latestMove.load(std::memory_order_acquire);
        const auto visible = latestVisible.load(std::memory_order_acquire);
        deliver({static_cast<int>(move & 511u) - 1, (move & 512u) != 0, -1}, move >> 16);
        deliver({-1, false, static_cast<int>(visible & 3u) - 1}, visible >> 16);
    }
private:
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static constexpr uint64_t capacity = 4096;
    struct Entry { Note action; uint64_t stamp = 0; };
    std::array<Entry, capacity> entries{};
    std::atomic<uint64_t> head{0}, tail{0}, latestMove{0}, latestVisible{0};
    uint64_t serial = 0, appliedMove = 0, appliedVisible = 0;
};
}
