#pragma once
#include <cstdint>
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
inline constexpr FeatureId mainMenu=1;
struct FeatureDefinition { FeatureId id; const char* name; };
// Only features implemented in this binary are named/available in the UI.
inline constexpr FeatureDefinition registeredFeatures[]={{mainMenu,"New main menu"}};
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
using Configuration=std::map<FeatureId,int>;
inline bool validId(FeatureId id) { return id>0 && id<=maxFeatureId; }
inline bool selected(int bucket,int percentage) {
    return bucket>=0 && bucket<bucketCount && percentage>=0 && percentage<=100 &&
        bucket<percentage*(bucketCount/100);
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
                !item.contains("percentage") || !item["percentage"].is_number_integer()) return std::nullopt;
            const auto& id=item["id"];
            const auto& percent=item["percentage"];
            if(id<1 || id>maxFeatureId || percent<0 || percent>100) return std::nullopt;
            if(!config.emplace(id.get<FeatureId>(),percent.get<int>()).second) return std::nullopt;
        }
        return config;
    } catch(...) { return std::nullopt; }
}
inline std::string serializeConfig(const Configuration& config) {
    nlohmann::json entries=nlohmann::json::array();
    for(const auto& [id,percentage]:config)
        entries.push_back({{"id",id},{"percentage",percentage}});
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
    if(root.empty()) return {{mainMenu,5}};
    if(auto data=readFile(configPath(root),maxConfigBytes))
        if(auto config=parseConfig(*data)) return *config;
    // Keep this installation's previous percentage until the first new snapshot.
    return {{mainMenu,readNumber(root/"main-menu-ab-percentage.txt",100).value_or(5)}};
}
inline bool cacheConfig(const std::filesystem::path& root,const std::string& response) {
    if(root.empty()) return false;
    auto config=parseConfig(response);
    return config && writeFile(configPath(root),serializeConfig(*config));
}
inline int loadOrCreateBucket(const std::filesystem::path& root,FeatureId id,const std::string& generation="") {
    if(root.empty() || !validId(id) || (!generation.empty() && !validGeneration(generation))) return invalidBucket;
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
    // Feature 1 was shipped in preview builds before IDs existed. Migrate
    // its original random number, including fail-closed behavior on corruption.
    const auto legacy=root/"main-menu-ab-bucket.txt";
    if(generation.empty() && id==mainMenu && std::filesystem::exists(legacy,ec)) {
        bucket=readNumber(legacy,bucketCount-1).value_or(invalidBucket);
    } else {
        if(ec) return invalidBucket;
        try {
            std::random_device random;
            bucket=drawBucket(random); // separate random draw for every feature ID
        } catch(...) { return invalidBucket; }
    }
    if(bucket==invalidBucket) return invalidBucket;
    return writeFile(file,std::to_string(bucket)+"\n")?bucket:invalidBucket;
}

// Immutable percentage snapshot for a game session; cached random buckets are
// independent, so selecting one feature never excludes another.
class Session {
    const std::filesystem::path root;
    const Configuration config;
    const std::optional<std::string> generation;
    std::mutex mutex;
    std::map<FeatureId,bool> decisions;
public:
    explicit Session(std::filesystem::path saveRoot):root(std::move(saveRoot)),config(cachedConfig(root)),generation(currentGeneration(root)) {}
    const Configuration& configuration() const { return config; }
    int percentage(FeatureId id) const {
        const auto it=config.find(id);
        return it==config.end()?0:it->second;
    }
    bool enabled(FeatureId id) {
        if(!validId(id) || !generation) return false;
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
    int currentPercentage=0, nextPercentage=0;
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
        FeatureStatus status;
        status.id=id;
        status.available=name!=nullptr;
        status.name=name?name:"Not in this build";
        status.currentPercentage=current.percentage(id);
        status.nextPercentage=next.percentage(id);
        if(status.available) {
            status.currentEnabled=current.enabled(id);
            status.nextEnabled=next.enabled(id);
        }
        result.push_back(std::move(status));
    }
    return result;
}

// Game-wide entry point: use after the save root and network runtime are set up.
bool enabled(FeatureId id);
// Change all feature assignments for the next launch, without changing config or saves.
bool rerollForNextLaunch();
std::vector<FeatureStatus> statusList();
// Changes after a configuration refresh or reroll; cheap to poll on the list screen.
unsigned statusRevision();
}
