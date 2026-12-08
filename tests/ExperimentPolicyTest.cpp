#include "ExperimentPolicy.h"
#include <iostream>

using namespace ExperimentPolicy;
static_assert(!versionAllows("3.0.0"));
static_assert(!versionAllows("3.0.0 RC1"));
static_assert(!versionAllows("3.0.0-rc.2"));
static_assert(!versionAllows("3.0.0 Release Candidate 1"));
static_assert(!versionAllows("3.0.0 Release"));
static_assert(!versionAllows("3.0.0 Beta RC1"));
static_assert(!versionAllows("3.0.0 unknown"));
static_assert(!versionAllows(""));
static_assert(!versionAllows("0.0.0"));
static_assert(versionAllows("3.0.0 Beta"));
static_assert(versionAllows("3.0.0-alpha.2"));
static_assert(versionAllows("3.0.0 Development"));
static_assert(versionAllows("3.0.0 Nightly"));
static_assert(versionAllows("3.0.0-dev"));
static_assert(versionAllows("3.0.0 Preview 1"));
static_assert(!enabled("3.0.0 RC1", true));
static_assert(!enabled("3.0.0 Beta", false));
static_assert(enabled("3.0.0 Beta", true));
static_assert(!menuAllowed("3.0.0 RC1", "charactercreator"));
static_assert(!menuAllowed("3.0.0", "characterhair"));
static_assert(!menuAllowed("3.0.0", "settingsextrasx"));
static_assert(!menuAllowed("3.0.0 RC1", "settingsextrasx"));
static_assert(menuAllowed("3.0.0 Beta", "settingsextrasx"));
static_assert(menuAllowed("3.0.0 RC1", "settingsextras"));
static_assert(!commandAllowed("3.0.0 RC1", "menu", "settingsextrasx"));
static_assert(!commandAllowed("3.0.0", "popup", "settingsextrasx"));
static_assert(commandAllowed("3.0.0 Beta", "menu", "settingsextrasx"));
static_assert(!commandAllowed("3.0.0 RC1", "toggle", "show_experimental_features"));
static_assert(!commandAllowed("3.0.0", "character_file", "import"));
static_assert(!commandAllowed("3.0.0", "character", "enabled"));
static_assert(!commandAllowed("3.0.0", "popup", "characterpack"));
static_assert(commandAllowed("3.0.0", "toggle", "fullscreen"));
static_assert(commandAllowed("3.0.0 Beta", "toggle", "show_experimental_features"));
static_assert(commandAllowed("3.0.0 RC1", "update_channel", "nightly"));

int main() { std::cout << "Experiment policy checks passed\n"; }
