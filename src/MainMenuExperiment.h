#pragma once
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

namespace MainMenuExperiment {
inline constexpr int defaultPercentage = 5;
inline constexpr int bucketCount = 10000;
inline constexpr int invalidBucket = bucketCount;
inline constexpr const char* percentageUrl =
    "https://benno111.github.io/Dorfplatformer-API/main-menu-experiment-percentage.txt";

inline std::optional<int> parseNumber(const std::string& value, int maximum) {
    // Limit input size and reject negatives, fractions, and trailing junk.
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    const auto last = value.find_last_not_of(" \t\r\n");
    if (last-first >= 5) return std::nullopt;
    int number = 0;
    for (auto i=first; i<=last; ++i) {
        if (value[i]<'0' || value[i]>'9') return std::nullopt;
        number=number*10+(value[i]-'0');
    }
    if (number>maximum) return std::nullopt;
    return number;
}
inline bool useNewMenu(int bucket, int percentage) {
    return bucket>=0 && bucket<bucketCount && percentage>=0 && percentage<=100 &&
           bucket<percentage*(bucketCount/100);
}
inline std::optional<int> readNumber(const std::filesystem::path& path, int maximum) {
    std::ifstream in(path, std::ios::binary);
    if(!in) return std::nullopt;
    char data[32]{};
    in.read(data,sizeof data);
    if(in.gcount()==sizeof data || in.bad()) return std::nullopt;
    return parseNumber(std::string(data,static_cast<std::size_t>(in.gcount())),maximum);
}
inline bool writeNumber(const std::filesystem::path& path, int value) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(),ec);
    if(ec) return false;
    auto temporary=path; temporary+=".tmp";
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(temporary,ec))) return false;
    {
        std::ofstream out(temporary,std::ios::trunc);
        if(!out) return false;
        out<<value<<'\n';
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
inline int loadOrCreateBucket(const std::filesystem::path& root) {
    // Separate from the release-update rollout; keep this cohort across upgrades.
    if(root.empty()) return invalidBucket;
    const auto file=root/"main-menu-ab-bucket.txt";
    std::error_code ec;
    const bool exists=std::filesystem::exists(file,ec);
    if(ec) return invalidBucket;
    if(exists) return readNumber(file,bucketCount-1).value_or(invalidBucket);
    try {
        std::random_device random;
        const int bucket=std::uniform_int_distribution<int>(0,bucketCount-1)(random);
        return writeNumber(file,bucket)?bucket:invalidBucket;
    } catch(...) { return invalidBucket; }
}
inline int cachedPercentage(const std::filesystem::path& root) {
    return readNumber(root/"main-menu-ab-percentage.txt",100).value_or(defaultPercentage);
}
inline bool cachePercentage(const std::filesystem::path& root,const std::string& response) {
    if(root.empty()) return false;
    const auto percentage=parseNumber(response,100);
    return percentage && writeNumber(root/"main-menu-ab-percentage.txt",*percentage);
}
}
