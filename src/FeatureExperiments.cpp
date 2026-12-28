#include "FeatureExperiments.h"
#include "AssetPath.h"
#include "AndroidRetirement.h"
#include "NetworkTransport.h"
#include <atomic>
#include <memory>

namespace FeatureExperiments {
namespace {
std::atomic<unsigned> revision{0};
std::filesystem::path experimentSaveRoot() {
    return std::filesystem::u8path(GetAppSaveRootPath());
}
std::unique_ptr<Session> session;
bool refreshStarted=false;
Session& experimentSession() {
    if(!session) session=std::make_unique<Session>(experimentSaveRoot());
    return *session;
}
void startConfigRefresh() {
    if(refreshStarted) return;
    refreshStarted=true;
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
}
}
void beginSession() {
    session.reset();
    refreshStarted=false;
    (void)experimentSession();
    revision.fetch_add(1,std::memory_order_release);
}
void refreshConfiguration() { startConfigRefresh(); }
bool enabledCached(FeatureId id) {
    return id==mainMenu || (isRegistered(id) && experimentSession().enabled(id));
}
bool setDisabledForNextLaunch(bool disabled) {
    (void)experimentSession();
    const auto root=experimentSaveRoot();
    auto prefs=loadPreferences(root);
    prefs.disabled=disabled;
    if(!savePreferences(root,prefs)) return false;
    revision.fetch_add(1,std::memory_order_release);
    return true;
}
bool cycleOverrideForNextLaunch(FeatureId id) {
    if(!isRegistered(id)) return false;
    (void)experimentSession();
    const auto root=experimentSaveRoot();
    auto prefs=loadPreferences(root);
    const auto next=static_cast<Override>((int(prefs.mode(id))+1)%3);
    if(next==Override::Automatic) prefs.overrides.erase(id);
    else prefs.overrides[id]=next;
    if(!savePreferences(root,prefs)) return false;
    revision.fetch_add(1,std::memory_order_release);
    return true;
}
bool disabledNow() { return experimentSession().preferences().disabled; }
bool disabledNextLaunch() { return loadPreferences(experimentSaveRoot()).disabled; }
bool enabled(FeatureId id) {
    if(id==mainMenu) return true;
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
