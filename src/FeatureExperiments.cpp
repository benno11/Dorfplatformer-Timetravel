#include "FeatureExperiments.h"
#include "AssetPath.h"
#include "AndroidRetirement.h"
#include "NetworkTransport.h"

namespace FeatureExperiments {
bool enabled(FeatureId id) {
    // All callers share one snapshot; future features can query their IDs from
    // gameplay, menus, etc. A successful refresh affects the next launch.
    static const auto root=std::filesystem::u8path(GetAppSaveRootPath());
    static Session session(root);
    static const bool refreshStarted=[] {
        // The offline integrated/LAN mode stays offline; use the last valid
        // snapshot (or compiled defaults) without logging in or sending buckets.
        if(!AndroidRetirement::active() && !GetLocalServerPreferences().enabled && GetNetworkRuntime()) {
            try {
                (void)SubmitNetworkOperation([saveRoot=root] {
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
}
