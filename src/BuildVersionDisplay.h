#pragma once
#include <string>

namespace BuildVersionDisplay {
inline std::string title(const std::string& version,const std::string& buildId,bool nightly) {
    if(nightly)return "Build "+(buildId.empty()?std::string("dev"):buildId);
    return "v"+(version.empty()?std::string("dev"):version);
}
} // namespace BuildVersionDisplay
