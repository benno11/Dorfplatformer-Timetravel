#include "MenuScriptTemplate.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
using namespace MenuScript;
static std::string read(const std::filesystem::path& path) {
    std::ifstream in(path); assert(in); return {std::istreambuf_iterator<char>(in), {}};
}
int main() {
    const auto lookup = [](const std::string& key) { return key == "known" ? std::string("value") : std::string{}; };
    assert(resolveVariables("a${missing}b${known}${empty}", lookup) == "abvalue");
    assert(resolveVariables("${missing}", lookup).empty());
    assert(resolveVariables("${data}", [](const std::string&) { return "${untrusted}"; }) == "${untrusted}");
    const auto windowsPath = parse(R"(control file "File" open "" "C:\mods\file.png")");
    assert(windowsPath[0].parts.size() == 6 && windowsPath[0].parts[4].empty());
    assert(windowsPath[0].parts[5] == R"(C:\mods\file.png)");
    Tables tables{{"entries", {{{"name", "first"}, {"available", "true"}},
                                {{"name", "second"}, {"available", "false"}}}}};
    const auto source = parse("when enabled\nforeach entries\nwhen row.available\nbutton \"${row.name}\" menu \"destination\"\notherwise\ntext \"${row.name}\"\nendwhen\nendfor\notherwise\ntext \"disabled\"\nendwhen\n");
    const auto enabled = expand(source, tables, [](const std::string&) { return true; });
    assert(enabled.size()==2 && enabled[0].parts[0]=="button" && enabled[0].parts[1]=="first");
    assert(enabled[1].parts[0]=="text" && enabled[1].parts[1]=="second");
    const auto disabled = expand(source, tables, [](const std::string&) { return false; });
    assert(disabled.size()==1 && disabled[0].parts[1]=="disabled");
    assert(expand(parse("foreach missing\ntext \"unreachable\"\nendfor"), tables, {}).empty());
    // Untrusted data must stay inside one token, even if it resembles script.
    const std::string hostile = "quote\"\nbutton \"Quit\" quit\n${row.name}";
    tables["untrusted"]={{{"name",hostile}}};
    auto safe=expand(parse("foreach untrusted\ntext \"${row.name}\" literal_log\nendfor"),tables,{});
    assert(safe.size()==1 && safe[0].parts.size()==3 && safe[0].parts[1]==hostile);
    const auto localFlag = expand(parse("set visible false\nwhen visible\ntext hidden\notherwise\ntext shown\nendwhen"), {}, [](const std::string&) { return true; });
    assert(localFlag.size() == 2 && localFlag.back().parts[1] == "shown");
    bool rejected=false;
    try { expand(parse("when enabled\ntext \"broken\""),tables,[](const std::string&){return true;}); }
    catch(const std::runtime_error&) {rejected=true;}
    assert(rejected);
    // The uploaded achievement menu selects titles for earned rows and
    // requirements for locked rows, using boolean data rather than state labels.
    tables["achievements"] = {
        {{"title", "Earned title"}, {"requirements", "Completed requirement"}, {"unlocked", "true"}},
        {{"title", "Locked title"}, {"requirements", "Missing requirement (0/1)"}, {"unlocked", "false"}}
    };
    const auto achievementMenu = expand(parse(read("assets/menus/achievements.menu")), tables,
        [](const std::string&) { return false; });
    std::vector<Line> achievementButtons;
    for (const auto& line : achievementMenu)
        if (line.parts.size() >= 4 && line.parts[0] == "button" && line.parts[2] == "copy")
            achievementButtons.push_back(line);
    assert(achievementButtons.size() == 2);
    assert(achievementButtons[0].parts[1] == "Earned title" && achievementButtons[0].parts[3] == "Earned title");
    assert(achievementButtons[1].parts[1] == "Missing requirement (0/1)" && achievementButtons[1].parts[3] == "Missing requirement (0/1)");
    auto loader=[](const std::string& name){return read("assets/menus/"+name+".menu");};
    // Exit is a reserved action, never a request to load exit.menu.
    assert(isExitAction("exit",""));
    assert(isExitAction("menu","exit"));
    assert(!isExitAction("back","") && !isExitAction("menu","mainsetting"));
    const auto exitMenu=parse("button \"Close\" exit\nbutton \"Close All\" menu exit\n");
    assert(exitMenu.size()==2 && isExitAction(exitMenu[0].parts[2],"") &&
        isExitAction(exitMenu[1].parts[2],exitMenu[1].parts[3]));
    // Online level save/update must be beside Back in footer row three.
    for(bool downloaded:{false,true}) {
        auto level=expand(parse(read("assets/menus/leveldetail.menu")),{},[&](const std::string& key){
            return key=="detail_online" || key=="detail_available" || (key=="detail_downloaded"&&downloaded);
        });
        int footer=0,back=-1,save=-1,saveActions=0;
        for(size_t i=0;i<level.size();++i) {
            const auto& p=level[i].parts;
            if(p[0]=="footer" && p.size()>=2)footer=std::stoi(p[1]);
            if(p[0]=="button" && p.size()>=3 && footer==3 && p[1]=="Back")back=int(i);
            if(p[0]=="button" && p.size()>=3 && p[2]=="update_online_level") {
                assert(footer==3 && p[1]==(downloaded?"Update Download":"Save Level"));
                save=int(i);++saveActions;
            }
        }
        assert(back>=0 && save==back+1 && saveActions==1);
    }
    const auto sidebar=include(parse("include settingssidebar"),loader);
    assert(!sidebar.empty() && sidebar.front().parts[0]=="snap");
    assert(std::count_if(sidebar.begin(),sidebar.end(),[](const Line& line){return line.parts[0]=="button";})==5);
    bool badInclude=false;
    try{include(parse("include ../outside"),loader);}catch(const std::runtime_error&){badInclude=true;}
    assert(badInclude);
    bool cycle=false;
    try{include(parse("include loop"),[](const std::string&){return "include loop";});}catch(const std::runtime_error&){cycle=true;}
    assert(cycle);
    const auto settings=include(parse(read("assets/menus/mainsetting.menu")),loader);
    for(bool android:{false,true}){
        auto expanded=expand(settings,tables,[&](const std::string& key){return key=="platform_android"&&android;});
        assert(std::count_if(expanded.begin(),expanded.end(),[](const Line& line){return line.parts.size()>3 && line.parts[2]=="popup" && line.parts[3]=="androidnotice";})==(android?1:0));
    }
    assert(read("assets/menus/mainplay.menu").find("WARNING:")==std::string::npos);
    const auto retirement=parse(read("assets/menus/androidretirement.menu"));
    assert(std::count_if(retirement.begin(),retirement.end(),[](const Line& line){return line.parts.size()>2 && line.parts[0]=="button" && line.parts[2]=="android_retirement_continue";})==1);
    assert(std::none_of(retirement.begin(),retirement.end(),[](const Line& line){return line.parts[0]=="dialog" || (line.parts.size()>2 && line.parts[0]=="button" && line.parts[2]=="back");}));
    const auto finalScreen=parse(read("assets/menus/androidended.menu"));
    for(const auto& line:finalScreen)if(line.parts[0]=="button")assert(line.parts[2]=="quit");
    assert(std::count_if(finalScreen.begin(),finalScreen.end(),[](const Line& line){return line.parts[0]=="button";})==1);
    for(bool february:{false,true}){
        const auto warning=expand(retirement,{},[&](const std::string& flag){return flag=="android_final_warning"&&february;});
        assert(std::count_if(warning.begin(),warning.end(),[](const Line& line){return line.parts.size()>1 && line.parts[1].find("Final warning:")==0;})==(february?1:0));
    }
    // Every shipped menu parses and expands under both feature states.
    size_t count=0;
    for(const auto& file:std::filesystem::directory_iterator("assets/menus")) {
        if(file.path().extension()!=".menu")continue;
        const auto program=include(parse(read(file.path())),loader); assert(!program.empty());
        for(bool value:{false,true}) expand(program,tables,[&](const std::string&){return value;});
        ++count;
    }
    assert(count>=43);
    const auto pause=view(read("assets/menus/pause.menu"));
    assert(pause.title=="PAUSED" && pause.control("resume").action=="resume");
    assert(pause.control("settings").target=="mainsetting" && pause.control("settings").sprite=="settingbtn");
    assert(pause.number("button_scale")==0.75f);
    const auto title=view(read("assets/menus/title.menu"));
    assert(title.control("play").target=="mainplay");
    const auto quit=view(read("assets/menus/quitconfirm.menu"));
    assert(quit.control("close").action=="quit" && quit.number("width")==360);
    const auto editor=view(read("assets/menus/editor.menu"));
    assert(editor.control("save_exit").action=="save_exit");
    const auto order=editor.ordered({"resume","save_resume","exit","save_exit"});
    assert(order[1]=="save_resume" && order[2]=="exit");
    assert(editor.control("exit").action=="save_play" && editor.control("exit").label=="SAVE & PLAY");
    assert(view(read("assets/menus/editorresize.menu")).number("panel_width")==520);
    std::cout<<count<<" menu templates validated; nesting, conditions, safe row expansion and animated controls passed\n";
}
