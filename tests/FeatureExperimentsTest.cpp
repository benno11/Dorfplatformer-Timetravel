#include "FeatureExperiments.h"
#include <chrono>
#include <cstdlib>
#include <iostream>

static void require(bool ok) {
    if(!ok) { std::cerr<<"Feature experiment assertion failed\n"; std::abort(); }
}
int main() {
    using namespace FeatureExperiments;
    for(int percent:{0,5,20,50,100}) {
        int count=0;
        for(int bucket=0;bucket<bucketCount;++bucket) count+=selected(bucket,percent);
        require(count==percent*100);
    }
    require(selected(499,5) && !selected(500,5));
    require(!selected(invalidBucket,100) && !selected(-1,100));
    require(!selected(0,-1) && !selected(0,101));

    // Independent repeated random draws have overlapping groups: with two
    // 5% experiments, expect approximately 0.25% in both. Deterministic
    // generator for reproducible tests, random_device for production draws.
    std::mt19937 testRandom(345982);
    int onlyOne=0,onlyTwo=0,both=0,neither=0;
    for(int i=0;i<200000;++i) {
        const bool a=selected(drawBucket(testRandom),5);
        const bool b=selected(drawBucket(testRandom),5);
        if(a && b) ++both;
        else if(a) ++onlyOne;
        else if(b) ++onlyTwo;
        else ++neither;
    }
    require(both>350 && both<650 && onlyOne>9000 && onlyOne<10000 &&
        onlyTwo>9000 && onlyTwo<10000 && neither>179000 && neither<182000);

    const std::string two=R"({"schema":1,"features":[{"id":1,"percentage":5},{"id":2,"percentage":20}]})";
    auto parsed=parseConfig(two);
    require(parsed && parsed->size()==2 && parsed->at(1)==5 && parsed->at(2)==20);
    require(parseConfig(serializeConfig(*parsed))==parsed);
    for(const std::string invalid:{
        "", "{}","[]",R"({"schema":2,"features":[]})",
        R"({"schema":1.0,"features":[]})",R"({"schema":true,"features":[]})",
        R"({"schema":1,"features":[{"id":1,"percentage":5},{"id":1,"percentage":20}]})",
        R"({"schema":1,"features":[{"id":0,"percentage":5}]})",
        R"({"schema":1,"features":[{"id":-1,"percentage":5}]})",
        R"({"schema":1,"features":[{"id":2147483648,"percentage":5}]})",
        R"({"schema":1,"features":[{"id":18446744073709551615,"percentage":5}]})",
        R"({"schema":1,"features":[{"id":1.5,"percentage":5}]})",
        R"({"schema":1,"features":[{"id":1,"percentage":5.5}]})",
        R"({"schema":1,"features":[{"id":1,"percentage":101}]})",
        R"({"schema":1,"features":[{"id":1,"percentage":-1}]})",
        R"({"schema":1,"features":[{"id":1,"percentage":true}]})"})
        require(!parseConfig(invalid));
    require(!parseConfig(std::string(maxConfigBytes+1,' ')));
    Configuration oversized;
    for(FeatureId id=1;id<=maxFeatures+1;++id) oversized.emplace(id,5);
    require(!parseConfig(serializeConfig(oversized)));

    const auto root=std::filesystem::temp_directory_path()/("feature-experiments-test-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    require(cachedConfig(root)==Configuration{{mainMenu,5}});
    require(writeFile(root/"main-menu-ab-bucket.txt","451\n"));
    require(writeFile(root/"main-menu-ab-percentage.txt","15\n"));
    require(cachedConfig(root)==Configuration{{mainMenu,15}});
    require(loadOrCreateBucket(root,mainMenu)==451);
    require(readNumber(bucketPath(root,mainMenu),9999)==451);
    require(writeFile(bucketPath(root,2),"1500\n"));
    require(cacheConfig(root,two));
    Session bothEnabled(root);
    require(bothEnabled.enabled(mainMenu) && bothEnabled.enabled(2) && !bothEnabled.enabled(3));
    require(!bothEnabled.enabled(0) && !bothEnabled.enabled(maxFeatureId+1));

    // A changed percentage for ID 1 doesn't affect ID 2 or reroll its bucket.
    require(cacheConfig(root,serializeConfig({{1,0},{2,20},{37,100}})));
    require(!cacheConfig(root,"bad") && cachedConfig(root).at(2)==20);
    require(bothEnabled.enabled(1) && bothEnabled.enabled(2) && !bothEnabled.enabled(37));
    Session next(root);
    require(!next.enabled(1) && next.enabled(2) && next.enabled(37));
    const auto newBucket=readNumber(bucketPath(root,37),9999);
    require(newBucket && *newBucket>=0 && *newBucket<bucketCount);
    Session afterRestart(root);
    require(afterRestart.enabled(37) && readNumber(bucketPath(root,37),9999)==newBucket);
    require(readNumber(bucketPath(root,1),9999)==451 && readNumber(bucketPath(root,2),9999)==1500);

    // Empty valid config turns off all experiments. Corrupt bucket fails closed.
    require(cacheConfig(root,serializeConfig({})));
    Session disabled(root);
    require(!disabled.enabled(1) && !disabled.enabled(2) && !disabled.enabled(37));
    require(cacheConfig(root,serializeConfig({{1,100},{2,100}})));
    require(writeFile(bucketPath(root,2),"10000\n"));
    Session corrupt(root);
    require(corrupt.enabled(1) && !corrupt.enabled(2));
    std::filesystem::remove_all(root);
    std::cout<<"Independent feature IDs, overlapping random groups, migration and backend cache tests passed ("
        <<both<<" of 200000 sample players selected both 5% features)\n";
}
