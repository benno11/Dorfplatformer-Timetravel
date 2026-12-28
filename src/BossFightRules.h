#pragma once
#include "BossTeleport.h"
#include <algorithm>
#include <cmath>

namespace BossFightRules {
// The campaign's main ending routes use profile 7. Level 59 is a separate
// secret boss, even though it also uses that profile.
inline bool mainFinalBoss(int sourceWorld, bool secret) {
    return sourceWorld == 7 && !secret;
}
inline bool harmlessContact(int sourceWorld, bool secret) {
    return sourceWorld == 5 && !secret;
}
inline bool contactAttacksFromAllDirections(int sourceWorld, bool secret) {
    return harmlessContact(sourceWorld, secret) || (sourceWorld == 1 && !secret);
}
inline bool flashingImmune(int sourceWorld, bool secret, float rainbowTimer, float hurtFlash) {
    return sourceWorld == 4 && !secret && (rainbowTimer > 0.f || hurtFlash > 0.f);
}
inline constexpr int world5Health = 20;
inline int restoreWorld5Health(int health, int previousMax) {
    if (health <= 0) return 0; // A defeated boss stays defeated.
    const int damage = std::max(0, std::max(1, previousMax) - health);
    return std::max(1, world5Health - damage);
}

inline constexpr float finalSpeed = 320.f;
struct Size { int w, h; };
inline Size finalSpriteSize(int width, int height) {
    const double w = std::max(1, width), h = std::max(1, height);
    const double scale = std::max(56.0 / w, 56.0 / h);
    return {std::max(56, int(std::lround(w * scale))),
            std::max(56, int(std::lround(h * scale)))};
}

struct FinalFlight {
    BossTeleport::Point center;
    float vy;
    bool entered;
};
inline FinalFlight enterBelow(BossTeleport::Bounds view, float halfW, float halfH, float randomX) {
    const float pad = std::min(halfW, (view.right - view.left) * .5f);
    const float left = view.left + pad, right = view.right - pad;
    return {{left + (right-left) * std::clamp(randomX, 0.f, 1.f),
             view.bottom + halfH + 1.f}, -finalSpeed, true};
}
inline void knockDown(float& vy) { vy = finalSpeed; }

// This flight deliberately has no tile, boss barrier, gravity, or arena-edge
// collision. Re-enter only after the entire visible sprite has left the view.
template<class Random>
FinalFlight advanceFinalFlight(FinalFlight flight, BossTeleport::Bounds view,
                               float halfW, float halfH, float dt, Random&& random) {
    if (!flight.entered) return enterBelow(view, halfW, halfH, float(random()));
    flight.vy = flight.vy > 0.f ? finalSpeed : -finalSpeed;
    flight.center.y += flight.vy * dt;
    if ((flight.vy < 0.f && flight.center.y + halfH <= view.top) ||
        (flight.vy > 0.f && flight.center.y - halfH >= view.bottom))
        return enterBelow(view, halfW, halfH, float(random()));
    return flight;
}
}
