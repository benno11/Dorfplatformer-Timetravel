#include "MenuScriptTemplate.h"
#include "EditionPolicy.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

static std::string readMenu(const std::string& name) {
    std::ifstream input("assets/menus/"+name+".menu");
    assert(input);
    return {std::istreambuf_iterator<char>(input),{}};
}
static auto loadMenu(const std::string& name) {
    return MenuScript::expand(MenuScript::include(MenuScript::parse(readMenu(name)),readMenu),{},
        [](const std::string&){return false;});
}
static bool action(const std::vector<MenuScript::Line>& lines,const std::string& command,const std::string& arg="") {
    for(const auto& line:lines) {
        const auto& p=line.parts;
        if(p.size()<3||p[0]!="button"||p[2]!=command)continue;
        if((p.size()>3?p[3]:"")==arg)return true;
    }
    return false;
}
int main() {
    const auto controls=loadMenu("settingscontrols");
    const auto controllers=loadMenu("settingscontrollers");
    const auto diagnostics=loadMenu("settingscontrollerdiagnostics");
    assert(action(controls,"menu","settingscontrollers"));
    assert(action(controllers,"toggle","controllers_enabled"));
    assert(action(controllers,"controller_toggle_device"));
    assert(action(controllers,"controller_next"));
    assert(action(controllers,"controller_rescan"));
    assert(action(controllers,"menu","settingscontrollerdiagnostics"));
    assert(action(controllers,"back","settingscontrols"));
    assert(action(diagnostics,"controller_next"));
    assert(action(diagnostics,"controller_rescan"));
    assert(action(diagnostics,"back","settingscontrollers"));
    assert(Edition::menuAllowed("settingscontrollers"));
    assert(Edition::menuAllowed("settingscontrollerdiagnostics"));
    assert(Edition::commandAllowed("toggle","controllers_enabled"));
    assert(Edition::commandAllowed("controller_toggle_device",""));
    assert(Edition::commandAllowed("controller_next",""));
    assert(Edition::commandAllowed("controller_rescan",""));
    for(const auto* field:{"controller_sticks","controller_triggers","controller_face","controller_dpad",
                          "controller_other","controller_raw_axes","controller_raw_buttons","controller_raw_hats"})
        assert(readMenu("settingscontrollerdiagnostics").find(field)!=std::string::npos);
    std::cout<<(Edition::lite?"Lite":"Full")<<" controller menu actions passed\n";
}
