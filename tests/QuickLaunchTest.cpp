#include "QuickLaunch.h"
#include "MenuScriptTemplate.h"
#include "AndroidRetirement.h"
#include "EditionPolicy.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
static void require(bool good,const char* why){if(!good)throw std::runtime_error(why);}
int main(){
    using namespace QuickLaunch;
    require(rotationPicks(0,100).empty(),"Empty catalog");
    require(rotationPicks(1,100)==std::vector<std::size_t>{0},"Single level");
    require(rotationPicks(10,2)==std::vector<std::size_t>({6,7,8}),"15-second rotation");
    require(rotationPicks(10,3)==std::vector<std::size_t>({9,0,1}),"Wrap");
    std::set<std::size_t> shown;
    for(int round=0;round<10;++round)for(const auto i:rotationPicks(10,round))shown.insert(i);
    require(shown.size()==10,"Entire catalog gets exposure");
    require(rotationPicks(2,99)==std::vector<std::size_t>({0,1}),"Keep small catalogs stable");
    Rotation clock;
    require(!clock.advanceIfDue(15000,10),"Do not rotate before showing recommendations");
    clock.begin(1000,2);
    require(!clock.advanceIfDue(15999,10),"No early rotation");
    require(clock.advanceIfDue(16000,10)&&clock.round==3,"Rotate at 15 seconds");
    require(!clock.advanceIfDue(31000,10,true)&&clock.round==3,"Held input freezes current recommendations");
    require(clock.advanceIfDue(32000,10,false)&&clock.round==4,"Rotate safely after release");
    require(!clock.advanceIfDue(46999,10),"Give the next visible set 15 full seconds");
    require(!clock.advanceIfDue(47000,3),"No rotation when all levels already displayed");
    clock.restartInterval(48000);
    require(!clock.advanceIfDue(62999,10)&&clock.advanceIfDue(63000,10),"Catalog refresh resets interval");
    require(!clock.advanceIfDue(0,10),"Guard clock reset");
    require(slideOffset(64,540,0)==476 && slideOffset(64,540,220)==0,"Slide up endpoints");
    require(slideOffset(64,540,100)<slideOffset(64,540,25),"Entry motion");
    require(slideOffset(64,540,0,true)==0 && slideOffset(64,540,220,true)==476,"Slide down endpoints");
    require(swipeUp(5,-40,28)&&!swipeUp(50,-30,28)&&swipeDown(4,40,28),"Vertical gesture only");
    require(wideSheet(960,540)&&!wideSheet(375,667),"Responsive columns");
    require(parseSaveChoice("2:adventure").slot==1 && !parseSaveChoice("2:adventure").hardmode,"Normal save");
    require(parseSaveChoice("3:hardmode").slot==2 && parseSaveChoice("3:hardmode").hardmode,"Hardmode save");
    require(parseSaveChoice("0:adventure").slot<0 && parseSaveChoice("2:bad").slot<0,"Reject invalid slots");
    const auto sanitized=label("Name\nbutton ${username}",80);
    require(sanitized.find('\n')==std::string::npos && sanitized.find("${")==std::string::npos,"Untrusted level names");
    require(AndroidRetirement::menuAllowedWhen(true,"quicklaunch") &&
        AndroidRetirement::commandAllowedWhen(true,"quick_resume","1:adventure") &&
        !AndroidRetirement::commandAllowedWhen(true,"quick_level","0"),"Retirement preserves saves, blocks online");
    require(Edition::menuAllowed("quicklaunch") && Edition::commandAllowed("quick_resume","1:adventure"),"Both editions can resume saves");
    if(Edition::lite)require(!Edition::commandAllowed("quick_level","0"),"Lite cannot use online recommendations");
    std::ifstream file("assets/menus/quicklaunch.menu");
    require(bool(file),"Quick-launch MenuScript exists");
    const std::string script((std::istreambuf_iterator<char>(file)),{});
    MenuScript::Tables data{
        {"quick_saves",{{{"label","Slot 2 - Adventure"},{"choice","2:adventure"}}}},
        {"quick_levels",{{{"label","Example level"},{"index","0"}}}}
    };
    auto lines=MenuScript::parse(script);
    auto countCommand=[](const std::vector<MenuScript::Line>& rows,const std::string& command){
        return std::count_if(rows.begin(),rows.end(),[&](const auto& line){return line.parts.size()>=3 && line.parts[0]=="button" && line.parts[2]==command;});
    };
    auto offline=MenuScript::expand(lines,data,[](const std::string& key){return key=="quick_has_saves";});
    require(countCommand(offline,"quick_resume")==1 && countCommand(offline,"quick_level")==0,"Offline saves, no recommendations");
    auto full=MenuScript::expand(lines,data,[](const std::string& key){return key=="quick_has_saves"||key=="quick_online_enabled"||key=="quick_two_columns";});
    require(countCommand(full,"quick_resume")==1 && countCommand(full,"quick_level")==1,"Full recommendations and saves");
    auto empty=MenuScript::expand(lines,{},[](const std::string&){return false;});
    require(countCommand(empty,"quick_resume")==0 && countCommand(empty,"quick_level")==0,"No fake saves or recommendations");
    for(const auto* name:{"settingsabout","settingsupdater"}) {
        std::ifstream versionFile(std::string("assets/menus/")+name+".menu");
        require(bool(versionFile),"Version menu exists");
        const auto versionLines=MenuScript::parse(std::string((std::istreambuf_iterator<char>(versionFile)),{}));
        for(bool nightly:{false,true}) {
            const auto expanded=MenuScript::expand(versionLines,{},[&](const std::string& key){return nightly&&key=="nightly_build";});
            bool buildLabel=false,versionLabel=false;
            for(const auto& line:expanded) {
                if(line.parts.size()<2)continue;
                buildLabel|=line.parts[1].find("Build ID:")!=std::string::npos;
                versionLabel|=line.parts[1].find("Version:")==0||line.parts[1].find("Current Version:")==0;
            }
            require(buildLabel==nightly&&versionLabel!=nightly,"Nightly uses build ID, other channels use the version");
        }
    }
    std::cout<<"Quick launch tests passed\n";
}
