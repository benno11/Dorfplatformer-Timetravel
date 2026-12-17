#pragma once
#include <algorithm>
#include <cstdint>

// One immediate step on press; after the long-press delay, deliver exactly
// 15 further steps per second independently of frame rate or OS key repeat.
class ResizeHoldRepeat {
    static constexpr std::uint64_t delayMs = 350;
    static constexpr std::uint64_t rate = 15;
    std::uint64_t start_ = 0, delivered_ = 0;
    bool active_ = false;
public:
    void start(std::uint64_t now) { start_ = now; delivered_ = 0; active_ = true; }
    void cancel() { active_ = false; }
    int poll(std::uint64_t now) {
        if (!active_ || now < start_ || now - start_ < delayMs) return 0;
        const auto due = 1 + (now - start_ - delayMs) * rate / 1000;
        const auto count = due > delivered_ ? due - delivered_ : 0;
        delivered_ = std::max(delivered_, due);
        // No resize can change by more than 400 tiles, even after a stalled frame.
        return static_cast<int>(std::min<std::uint64_t>(count, 400));
    }
};
