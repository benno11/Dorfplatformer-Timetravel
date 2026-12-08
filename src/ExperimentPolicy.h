#pragma once
#include <string_view>

namespace ExperimentPolicy {
constexpr bool digit(char ch) { return ch >= '0' && ch <= '9'; }
constexpr char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? char(ch + ('a' - 'A')) : ch; }
constexpr bool separator(char ch) { return ch == ' ' || ch == '-' || ch == '_'; }

// Only explicitly identified development builds may enable experiments.
// Final versions, release candidates and unrecognized labels fail closed.
constexpr bool versionAllows(std::string_view version) {
    std::size_t pos = 0;
    for (int component = 0; component < 3; ++component) {
        const auto start = pos;
        while (pos < version.size() && digit(version[pos])) ++pos;
        if (pos == start) return false;
        if (component < 2) {
            if (pos == version.size() || version[pos] != '.') return false;
            ++pos;
        }
    }
    if (pos == version.size() || !separator(version[pos])) return false;
    while (pos < version.size() && separator(version[pos])) ++pos;
    constexpr std::string_view labels[] = {"alpha", "beta", "dev", "development", "nightly", "experimental", "preview", "snapshot"};
    for (const auto label : labels) {
        if (version.size() - pos < label.size()) continue;
        bool matches = true;
        for (std::size_t i = 0; i < label.size(); ++i)
            if (lower(version[pos + i]) != label[i]) matches = false;
        if (!matches) continue;
        auto end = pos + label.size();
        while (end < version.size() && (separator(version[end]) || version[end] == '.')) ++end;
        while (end < version.size() && digit(version[end])) ++end;
        if (end == version.size()) return true;
    }
    return false;
}

constexpr bool enabled(std::string_view version, bool requested) {
    return requested && versionAllows(version);
}

constexpr bool experimentalMenu(std::string_view menu) {
    return menu == "settingsextrasx" || menu == "charactercreator" || menu == "characterpresets" ||
           menu == "characterattributes" || menu == "charactertextures" ||
           menu == "characterhair" || menu == "characterpack";
}
constexpr bool menuAllowed(std::string_view version, std::string_view menu) {
    return versionAllows(version) || !experimentalMenu(menu);
}
constexpr bool commandAllowed(std::string_view version, std::string_view command, std::string_view arg) {
    if (versionAllows(version)) return true;
    if (command == "toggle" && arg == "show_experimental_features") return false;
    if (command == "menu" || command == "popup") return !experimentalMenu(arg);
    return command != "character" && command.substr(0, 10) != "character_";
}
}
