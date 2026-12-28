#pragma once
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

namespace FeatureExperiments {
using FeatureId=std::uint32_t;
// Never reuse a released ID for a different feature.
inline constexpr FeatureId mainMenu=1; // Graduated, reserved permanently for compatibility.
inline constexpr FeatureId slimLoading=2;
inline constexpr FeatureId slimStartup=3;
inline constexpr FeatureId slimGameOver=4;
inline constexpr FeatureId unifiedMenus=5;
inline constexpr FeatureId slimLevelIntro=6;
inline constexpr FeatureId slimGameplayHud=7;
inline constexpr FeatureId deadlinePartialFrames=8;
struct FeatureDefinition { FeatureId id; const char* name; };
// Only features implemented in this binary are named/available in the UI.
inline constexpr FeatureDefinition registeredFeatures[]={
    {slimLoading,"Slim loading screen"},
    {slimStartup,"Slim startup screen"}, {slimGameOver,"Slim game over popup"},
    {unifiedMenus,"Unified menu design and icons"}, {slimLevelIntro,"Slim level intro cards"},
    {slimGameplayHud,"Slim gameplay interface"},
    {deadlinePartialFrames,"Deadline-based partial frames"}
};
inline bool isRegistered(FeatureId id) {
    for(const auto& feature:registeredFeatures) if(feature.id==id) return true;
    return false;
}
inline constexpr FeatureId maxFeatureId=2147483647;
inline constexpr int bucketCount=10000;
inline constexpr int invalidBucket=bucketCount;
inline constexpr std::size_t maxConfigBytes=65536;
inline constexpr std::size_t maxFeatures=256;
inline constexpr const char* configUrl=
    "https://benno111.github.io/Dorfplatformer-API/feature-experiments.json";
using Configuration=std::map<FeatureId,double>;
inline bool validId(FeatureId id) { return id>0 && id<=maxFeatureId; }
inline bool validPercentage(double percentage) {
    return std::isfinite(percentage) && percentage>=0 && percentage<=100 &&
        std::abs(percentage*100-std::round(percentage*100))<1e-7;
}
inline bool selected(int bucket,double percentage) {
    return bucket>=0 && bucket<bucketCount && validPercentage(percentage) &&
        bucket<std::lround(percentage*(bucketCount/100));
}
inline std::string percentageLabel(double percentage) {
    const auto bp=std::lround(percentage*100);
    auto label=std::to_string(bp/100);
    if(bp%100) {
        label+="."+std::to_string(100+bp%100).substr(1);
        if(label.back()=='0') label.pop_back();
    }
    return label;
}

// Validate the whole response before replacing a last-known-good configuration.
// A missing feature in a valid snapshot is disabled. Never download executable code.
inline std::optional<Configuration> parseConfig(const std::string& body) {
    if(body.empty() || body.size()>maxConfigBytes) return std::nullopt;
    try {
        const auto json=nlohmann::json::parse(body);
        if(!json.is_object() || !json.contains("schema") ||
            !json["schema"].is_number_integer() || json["schema"]!=1 ||
            !json.contains("features") || !json["features"].is_array() ||
            json["features"].size()>maxFeatures) return std::nullopt;
        Configuration config;
        for(const auto& item:json["features"]) {
            if(!item.is_object() || !item.contains("id") || !item["id"].is_number_integer() ||
                !item.contains("percentage") || !item["percentage"].is_number()) return std::nullopt;
            const auto& id=item["id"];
            const auto& percent=item["percentage"];
            if(id<1 || id>maxFeatureId || !validPercentage(percent.get<double>())) return std::nullopt;
            if(!config.emplace(id.get<FeatureId>(),percent.get<double>()).second) return std::nullopt;
        }
        return config;
    } catch(...) { return std::nullopt; }
}
inline std::string serializeConfig(const Configuration& config) {
    nlohmann::json entries=nlohmann::json::array();
    for(const auto& [id,percentage]:config)
        entries.push_back({{"id",id},{"percentage",percentage==std::floor(percentage)?nlohmann::json(int(percentage)):nlohmann::json(percentage)}});
    return nlohmann::json({{"schema",1},{"features",entries}}).dump(2)+"\n";
}
inline std::optional<std::string> readFile(const std::filesystem::path& path,std::size_t limit) {
    std::ifstream in(path,std::ios::binary);
    if(!in) return std::nullopt;
    std::string data(limit+1,'\0');
    in.read(data.data(),static_cast<std::streamsize>(data.size()));
    const auto size=static_cast<std::size_t>(in.gcount());
    if(size>limit || in.bad()) return std::nullopt;
    data.resize(size);
    return data;
}
inline std::optional<int> readNumber(const std::filesystem::path& path,int maximum) {
    const auto data=readFile(path,32);
    if(!data) return std::nullopt;
    const auto first=data->find_first_not_of(" \t\r\n");
    if(first==std::string::npos) return std::nullopt;
    const auto last=data->find_last_not_of(" \t\r\n");
    if(last-first>=5) return std::nullopt;
    int number=0;
    for(auto i=first;i<=last;++i) {
        if((*data)[i]<'0' || (*data)[i]>'9') return std::nullopt;
        number=number*10+((*data)[i]-'0');
    }
    return number<=maximum?std::optional<int>(number):std::nullopt;
}
inline bool writeFile(const std::filesystem::path& path,const std::string& data) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(),ec);
    if(ec) return false;
    auto temporary=path; temporary+=".tmp";
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(temporary,ec))) return false;
    {
        std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
        if(!out) return false;
        out<<data;
        out.close();
        if(!out) return false;
    }
    std::filesystem::rename(temporary,path,ec);
    if(ec) {
        std::filesystem::remove(temporary,ec);
        return false;
    }
    return true;
}
// Generation zero uses existing preview-build buckets. A reroll changes one
// small pointer atomically; live sessions continue using their original folder.
inline std::filesystem::path generationPath(const std::filesystem::path& root) {
    return root/"feature-experiments"/"generation.txt";
}
inline bool validGeneration(const std::string& value) {
    if(value.size()!=32) return false;
    for(char ch:value) if(!((ch>='0' && ch<='9') || (ch>='a' && ch<='f'))) return false;
    return true;
}
inline std::optional<std::string> currentGeneration(const std::filesystem::path& root) {
    if(root.empty()) return std::nullopt;
    std::error_code ec;
    const auto path=generationPath(root);
    const bool exists=std::filesystem::exists(path,ec);
    if(ec) return std::nullopt;
    if(!exists) return std::string{}; // existing installations keep their buckets
    auto data=readFile(path,33);
    if(!data) return std::nullopt;
    if(!data->empty() && data->back()=='\n') data->pop_back();
    if(!validGeneration(*data)) return std::nullopt;
    return *data;
}
inline std::filesystem::path bucketFolder(const std::filesystem::path& root,const std::string& generation) {
    const auto dir=root/"feature-experiments";
    return generation.empty()?dir/"buckets":dir/"generations"/generation/"buckets";
}
inline std::filesystem::path bucketPath(const std::filesystem::path& root,FeatureId id,const std::string& generation="") {
    return bucketFolder(root,generation)/(std::to_string(id)+".txt");
}
inline bool reroll(const std::filesystem::path& root) {
    if(root.empty()) return false;
    const auto current=currentGeneration(root);
    try {
        std::random_device random;
        std::uniform_int_distribution<int> nibble(0,15);
        constexpr char hex[]="0123456789abcdef";
        for(int attempt=0;attempt<4;++attempt) {
            std::string next;
            for(int i=0;i<32;++i) next+=hex[nibble(random)];
            if(current && *current==next) continue;
            std::error_code ec;
            if(std::filesystem::exists(bucketFolder(root,next).parent_path(),ec)) continue;
            if(ec) return false;
            return writeFile(generationPath(root),next+"\n");
        }
    } catch(...) { /* random source unavailable */ }
    return false;
}
inline std::filesystem::path configPath(const std::filesystem::path& root) {
    return root/"feature-experiments"/"config.json";
}
template<class URBG> int drawBucket(URBG& random) {
    return std::uniform_int_distribution<int>(0,bucketCount-1)(random);
}
inline Configuration cachedConfig(const std::filesystem::path& root) {
    if(!root.empty()) {
        if(auto data=readFile(configPath(root),maxConfigBytes)) {
            if(auto config=parseConfig(*data)) {
                // Older cached or downloaded snapshots cannot un-graduate the title.
                (*config)[mainMenu]=100;
                return *config;
            }
        }
    }
    return {{mainMenu,100},{slimLoading,7},{slimStartup,7},{slimGameOver,7},
        {unifiedMenus,3},{slimLevelIntro,5},{slimGameplayHud,5},{deadlinePartialFrames,0}};
}
inline bool cacheConfig(const std::filesystem::path& root,const std::string& response) {
    if(root.empty()) return false;
    auto config=parseConfig(response);
    return config && writeFile(configPath(root),serializeConfig(*config));
}
inline int loadOrCreateBucket(const std::filesystem::path& root,FeatureId id,const std::string& generation="") {
    if(root.empty() || !validId(id) || id==mainMenu || (!generation.empty() && !validGeneration(generation))) return invalidBucket;
    // Current and preview sessions may be queried concurrently. A shared lock
    // prevents either session from overwriting the other's first random draw.
    static std::mutex bucketMutex;
    std::lock_guard<std::mutex> storageLock(bucketMutex);
    const auto file=bucketPath(root,id,generation);
    std::error_code ec;
    if(std::filesystem::exists(file,ec))
        return readNumber(file,bucketCount-1).value_or(invalidBucket);
    if(ec) return invalidBucket;
    int bucket=invalidBucket;
    try {
        std::random_device random;
        bucket=drawBucket(random); // separate random draw for every remaining feature ID
    } catch(...) { return invalidBucket; }
    if(bucket==invalidBucket) return invalidBucket;
    return writeFile(file,std::to_string(bucket)+"\n")?bucket:invalidBucket;
}

// Overrides are installation-local, independent of server percentages and rerolls.
// All controls take effect on the next launch so already-open screens cannot switch.
enum class Override { Automatic=0, ForceOn=1, ForceOff=2 };
inline const char* overrideLabel(Override value) {
    switch(value) {
        case Override::ForceOn: return "FORCE ON";
        case Override::ForceOff: return "FORCE OFF";
        default: return "AUTOMATIC";
    }
}
inline std::filesystem::path preferencesPath(const std::filesystem::path& root) {
    return root/"feature-experiments"/"preferences.json";
}
struct Preferences {
    bool disabled=false;
    std::map<FeatureId,Override> overrides;
    Override mode(FeatureId id) const {
        if(id==mainMenu) return Override::Automatic; // Historical overrides are inert.
        const auto it=overrides.find(id);
        return it==overrides.end()?Override::Automatic:it->second;
    }
};
inline Preferences loadPreferences(const std::filesystem::path& root) {
    if(root.empty()) return {true,{}};
    std::error_code ec;
    if(!std::filesystem::exists(preferencesPath(root),ec)) return {bool(ec),{}};
    const auto data=readFile(preferencesPath(root),maxConfigBytes);
    if(!data) return {true,{}};
    try {
        const auto json=nlohmann::json::parse(*data);
        if(!json.is_object() || json.value("schema",0)!=1 ||
            !json.contains("disabled") || !json["disabled"].is_boolean() ||
            !json.contains("overrides") || !json["overrides"].is_array() ||
            json["overrides"].size()>maxFeatures) return {true,{}};
        Preferences result;
        result.disabled=json["disabled"].get<bool>();
        for(const auto& item:json["overrides"]) {
            if(!item.is_object() || !item.contains("id") || !item["id"].is_number_integer() ||
                item["id"]<1 || item["id"]>maxFeatureId ||
                !item.contains("mode") || !item["mode"].is_number_integer() ||
                item["mode"]<0 || item["mode"]>2) return {true,{}};
            if(!result.overrides.emplace(item["id"].get<FeatureId>(),static_cast<Override>(item["mode"].get<int>())).second)
                return {true,{}};
        }
        return result;
    } catch(...) { return {true,{}}; }
}
inline bool savePreferences(const std::filesystem::path& root,const Preferences& prefs) {
    if(root.empty() || prefs.overrides.size()>maxFeatures) return false;
    nlohmann::json entries=nlohmann::json::array();
    for(const auto& [id,mode]:prefs.overrides) {
        if(!validId(id) || int(mode)<0 || int(mode)>2) return false;
        entries.push_back({{"id",id},{"mode",int(mode)}});
    }
    return writeFile(preferencesPath(root),nlohmann::json({{"schema",1},{"disabled",prefs.disabled},{"overrides",entries}}).dump(2)+"\n");
}

// Immutable percentage snapshot for a game session; cached random buckets are
// independent, so selecting one feature never excludes another.
class Session {
    const std::filesystem::path root;
    const Configuration config;
    const Preferences prefs;
    const std::optional<std::string> generation;
    std::mutex mutex;
    std::map<FeatureId,bool> decisions;
public:
    explicit Session(std::filesystem::path saveRoot):root(std::move(saveRoot)),config(cachedConfig(root)),prefs(loadPreferences(root)),generation(currentGeneration(root)) {}
    const Configuration& configuration() const { return config; }
    const Preferences& preferences() const { return prefs; }
    double percentage(FeatureId id) const {
        const auto it=config.find(id);
        return it==config.end()?0:it->second;
    }
    bool enabled(FeatureId id) {
        if(id==mainMenu) return true; // Permanent: no RNG, override or global disable.
        if(!validId(id) || prefs.disabled) return false;
        const auto mode=prefs.mode(id);
        if(mode!=Override::Automatic && isRegistered(id)) return mode==Override::ForceOn;
        if(!generation) return false;
        const auto percent=config.find(id);
        if(percent==config.end() || percent->second==0) return false;
        std::lock_guard<std::mutex> lock(mutex);
        if(auto it=decisions.find(id);it!=decisions.end()) return it->second;
        const bool decision=selected(loadOrCreateBucket(root,id,*generation),percent->second);
        decisions.emplace(id,decision);
        return decision;
    }
};

struct FeatureStatus {
    FeatureId id=0;
    std::string name;
    bool available=false, currentEnabled=false, nextEnabled=false;
    double currentPercentage=0, nextPercentage=0;
    Override currentOverride=Override::Automatic, nextOverride=Override::Automatic;
};

// Preview the *persisted* next generation rather than drawing a transient
// extra random number. A new Session at restart reads those exact buckets.
inline std::vector<FeatureStatus> collectStatus(Session& current,const std::filesystem::path& root) {
    Session next(root);
    std::map<FeatureId,const char*> ids;
    for(const auto& [id,percent]:current.configuration()) ids.try_emplace(id,nullptr);
    for(const auto& [id,percent]:next.configuration()) ids.try_emplace(id,nullptr);
    for(const auto& feature:registeredFeatures) ids[feature.id]=feature.name;
    std::vector<FeatureStatus> result;
    result.reserve(ids.size());
    for(const auto& [id,name]:ids) {
        if(id==mainMenu) continue; // Also hide the reserved ID in older backend snapshots.
        FeatureStatus status;
        status.id=id;
        status.available=name!=nullptr;
        status.name=name?name:"Not in this build";
        status.currentPercentage=current.percentage(id);
        status.nextPercentage=next.percentage(id);
        status.currentOverride=current.preferences().mode(id);
        status.nextOverride=next.preferences().mode(id);
        if(status.available) {
            status.currentEnabled=current.enabled(id);
            status.nextEnabled=next.enabled(id);
        }
        result.push_back(std::move(status));
    }
    return result;
}

// Begin a fresh session on every game launch (including in-process mobile restarts).
void beginSession();
void refreshConfiguration(); // asynchronous, independent of title selection
bool enabledCached(FeatureId id); // startup-safe: local data only
// Game-wide entry point: use after the save root and network runtime are set up.
bool enabled(FeatureId id);
bool setDisabledForNextLaunch(bool disabled);
bool cycleOverrideForNextLaunch(FeatureId id);
bool disabledNow();
bool disabledNextLaunch();
// Change all feature assignments for the next launch, without changing config or saves.
bool rerollForNextLaunch();
std::vector<FeatureStatus> statusList();
// Changes after a configuration refresh or reroll; cheap to poll on the list screen.
unsigned statusRevision();
}
