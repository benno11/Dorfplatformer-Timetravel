#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace UiScale {

constexpr bool kUserScalingEnabled = true;
constexpr int kDefaultPercent = 100;
constexpr int kMinPercent = 50;
constexpr int kMaxPercent = 400;
constexpr int kStepPercent = 5;
constexpr int kEdgePaddingMin = 0;
constexpr int kEdgePaddingMax = 96;
constexpr int kEdgePaddingStep = 4;
constexpr int kMenuPaddingMax = 96;
constexpr int kMenuPaddingStep = 4;
struct Preferences { int percent = 100, edge = 0, menu = 0; };
inline Preferences preferences{};
inline int clampMenuPadding(int padding) { return std::clamp(padding, 0, kMenuPaddingMax); }
inline int stepMenuPadding(int padding, int dir) { return clampMenuPadding(padding + dir * kMenuPaddingStep); }
inline int safePadding(int width, int height, int requested) {
    return std::clamp(requested, 0, std::max(0, std::min(width, height) / 5));
}
inline float fitScale(int width, int height, float requested, float contentW, float contentH, int edge = 0) {
    const int inset = safePadding(width,height,edge);
    return std::max(.01f, std::min({requested, std::max(1,width-2*inset)/std::max(1.f,contentW),
        std::max(1,height-2*inset)/std::max(1.f,contentH)}));
}
inline int savedPercent(int percent, bool enabledLayout) {
    return !enabledLayout && percent == kMaxPercent ? kDefaultPercent : std::clamp(percent,kMinPercent,kMaxPercent);
}


inline int clampPercent(int percent) {
    return std::clamp(percent, kMinPercent, kMaxPercent);
}

inline int clampEdgePadding(int padding) {
    return std::clamp(padding, kEdgePaddingMin, kEdgePaddingMax);
}

inline int stepPercent(int percent, int dir) {
    return clampPercent(percent + dir * kStepPercent);
}

inline int stepEdgePadding(int padding, int dir) {
    return clampEdgePadding(padding + dir * kEdgePaddingStep);
}

inline int effectivePercent(int percent) {
    return kUserScalingEnabled ? clampPercent(percent) : kDefaultPercent;
}

inline float multiplier(int percent) {
    return std::clamp(static_cast<float>(effectivePercent(percent)) / 100.0f, 0.5f, 4.0f);
}

// Keep the existing desktop appearance, shrink authored controls on smaller
// canvases, and avoid scaling text below half size.
inline float menuScreenMultiplier(int width, int height) {
    return std::clamp(std::min(std::max(1, width) / 1920.0f,
                               std::max(1, height) / 1080.0f), 0.5f, 1.0f);
}

inline float settingsMultiplier(int percent) {
    return std::clamp(multiplier(percent) * 2.0f, 1.0f, 4.7f);
}

inline int fromSliderX(int x, const SDL_Rect& slider, int minValue, int maxValue) {
    int rel = x - slider.x;
    if (rel < 0) rel = 0;
    if (rel > slider.w) rel = slider.w;
    const float t = rel / static_cast<float>(std::max(1, slider.w));
    return std::clamp(static_cast<int>(std::lround(minValue + t * (maxValue - minValue))), minValue, maxValue);
}

inline int percentFromSliderX(int x, const SDL_Rect& slider) {
    return fromSliderX(x, slider, kMinPercent, kMaxPercent);
}

inline int edgePaddingFromSliderX(int x, const SDL_Rect& slider) {
    return fromSliderX(x, slider, kEdgePaddingMin, kEdgePaddingMax);
}

inline float normalizedPercent(int percent) {
    return (clampPercent(percent) - kMinPercent) / static_cast<float>(kMaxPercent - kMinPercent);
}

inline float normalizedEdgePadding(int padding) {
    return (clampEdgePadding(padding) - kEdgePaddingMin) / static_cast<float>(kEdgePaddingMax - kEdgePaddingMin);
}

inline SDL_Rect paddedPanel(SDL_Rect content,int padding) {
    return {content.x-padding,content.y-padding,content.w+2*padding,content.h+2*padding};
}
inline SDL_Rect scaleRectCentered(const SDL_Rect& in, float scale) {
    if (scale <= 0.0f) return in;
    const float cx = static_cast<float>(in.x) + static_cast<float>(in.w) * 0.5f;
    const float cy = static_cast<float>(in.y) + static_cast<float>(in.h) * 0.5f;
    const int nw = std::max(1, static_cast<int>(std::lround(static_cast<float>(in.w) * scale)));
    const int nh = std::max(1, static_cast<int>(std::lround(static_cast<float>(in.h) * scale)));
    return SDL_Rect{
        static_cast<int>(std::lround(cx - static_cast<float>(nw) * 0.5f)),
        static_cast<int>(std::lround(cy - static_cast<float>(nh) * 0.5f)),
        nw,
        nh
    };
}

struct FixedWindow {
    SDL_Rect frame{}, content{};
    float contentScale=1.f;
    float frameScale=1.f;
};
inline FixedWindow fixedWindow(int width,int height,int authoredW,int authoredH,
                               float baseScale,float requested,int edge,int padding) {
    const int outerW=authoredW+2*padding,outerH=authoredH+2*padding;
    const float frameScale=fitScale(width,height,baseScale,outerW,outerH,edge);
    const SDL_Rect frame=scaleRectCentered({(width-outerW)/2,(height-outerH)/2,outerW,outerH},frameScale);
    // Keep at least the authored content inside the frame; extra space can
    // be used by a larger scale, while a dense dialog is safely capped.
    const int inset=int(std::lround(padding*frameScale));
    const float contentScale=std::max(.01f,std::min({requested,
        std::max(1,frame.w-2*inset)/float(std::max(1,authoredW)),
        std::max(1,frame.h-2*inset)/float(std::max(1,authoredH))}));
    const SDL_Rect content=scaleRectCentered({(width-authoredW)/2,(height-authoredH)/2,authoredW,authoredH},contentScale);
    return {frame,content,contentScale,frameScale};
}
}  // namespace UiScale
