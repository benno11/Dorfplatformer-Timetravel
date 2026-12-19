#pragma once
#include <array>
#include <istream>
#include <ostream>
#include <string>

namespace LocalServer {
inline constexpr const char* defaultUrl="http://127.0.0.1:8080";
struct Preferences {
    bool enabled=false;
    std::string url=defaultUrl;
};
// Deliberately accept only loopback and RFC1918 IPv4 addresses. No DNS,
// userinfo, paths or arbitrary Internet hosts in the unauthenticated mode.
inline std::string normalize(std::string input) {
    const auto first=input.find_first_not_of(" \t\r\n");
    if(first==std::string::npos) return {};
    input=input.substr(first,input.find_last_not_of(" \t\r\n")-first+1);
    if(input.size()>64) return {};
    std::string scheme="http://";
    if(input.rfind("http://",0)==0) input.erase(0,7);
    else if(input.rfind("https://",0)==0) {scheme="https://"; input.erase(0,8);}
    if(!input.empty() && input.back()=='/') input.pop_back();
    auto decimal=[](const std::string& value,int max)->int {
        if(value.empty() || value.size()>5 || (value.size()>1 && value.front()=='0')) return -1;
        int n=0;
        for(char ch:value) {if(ch<'0'||ch>'9') return -1; n=n*10+ch-'0'; if(n>max) return -1;}
        return n;
    };
    const auto colon=input.find(':');
    std::string host=input.substr(0,colon);
    const int port=colon==std::string::npos?8080:decimal(input.substr(colon+1),65535);
    if(port<=0) return {};
    if(host=="localhost") host="127.0.0.1";
    std::array<int,4> octets{};
    size_t from=0;
    for(size_t i=0;i<octets.size();++i) {
        const auto dot=host.find('.',from);
        if((i==3)!=(dot==std::string::npos)) return {};
        octets[i]=decimal(host.substr(from,dot==std::string::npos?dot:dot-from),255);
        if(octets[i]<0) return {};
        if(dot!=std::string::npos) from=dot+1;
    }
    const auto a=octets[0], b=octets[1];
    if(!(a==127 || a==10 || (a==172 && b>=16 && b<=31) || (a==192 && b==168))) return {};
    return scheme+host+":"+std::to_string(port);
}
inline Preferences read(std::istream& stream) {
    std::string mode,url;
    if(!std::getline(stream,mode) || !std::getline(stream,url)) return {};
    if(!mode.empty()&&mode.back()=='\r') mode.pop_back();
    url=normalize(url);
    if(url.empty() || (mode!="local" && mode!="public")) return {};
    return {mode=="local",url};
}
inline bool write(std::ostream& stream,const Preferences& prefs) {
    const auto url=normalize(prefs.url);
    if(url.empty()) return false;
    stream<<(prefs.enabled?"local":"public")<<'\n'<<url<<'\n';
    return stream.good();
}
}
