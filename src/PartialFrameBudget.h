#pragma once
#include <algorithm>
#include <cstdint>

namespace PartialFrameBudget {
using Tick = std::uint64_t;
inline constexpr Tick fallbackInterval = 1000000000ULL / 60;
inline constexpr Tick maxPresentReserve = 2000000ULL;

// Reserve a little time for the mandatory compositor, touch controls and present.
// Unlimited rendering uses a 60 Hz work budget, but stays uncapped.
constexpr Tick workInterval(Tick interval) {
    if (!interval) interval = fallbackInterval;
    return interval - std::min(maxPresentReserve, interval / 8);
}

// Cooperative CPU deadline: once a checkpoint misses the budget, admit no more
// optional work. Never interrupt SDL or present with a texture target active.
class Deadline {
    bool active_;
    bool truncated_ = false;
    Tick started_;
    Tick work_;
public:
    constexpr Deadline(bool active, Tick started, Tick interval)
        : active_(active), started_(started), work_(workInterval(interval)) {}

    template<class Clock> bool allow(Clock&& clock) {
        if (!active_) return true; // Normal mode never samples the clock.
        if (truncated_) return false;
        const Tick now = clock();
        if (now >= started_ && now - started_ >= work_) {
            truncated_ = true;
            return false;
        }
        return true;
    }

    bool truncated() const { return truncated_; }
};
}
