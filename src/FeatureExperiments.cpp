#include "FeatureExperiments.h"
#include "AssetPath.h"
#include "AndroidRetirement.h"
#include "NetworkTransport.h"

namespace FeatureExperiments {
namespace {
const std::filesystem::path& experimentSaveRoot() {
    static const auto root=std::filesystem::u8path(GetAppSaveRootPath());
    return root;
}
Session& experimentSession() {
    static Session session(experimentSaveRoot());
    return session;
}
}
bool enabled(FeatureId id) {
    // All callers share one snapshot; future features can query their IDs from
    // gameplay, menus, etc. A successful refresh affects the next launch.
    auto& session=experimentSession();
    static const bool refreshStarted=[] {
        // The offline integrated/LAN mode stays offline; use the last valid
        // snapshot (or compiled defaults) without logging in or sending buckets.
        if(!AndroidRetirement::active() && !GetLocalServerPreferences().enabled && GetNetworkRuntime()) {
            try {
                (void)SubmitNetworkOperation([saveRoot=experimentSaveRoot()] {
                    const auto response=ReadUpdateManifest(configUrl);
                    cacheConfig(saveRoot,response);
                });
            } catch(...) { /* keep last known configuration */ }
        }
        return true;
    }();
    (void)refreshStarted;
    return session.enabled(id);
}
bool rerollForNextLaunch() {
    // Pin today's configuration and bucket generation even if the settings
    // menu is opened before the first feature is queried.
    (void)experimentSession();
    return reroll(experimentSaveRoot());
}
}
