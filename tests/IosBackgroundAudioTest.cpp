#include "IosBackgroundAudio.h"
#include "MenuScriptTemplate.h"
#include <fstream>
#include <iterator>
#include <iostream>

using namespace IosBackgroundAudio;
static_assert(parse("mix") == Mode::Mix);
static_assert(parse("duck") == Mode::Duck);
static_assert(parse("interrupt") == Mode::Interrupt);
static_assert(parse("unknown") == Mode::Mix);
static_assert(parse("") == Mode::Mix);
static_assert(next(Mode::Mix) == Mode::Duck);
static_assert(next(Mode::Duck) == Mode::Interrupt);
static_assert(next(Mode::Interrupt) == Mode::Mix);
static_assert(parse(setting(Mode::Mix)) == Mode::Mix);
static_assert(parse(setting(Mode::Duck)) == Mode::Duck);
static_assert(parse(setting(Mode::Interrupt)) == Mode::Interrupt);
int main() {
    for (Mode mode : {Mode::Mix, Mode::Duck, Mode::Interrupt}) {
        for (bool loading : {false, true})
            for (bool sleeping : {false, true})
                for (bool muted : {false, true})
                    for (int music : {0, 128})
                        for (int sfx : {0, 128}) {
                            const bool silent = loading || sleeping || muted || (!music && !sfx);
                            if (effective(mode, loading, sleeping, muted, music, sfx)
                                    != (silent ? Mode::Mix : mode)) return 1;
                        }
    }
    std::ifstream menu("assets/menus/settingsaudio.menu");
    if (!menu) return 1;
    const auto source = MenuScript::parse(std::string(std::istreambuf_iterator<char>(menu), {}));
    for (bool ios : {false, true}) {
        const auto expanded = MenuScript::expand(source, {}, [ios](const std::string& flag) {
            return ios && flag == "platform_ios";
        });
        const auto count = std::count_if(expanded.begin(), expanded.end(), [](const MenuScript::Line& line) {
            return line.parts.size() >= 3 && line.parts[0] == "button" &&
                line.parts[2] == "cycle_ios_background_audio";
        });
        if (count != (ios ? 1 : 0)) return 1;
    }
    std::cout << "iOS background audio preference, silent lifecycle policy, and platform-specific menu passed\n";
}
