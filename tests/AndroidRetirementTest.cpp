#include "AndroidRetirement.h"
#include <stdexcept>
#include <iostream>
static void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
int main(){
    using namespace AndroidRetirement;
    require(!reached(2026,12,31),"No retirement before January 1, 2027");
    require(reached(2027,1,1),"Retire at the beginning of January 1, 2027");
    require(reached(2027,1,2)&&reached(2027,2,1)&&reached(2028,1,1),"Retirement continues after the cutoff");
    require(stage(2026,12,31)==0 && stage(2027,1,1)==1,"January starts offline retirement");
    require(stage(2027,2,1)==2 && stage(2027,2,28)==2,"February displays the final warning");
    require(stage(2027,3,1)==3 && stage(2028,1,1)==3,"March and later are quit-only");
    require(!menuAllowedWhen(true,"settingsmods"),"Mod management is unavailable in every retirement stage");
    for(auto command:{"mod_scan","mod_toggle","mod_import","mod_action","mod_restart"})
        require(!commandAllowedWhen(true,command,""),"Retired Android builds cannot invoke mod commands");
    for(auto menu:{"mainedit","onlinelevels","locallevels","savedlevels","settingsaccount","settingsupdater","editorresize"}){
        require(!menuAllowedWhen(true,menu),"Retired build must not open editor or online menus");
        require(menuAllowedWhen(false,menu),"Unretired platforms retain menus");
    }
    for(auto command:{"get","updater","levels","edit_level","upload_level","vote_online_level","remove_saved_level","account_login","account_open"}){
        require(!commandAllowedWhen(true,command,""),"Online/editor commands must be blocked");
        require(commandAllowedWhen(false,command,""),"Unretired platforms retain commands");
    }
    require(!commandAllowedWhen(true,"toggle","level_select_enabled"),"Settings cannot reenable the editor");
    require(!commandAllowedWhen(true,"popup","settingsaccount"),"Popup navigation cannot bypass restrictions");
    for(auto command:{"campaign","save_slot","saved","world","hardmode","android_retirement_continue","quit"})
        require(commandAllowedWhen(true,command,""),"Offline campaign and retirement confirmation remain available");
    require(menuAllowedWhen(true,"androidretirement")&&menuAllowedWhen(true,"mainplay"),"Startup gate and campaign stay accessible");
#if !defined(__ANDROID__)
    require(!active()&&!required(),"Other platforms must never retire");
#endif
    std::cout<<"Android retirement date boundaries and offline restrictions passed\n";
}
