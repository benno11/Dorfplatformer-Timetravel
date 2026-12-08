#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace ScoreSystem {
inline constexpr int kMaxGainPerSecond = 1200;

// Keep sub-point timing across frames, but never bank unused whole points.
// Pauses and stalls cannot create a burst of accumulated score credit.
class PayoutLimiter {
public:
    int budget(double seconds) {
        if (!std::isfinite(seconds) || seconds <= 0) return 0;
        const double credit = fractional + std::min(seconds, 1.0) * kMaxGainPerSecond;
        // Treat tiny floating-point errors at an integer boundary as exact,
        // so e.g. 144 frames still pay precisely 1200 points in one second.
        const int points = (int)std::floor(credit + 1e-9);
        fractional = std::max(0.0, credit - points);
        return points;
    }
    void reset() { fractional = 0; }
private:
    double fractional = 0;
};

struct PayoutStep {
    int points = 0;
    bool playSound = false;
};

class PayoutAnimation {
public:
    PayoutStep advance(int pending, double seconds) {
        if (pending <= 0 || !std::isfinite(seconds) || seconds <= 0) return {};
        const double step = std::min(seconds, 1.0);
        soundCooldown = std::max(0.0, soundCooldown - step);
        PayoutStep result;
        result.points = std::min(pending, limiter.budget(step));
        if (result.points > 0 && soundCooldown <= 0) {
            result.playSound = true;
            soundCooldown = 0.08; // A tally tick, not a new overlapping sound every frame.
        }
        return result;
    }
    void reset() { *this = {}; }
private:
    PayoutLimiter limiter;
    double soundCooldown = 0;
};

inline int addPoints(int& score, int points) {
    score = std::max(0, score);
    const int awarded = std::min(std::max(0, points), std::numeric_limits<int>::max() - score);
    score += awarded;
    return awarded;
}

class CompletionTally {
public:
    void start(int coins, float elapsedSeconds) {
        *this = {};
        coinBonus = static_cast<int>(std::min<long long>(
            std::numeric_limits<int>::max(), std::max(0LL, static_cast<long long>(coins)) * 10));
        // Preserve the original four minute bands, without a division loop.
        if (std::isfinite(elapsedSeconds) && elapsedSeconds >= 0 && elapsedSeconds < 240) {
            constexpr int timeBonuses[] = {10000, 2000, 400, 80};
            timeBonus = timeBonuses[static_cast<int>(elapsedSeconds / 60.0f)];
        }
    }

    bool finished() const { return coinBonus == 0 && timeBonus == 0; }

    bool advance(int& score, double seconds) {
        if (finished()) return false;
        const int pending = static_cast<int>(std::min<long long>(
            std::numeric_limits<int>::max(), static_cast<long long>(coinBonus) + timeBonus));
        const auto step = animation.advance(pending, seconds);
        if (step.points == 0) return false;
        const int coinsPaid = std::min(coinBonus, step.points);
        coinBonus -= coinsPaid;
        timeBonus -= step.points - coinsPaid;
        const int awarded = addPoints(score, step.points);
        addPoints(accountedScore, awarded);
        return awarded > 0 && step.playSound;
    }

    int remainingCoins() const { return coinBonus; }
    int remainingTime() const { return timeBonus; }
    int totalAwarded() const { return accountedScore; }

private:
    PayoutAnimation animation;
    int coinBonus = 0;
    int timeBonus = 0;
    int accountedScore = 0;
};
}
