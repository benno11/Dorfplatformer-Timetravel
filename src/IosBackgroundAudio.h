#pragma once
#include <string_view>

namespace IosBackgroundAudio {
enum class Mode { Mix, Duck, Interrupt };

inline constexpr Mode parse(std::string_view value) {
    return value == "duck" ? Mode::Duck :
           value == "interrupt" ? Mode::Interrupt : Mode::Mix;
}
inline constexpr const char* setting(Mode mode) {
    switch (mode) {
        case Mode::Duck: return "duck";
        case Mode::Interrupt: return "interrupt";
        default: return "mix";
    }
}
inline constexpr const char* label(Mode mode) {
    switch (mode) {
        case Mode::Duck: return "Lower (iOS)";
        case Mode::Interrupt: return "Interrupt";
        default: return "Keep volume";
    }
}
inline constexpr Mode next(Mode mode) {
    switch (mode) {
        case Mode::Mix: return Mode::Duck;
        case Mode::Duck: return Mode::Interrupt;
        default: return Mode::Mix;
    }
}
// Never reduce other apps while the game is silent or suspended.
inline constexpr Mode effective(Mode preference, bool loading, bool sleeping,
                                bool muted, int musicVolume, int sfxVolume) {
    return loading || sleeping || muted || (musicVolume <= 0 && sfxVolume <= 0)
        ? Mode::Mix : preference;
}

// Implemented only in the iOS build, using the public AVAudioSession API.
bool apply(Mode mode);
}
