#pragma once
#include <atomic>
#include <ctime>
#include <string>
namespace AndroidRetirement {
inline bool reached(int year,int month,int day){return year>2027 || (year==2027 && (month>1 || (month==1 && day>=1)));}
inline bool active(){
#if defined(__ANDROID__)
    const auto now=std::time(nullptr);std::tm date{};
    if(!localtime_r(&now,&date))return false;
    return reached(date.tm_year+1900,date.tm_mon+1,date.tm_mday);
#else
    return false;
#endif
}
// Deliberately process-local: the confirmation must return on every startup.
inline std::atomic<bool> confirmed{false};
inline bool required(){return active()&&!confirmed.load();}
inline bool menuAllowedWhen(bool retired,const std::string& menu){
    if(!retired)return true;
    return menu!="mainedit" && menu!="locallevels" && menu!="onlinelevels" && menu!="leveldetail" &&
        menu!="settingsaccount" && menu!="settingsupdater" && menu.rfind("editor",0)!=0;
}
inline bool commandAllowedWhen(bool retired,const std::string& command,const std::string& arg){
    if(!retired)return true;
    if(command=="menu" || command=="popup")return menuAllowedWhen(retired,arg);
    if(command=="toggle" && arg=="level_select_enabled")return false;
    for(const char* blocked:{"get","updater","updater_progress","update_channel","server_update",
        "levels","custom","create_level","edit_level","delete_level","rename_level","resize_level",
        "upload_level","update_online_level","rate_online_level","vote_online_level","refresh_levels",
        "level_page","level_filter","level_detail"})if(command==blocked)return false;
    return command.rfind("account_",0)!=0;
}
inline bool menuAllowed(const std::string& menu){return menuAllowedWhen(active(),menu);}
inline bool commandAllowed(const std::string& command,const std::string& arg){return commandAllowedWhen(active(),command,arg);}

}
