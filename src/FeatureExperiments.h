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
#include <nlohmann/json.hpp>

namespace FeatureExperiments {
using FeatureId=std::uint32_t;
// Never reuse a released ID for a different feature.
inline constexpr FeatureId mainMenu=1;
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
inline std::filesystem::path bucketPath(const std::filesystem::path& root,FeatureId id) {
    return root/"feature-experiments"/"buckets"/(std::to_string(id)+".txt");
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
inline int loadOrCreateBucket(const std::filesystem::path& root,FeatureId id) {
    if(root.empty() || !validId(id)) return invalidBucket;
    const auto file=bucketPath(root,id);
    std::error_code ec;
    if(std::filesystem::exists(file,ec))
        return readNumber(file,bucketCount-1).value_or(invalidBucket);
    if(ec) return invalidBucket;
    int bucket=invalidBucket;
    // Feature 1 was shipped in preview builds before IDs existed. Migrate
    // its original random number, including fail-closed behavior on corruption.
    const auto legacy=root/"main-menu-ab-bucket.txt";
    if(id==mainMenu && std::filesystem::exists(legacy,ec)) {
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
    std::mutex mutex;
    std::map<FeatureId,bool> decisions;
public:
    explicit Session(std::filesystem::path saveRoot):root(std::move(saveRoot)),config(cachedConfig(root)) {}
    bool enabled(FeatureId id) {
        if(!validId(id)) return false;
        const auto percent=config.find(id);
        if(percent==config.end() || percent->second==0) return false;
        std::lock_guard<std::mutex> lock(mutex);
        if(auto it=decisions.find(id);it!=decisions.end()) return it->second;
        const bool decision=selected(loadOrCreateBucket(root,id),percent->second);
        decisions.emplace(id,decision);
        return decision;
    }
};

// Game-wide entry point: use after the save root and network runtime are set up.
bool enabled(FeatureId id);
}
