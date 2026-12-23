#pragma once
#include <string>
#include <vector>

namespace LinuxVideoBackend {
// Explicit overrides always win. Auto mode prefers native Wayland on a
// Wayland session and X11 on an X11 session, with the other real driver as
// fallback when available. Never silently fall back to a headless driver.
inline std::vector<std::string> plan(const std::string& modern, const std::string& legacy,
                                    const std::string& session, bool waylandDisplay, bool xDisplay,
                                    bool waylandBuilt, bool x11Built) {
    if(!modern.empty())return {modern};
    if(!legacy.empty())return {legacy};
    const bool wayland=waylandBuilt&&(waylandDisplay||session=="wayland");
    const bool x11=x11Built&&xDisplay;
    std::vector<std::string> drivers;
    if(wayland&&(session=="wayland"||!x11)) {drivers.push_back("wayland");if(x11)drivers.push_back("x11");}
    else {if(x11)drivers.push_back("x11");if(wayland)drivers.push_back("wayland");}
    // Unknown session: SDL can discover a usable native backend itself.
    if(drivers.empty())drivers.push_back("");
    return drivers;
}
}
