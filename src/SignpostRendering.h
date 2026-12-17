#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace SignpostRendering {
// The original endpoint state machine advances at this fixed interval.
inline constexpr float frameTime = 0.0166667f;
enum class Phase { Idle, SignForward, SignBackward, PlayerForward, PlayerBackward, TriggerComplete, Done };
struct VisualFrame {
    bool playerFace = false;
    int index = 9;
    bool operator==(const VisualFrame& other) const { return playerFace == other.playerFace && index == other.index; }
};
struct FrameBlend { VisualFrame first, second; float mix = 0; };
inline bool spinning(Phase phase) {
    return phase == Phase::SignForward || phase == Phase::SignBackward ||
        phase == Phase::PlayerForward || phase == Phase::PlayerBackward;
}
inline VisualFrame visualFrame(Phase phase, int signFrame, int playerFrame) {
    if (phase == Phase::Idle) return {};
    if (phase == Phase::PlayerForward || phase == Phase::PlayerBackward ||
        phase == Phase::TriggerComplete || phase == Phase::Done)
        return {true, std::clamp(playerFrame, 1, 7)};
    return {false, std::clamp(signFrame, 9, 15)};
}
// Predict the next visual frame without advancing simulation or shortening
// the existing holds at each end of the animation.
inline VisualFrame nextVisualFrame(Phase phase, int signFrame, int signLoopCount, int playerFrame) {
    const auto current = visualFrame(phase, signFrame, playerFrame);
    switch (phase) {
        case Phase::SignForward: return {false, std::min(current.index + 1, 15)};
        case Phase::SignBackward:
            if (current.index > 9) return {false, current.index - 1};
            return signLoopCount >= 2 ? VisualFrame{true, 1} : current;
        case Phase::PlayerForward: return {true, std::min(current.index + 1, 7)};
        case Phase::PlayerBackward: return {true, std::max(current.index - 1, 1)};
        default: return current;
    }
}
// Center a one-frame crossfade on each transition. This stays continuous
// across fixed-tick boundaries and is still visible at a 60 Hz render rate.
inline FrameBlend sample(VisualFrame previous, VisualFrame current, VisualFrame next, float elapsed) {
    const float t = std::clamp(elapsed / frameTime, 0.f, 1.f);
    if (t < .5f) return {previous, current, .5f + t};
    return {current, next, t - .5f};
}
inline SDL_Rect unionBounds(const SDL_Rect& a, const SDL_Rect& b) {
    const int x = std::min(a.x, b.x), y = std::min(a.y, b.y);
    return {x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
}

// All animation frames share a 70-world-unit height and a bottom-center anchor.
inline SDL_Rect destination(float centerX, float bottomY, const SDL_Rect& source, bool rotated) {
    const int sourceWidth = rotated ? source.h : source.w;
    const int sourceHeight = rotated ? source.w : source.h;
    const int width = std::max(18, (int)std::lround(sourceWidth * 70.0 / std::max(1, sourceHeight)));
    return {(int)std::lround(centerX - width * 0.5f), (int)std::lround(bottomY - 70), width, 70};
}

// Enumerate only intersecting copies, including diagonal wraps and maps smaller
// than the viewport. A sprite touching an edge without entering it is culled.
template<class Draw>
inline void forEachVisible(const SDL_Rect& rect, int viewWidth, int viewHeight,
    int wrapWidth, int wrapHeight, Draw draw) {
    if (rect.w <= 0 || rect.h <= 0 || viewWidth <= 0 || viewHeight <= 0) return;
    const int firstX = wrapWidth > 0 ? (int)std::floor((-(double)rect.x - rect.w) / wrapWidth) + 1 : 0;
    const int lastX = wrapWidth > 0 ? (int)std::ceil(((double)viewWidth - rect.x) / wrapWidth) - 1 : 0;
    const int firstY = wrapHeight > 0 ? (int)std::floor((-(double)rect.y - rect.h) / wrapHeight) + 1 : 0;
    const int lastY = wrapHeight > 0 ? (int)std::ceil(((double)viewHeight - rect.y) / wrapHeight) - 1 : 0;
    for (int y = firstY; y <= lastY; ++y) for (int x = firstX; x <= lastX; ++x) {
        const SDL_Rect copy{rect.x + x * wrapWidth, rect.y + y * wrapHeight, rect.w, rect.h};
        if ((double)copy.x + copy.w <= 0 || (double)copy.y + copy.h <= 0 ||
            copy.x >= viewWidth || copy.y >= viewHeight) continue;
        draw(copy);
    }
}

// Test the crossing against the same visible wrapped copy that is drawn.
template<class Activate>
inline void forEachActivation(const SDL_Rect& rect, int viewWidth, int viewHeight,
    int wrapWidth, int wrapHeight, float signX, float previousPlayerX, float playerX, Activate activate) {
    forEachVisible(rect, viewWidth, viewHeight, wrapWidth, wrapHeight, [&](const SDL_Rect& copy) {
        const float copyX = signX + (copy.x - rect.x);
        if (previousPlayerX < copyX && playerX >= copyX) activate(copy, copyX);
    });
}
} // namespace SignpostRendering
