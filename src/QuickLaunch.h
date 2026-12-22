#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace QuickLaunch {
inline constexpr std::uint64_t slideMilliseconds=220;

inline constexpr std::uint64_t rotationMilliseconds=15000;
inline constexpr std::size_t recommendationCount=3;

// Rotate across the complete, ID-sorted public catalog, not just the first
// search page or the most downloaded levels. Wrap at the end of the catalog.
inline std::vector<std::size_t> rotationPicks(std::size_t count,std::uint64_t round,std::size_t limit=recommendationCount) {
    std::vector<std::size_t> picks;
    if(!count || !limit)return picks;
    limit=std::min(limit,count);
    const auto start=static_cast<std::size_t>((round%count)*limit%count);
    for(std::size_t i=0;i<limit;++i)picks.push_back((start+i)%count);
    return picks;
}
// A newly shown set gets a full 15 seconds. Use a monotonic clock for the
// interval, and a wall-clock seed only to vary the first set across openings.
struct Rotation {
    std::uint64_t round=0, shownAt=0;
    bool started=false;
    void begin(std::uint64_t now,std::uint64_t seed) {
        round=seed;shownAt=now;started=true;
    }
    void restartInterval(std::uint64_t now) {if(started)shownAt=now;}
    bool advanceIfDue(std::uint64_t now,std::size_t count,bool interacting=false) {
        if(!started||interacting||count<=recommendationCount||now<shownAt||now-shownAt<rotationMilliseconds)return false;
        ++round;shownAt=now;return true;
    }
};
inline int slideOffset(int settledY,int hiddenY,std::uint64_t elapsed,bool closing=false) {
    const double t=std::clamp(double(elapsed)/slideMilliseconds,0.0,1.0);
    const double fraction=closing?t*t:(1.0-t)*(1.0-t)*(1.0-t);
    return static_cast<int>(std::lround(std::max(0,hiddenY-settledY)*fraction));
}
inline bool wideSheet(int w,int h) {return w>=640 && w>=h*1.35;}
inline bool swipeUp(float dx,float dy,float threshold) {
    return dy<=-threshold && std::abs(dx)<=-dy;
}
inline bool swipeDown(float dx,float dy,float threshold) {
    return dy>=threshold && std::abs(dx)<=dy;
}
// Recommendation text is data, never a new MenuScript placeholder or row.
inline std::string label(std::string_view input,std::size_t maxBytes=80) {
    std::string result;
    for(std::size_t i=0;i<input.size() && result.size()<maxBytes;) {
        const unsigned char c=static_cast<unsigned char>(input[i]);
        std::size_t n=(c<0x80)?1:(c>=0xc2&&c<=0xdf)?2:(c>=0xe0&&c<=0xef)?3:(c>=0xf0&&c<=0xf4)?4:1;
        if(i+n>input.size()||result.size()+n>maxBytes)break;
        if(c<32 || c==127 || (c=='$' && i+1<input.size()&&input[i+1]=='{'))result+=' ';
        else result.append(input.substr(i,n));
        i+=n;
    }
    return result;
}
struct SaveChoice { int slot=-1; bool hardmode=false; };
inline SaveChoice parseSaveChoice(std::string_view value) {
    if(value.size()<3||value[0]<'1'||value[0]>'3'||value[1]!=':')return {};
    const auto mode=value.substr(2);
    if(mode!="adventure"&&mode!="hardmode")return {};
    return {value[0]-'1',mode=="hardmode"};
}
}
