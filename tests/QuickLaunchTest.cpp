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
    require(dailyPicks(0,100).empty(),"Empty catalog");
    require(dailyPicks(1,100)==std::vector<std::size_t>{0},"Single level");
    require(dailyPicks(10,2)==std::vector<std::size_t>({6,7,8}),"Daily rotation");
    require(dailyPicks(10,3)==std::vector<std::size_t>({9,0,1}),"Wrap");
    std::set<std::size_t> shown;
    for(int day=0;day<10;++day)for(const auto i:dailyPicks(10,day))shown.insert(i);
    require(shown.size()==10,"Entire catalog gets exposure");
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
    std::cout<<"Quick launch tests passed\n";
}
