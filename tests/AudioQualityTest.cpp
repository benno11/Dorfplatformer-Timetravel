#include "AudioQuality.h"
#include "EditionPolicy.h"
#include "MenuScriptTemplate.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>

static void check(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}
int main(int argc, char** argv) {
    using namespace AudioQuality;
    const Settings defaults;
    Draft draft;
    draft.reset(defaults);
    check(draft.requested() == defaults, "Default quality must round-trip");
    check(validated({-1, 24, 90, 12, 100000}) == defaults, "Invalid values must fall back individually");
    check(Edition::menuAllowed("settingsaudioadvanced"), "Advanced audio must be available in both editions");
    check(Edition::commandAllowed("apply_audio_quality", ""), "Apply blocked by edition");
    check(Edition::commandAllowed("audio_quality_voices", ""), "Voice slider blocked by edition");
    for (int i = 0; i < static_cast<int>(Control::Count); ++i) {
        const auto c = static_cast<Control>(i);
        if (!supported(c)) {
            check(draft.slider(c) == nullptr, "Unsupported output option must not be editable");
            continue;
        }
        const auto p = presets(c);
        draft.change(c, 0, false);
        for (int j = 0; j < p.count; ++j) {
            check(draft.requested().*fields[i] == p.values[j], "Slider must select each discrete preset");
            check(!label(c, *draft.slider(c)).empty(), "Preset must have a label");
            draft.change(c, 1, true);
        }
        draft.change(c, -1, true);
        check(draft.requested().*fields[i] == p.values[p.count-2], "Gamepad left must move one preset");
        draft.change(c, 128, false);
        check(draft.requested().*fields[i] == p.values[p.count-1], "End must select maximum");
        draft.reset(defaults);
    }
    draft.change(Control::Voices, 0, false);
    check(draft.requested() != defaults, "Draft changes must be distinct from applied settings");
    draft.reset(defaults);
    check(draft.requested() == defaults, "Discard restores applied settings");
    if (argc > 1) {
        const auto readMenu = [&](const std::string& name) {
            std::ifstream file(std::string(argv[1]) + "/" + name + ".menu");
            std::ostringstream content;
            content << file.rdbuf();
            return content.str();
        };
        const auto script = MenuScript::include(MenuScript::parse(readMenu("settingsaudioadvanced")), readMenu);
        const auto expanded = MenuScript::expand(script, {}, [](const std::string& key) {
            return key == "native_audio_quality" ? nativeOutput : key == "platform_android" && !nativeOutput;
        });
        int sliders = 0, applyButtons = 0, backButtons = 0;
        for (const auto& line : expanded) {
            const auto& parts = line.parts;
            if (parts[0] == "slider") {
                ++sliders;
                check(supported(control(parts[2])), "Menu exposes unsupported quality setting");
                check(Edition::commandAllowed(parts[2], ""), "Quality slider blocked by edition");
            } else if (parts[0] == "button" && parts[2] == "apply_audio_quality") ++applyButtons;
            else if (parts[0] == "button" && parts[1] == "Back" && parts[3] == "settingsaudio") ++backButtons;
        }
        check(sliders == (nativeOutput ? 5 : 1), "Incorrect platform quality control count");
        check(applyButtons == 1 && backButtons == 1, "Missing Apply or Back");
    }
    std::cout << "Audio quality policy passed (" << (nativeOutput ? "SDL" : "Android") << ")\n";
}
