#pragma once
#include <algorithm>
#include <cctype>
#include <utility>
#include <string>
#include <vector>

namespace GraphicsPolicy {
inline constexpr const char* automatic = "auto";
inline constexpr const char* highPerformance = "prefer-high";
inline constexpr const char* lowPower = "prefer-low";

inline bool pciSelector(const std::string& value) {
    // Mesa accepts the PCI address with underscores in place of ':' and '.'.
    if (value.size() != 16 || value.compare(0, 4, "pci-") != 0) return false;
    for (size_t i = 4; i < value.size(); ++i) {
        if (i == 8 || i == 11 || i == 14) { if (value[i] != '_') return false; }
        else if (!std::isxdigit(static_cast<unsigned char>(value[i]))) return false;
    }
    return true;
}
inline std::string normalizeChoice(const std::string& id) {
    if (id == automatic || id == highPerformance || id == lowPower) return id;
    if (id.rfind("mesa:", 0) == 0 && pciSelector(id.substr(5))) return id;
    if ((id.rfind("vk:", 0) == 0 || id.rfind("metal:", 0) == 0) && id.size() > 5 && id.size() <= 128 &&
        std::all_of(id.begin(), id.end(), [](unsigned char c) {
            return std::isalnum(c) || c == ':' || c == '-' || c == '_';
        })) return id;
    return automatic;
}
inline bool softwareName(std::string name) {
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    for (const char* token : {"llvmpipe", "softpipe", "swiftshader", "software rasterizer",
                             "software renderer", "gdi generic", "swrast", "basic render driver", "warp"})
        if (name.find(token) != std::string::npos) return true;
    return false;
}

struct Option {
    std::string id, label;
};
struct State {
    std::string saved = automatic, pending = automatic;
    std::string activeBackend, activeGpu, notice;
    bool software = false;
    std::vector<Option> options{{automatic, "Automatic (system default)"}};

    void load(const std::string& id) { saved = pending = normalizeChoice(id); }
    const Option* find(const std::string& id) const {
        for (const auto& option : options) if (option.id == id) return &option;
        return nullptr;
    }
    void add(Option option) {
        if (normalizeChoice(option.id) != option.id || find(option.id)) return;
        const auto original = option.label;
        for (size_t suffix = 2; std::any_of(options.begin(), options.end(), [&](const auto& current) {
            return current.label == option.label;
        }); ++suffix) option.label = original + " #" + std::to_string(suffix);
        options.push_back(std::move(option));
    }
    bool pickerAvailable() const { return options.size() > 1 || saved != automatic; }
    bool select(const std::string& id) {
        if (!find(id)) return false;
        pending = id;
        return true;
    }
    bool canApply() const { return pending != saved && find(pending); }
    bool apply() { if (!canApply()) return false; saved = pending; return true; }
    std::string choiceLabel() const {
        const auto* option = find(pending);
        return option ? option->label : "Previously selected GPU unavailable";
    }
    std::string status() const {
        if (activeBackend.empty()) return "Renderer not initialized";
        return activeBackend + (activeGpu.empty() ? "" : " - " + activeGpu) + (software ? " (software)" : "");
    }
};
}
