#pragma once
#include <atomic>
#include <ctime>
#include <string>
namespace AndroidRetirement {
// Retirement is announced in the UI: January removes editor/online/mod support,
// February warns about the final cutoff, and March shows a quit-only screen.
// There is no hidden delay, forced restart, or change to the installed edition.
inline int stage(int year,int month,int day){
    if(year<2027)return 0;
    if(year>2027 || month>=3)return 3;
    if(month==2)return 2;
    return month==1 && day>=1?1:0;
}
inline bool reached(int year,int month,int day){return stage(year,month,day)>0;}
inline int currentStage(){
#if defined(__ANDROID__)
    const auto now=std::time(nullptr);std::tm date{};
    if(!localtime_r(&now,&date))return 0;
    return stage(date.tm_year+1900,date.tm_mon+1,date.tm_mday);
#else
    return 0;
#endif
}
inline bool active(){return currentStage()>0;}
inline bool ended(){return currentStage()==3;}
// Deliberately process-local: the confirmation must return on every startup.
inline std::atomic<bool> confirmed{false};
inline bool required(){return ended() || (active()&&!confirmed.load());}
inline bool menuAllowedWhen(bool retired,const std::string& menu){
    if(!retired)return true;
    return menu!="mainedit" && menu!="locallevels" && menu!="onlinelevels" && menu!="savedlevels" && menu!="leveldetail" &&
        menu!="settingsaccount" && menu!="settingsserver" && menu!="settingsupdater" && menu!="settingsmods" && menu.rfind("editor",0)!=0;
}
inline bool commandAllowedWhen(bool retired,const std::string& command,const std::string& arg){
    if(!retired)return true;
    if(command=="menu" || command=="popup" || command=="back")return menuAllowedWhen(retired,arg);
    if(command=="toggle" && arg=="level_select_enabled")return false;
    for(const char* blocked:{"get","updater","updater_progress","update_channel","server_update",
        "levels","custom","create_level","edit_level","delete_level","rename_level","resize_level",
        "upload_level","update_online_level","rate_online_level","vote_online_level","refresh_levels",
        "level_page","level_filter","level_detail","quick_level","remove_saved_level"})if(command==blocked)return false;
    return command.rfind("account_",0)!=0 && command.rfind("mod_",0)!=0 && command.rfind("local_server_",0)!=0;
}
inline bool menuAllowed(const std::string& menu){return menuAllowedWhen(active(),menu);}
inline bool commandAllowed(const std::string& command,const std::string& arg){return commandAllowedWhen(active(),command,arg);}

inline bool gateLocked(const std::string& menu){return required() && (menu=="androidretirement" || menu=="androidended");}

}
