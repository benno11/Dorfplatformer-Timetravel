#pragma once
#include "Platform.h"

namespace TouchPauseButton {
inline constexpr bool defaultAndroidEnabled = true;
inline constexpr bool shouldShow(bool ios, bool android, bool androidEnabled) {
    return ios || (android && androidEnabled);
}
inline constexpr bool enabled(bool androidEnabled) {
    return shouldShow(PLATFORMER_IOS, PLATFORMER_MOBILE && !PLATFORMER_IOS, androidEnabled);
}
}
