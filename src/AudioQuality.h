#pragma once
#include <algorithm>
#include <array>
#include <string>

namespace AudioQuality {
#if defined(__ANDROID__)
inline constexpr bool nativeOutput = false;
#else
inline constexpr bool nativeOutput = true;
#endif

enum class Control { Rate, Depth, Channels, Buffer, Voices, Count };
struct Settings {
    int rate = 44100, depth = 16, channels = 2, buffer = 2048;
    int voices = nativeOutput ? 32 : 8;
    bool operator==(const Settings& other) const {
        return rate == other.rate && depth == other.depth && channels == other.channels &&
               buffer == other.buffer && voices == other.voices;
    }
    bool operator!=(const Settings& other) const { return !(*this == other); }
};

inline constexpr int rates[] = {22050, 32000, 44100, 48000, 96000};
inline constexpr int depths[] = {16, 32};
inline constexpr int channels[] = {1, 2};
inline constexpr int buffers[] = {256, 512, 1024, 2048, 4096};
inline constexpr int nativeVoices[] = {8, 16, 32, 64};
inline constexpr int androidVoices[] = {2, 4, 6, 8};
struct Presets { const int* values; int count; };
inline Presets presets(Control c) {
    switch (c) {
        case Control::Rate: return {rates, 5};
        case Control::Depth: return {depths, 2};
        case Control::Channels: return {channels, 2};
        case Control::Buffer: return {buffers, 5};
        case Control::Voices: return {nativeOutput ? nativeVoices : androidVoices, 4};
        default: return {nullptr, 0};
    }
}
inline constexpr int Settings::* fields[] = {
    &Settings::rate, &Settings::depth, &Settings::channels, &Settings::buffer, &Settings::voices
};
inline Control control(const std::string& name) {
    if (name == "audio_quality_rate") return Control::Rate;
    if (name == "audio_quality_depth") return Control::Depth;
    if (name == "audio_quality_channels") return Control::Channels;
    if (name == "audio_quality_buffer") return Control::Buffer;
    if (name == "audio_quality_voices") return Control::Voices;
    return Control::Count;
}
inline bool supported(Control c) {
    return c != Control::Count && (nativeOutput || c == Control::Voices);
}
inline int index(Control c, int value) {
    const auto p = presets(c);
    for (int i = 0; i < p.count; ++i) if (p.values[i] == value) return i;
    const auto fallback = Settings{}.*fields[static_cast<int>(c)];
    for (int i = 0; i < p.count; ++i) if (p.values[i] == fallback) return i;
    return 0;
}
inline Settings validated(Settings s) {
    for (int i = 0; i < static_cast<int>(Control::Count); ++i) {
        const auto c = static_cast<Control>(i);
        s.*fields[i] = supported(c) ? presets(c).values[index(c, s.*fields[i])] : Settings{}.*fields[i];
    }
    return s;
}
inline int position(Control c, int i) { return (i * 128 + (presets(c).count - 1) / 2) / (presets(c).count - 1); }
inline int stepIndex(Control c, int pos) { return (std::clamp(pos, 0, 128) * (presets(c).count - 1) + 64) / 128; }

struct Draft {
    std::array<int, static_cast<int>(Control::Count)> positions{};
    void reset(Settings s) {
        s = validated(s);
        for (int i = 0; i < static_cast<int>(Control::Count); ++i) {
            const auto c = static_cast<Control>(i);
            positions[i] = position(c, index(c, s.*fields[i]));
        }
    }
    int* slider(Control c) { return supported(c) ? &positions[static_cast<int>(c)] : nullptr; }
    void change(Control c, int value, bool step) {
        if (auto* p = slider(c)) {
            const int i = step ? std::clamp(stepIndex(c, *p) + (value > 0 ? 1 : -1), 0, presets(c).count - 1)
                               : stepIndex(c, value);
            *p = position(c, i);
        }
    }
    Settings requested() const {
        Settings s;
        for (int i = 0; i < static_cast<int>(Control::Count); ++i) {
            const auto c = static_cast<Control>(i);
            if (supported(c)) s.*fields[i] = presets(c).values[stepIndex(c, positions[i])];
        }
        return s;
    }
};
inline std::string label(Control c, int pos) {
    const int value = presets(c).values[stepIndex(c, pos)];
    switch (c) {
        case Control::Rate: return std::to_string(value) + " Hz";
        case Control::Depth: return value == 32 ? "32-bit float" : "16-bit";
        case Control::Channels: return value == 1 ? "Mono" : "Stereo";
        case Control::Buffer: return std::to_string(value) + " frames";
        default: return std::to_string(value);
    }
}
enum class ReloadResult { Applied, Restored, Unavailable };
}
