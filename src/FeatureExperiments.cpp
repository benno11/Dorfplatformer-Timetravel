#include "FeatureExperiments.h"
#include "AssetPath.h"
#include "AndroidRetirement.h"
#include "NetworkTransport.h"
#include <atomic>

namespace FeatureExperiments {
namespace {
std::atomic<unsigned> revision{0};
const std::filesystem::path& experimentSaveRoot() {
    static const auto root=std::filesystem::u8path(GetAppSaveRootPath());
    return root;
}
Session& experimentSession() {
    static Session session(experimentSaveRoot());
    return session;
}
void startConfigRefresh() {
    static const bool refreshStarted=[] {
        // The offline integrated/LAN mode stays offline; use the last valid
        // snapshot (or compiled defaults) without logging in or sending buckets.
        if(!AndroidRetirement::active() && !GetLocalServerPreferences().enabled && GetNetworkRuntime()) {
            try {
                (void)SubmitNetworkOperation([saveRoot=experimentSaveRoot()] {
                    const auto response=ReadUpdateManifest(configUrl);
                    if(cacheConfig(saveRoot,response)) revision.fetch_add(1,std::memory_order_release);
                });
            } catch(...) { /* keep last known configuration */ }
        }
        return true;
    }();
    (void)refreshStarted;
}
}
bool enabled(FeatureId id) {
    if(!isRegistered(id)) return false;
    auto& session=experimentSession();
    startConfigRefresh();
    return session.enabled(id);
}
bool rerollForNextLaunch() {
    // Pin today's configuration and bucket generation even if the settings
    // menu is opened before the first feature is queried.
    (void)experimentSession();
    if(!reroll(experimentSaveRoot())) return false;
    revision.fetch_add(1,std::memory_order_release);
    return true;
}
std::vector<FeatureStatus> statusList() {
    auto& session=experimentSession();
    startConfigRefresh();
    return collectStatus(session,experimentSaveRoot());
}
unsigned statusRevision() { return revision.load(std::memory_order_acquire); }
}
