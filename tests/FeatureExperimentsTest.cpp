#include "FeatureExperiments.h"
#include "MenuScriptTemplate.h"
#include "EditionPolicy.h"
#include "ExperimentPolicy.h"
#include <chrono>
#include <cstdlib>
#include <iostream>

static void require(bool ok) {
    if(!ok) { std::cerr<<"Feature experiment assertion failed\n"; std::abort(); }
}
int main() {
    using namespace FeatureExperiments;
    for(int percent:{0,3,5,7,20,50,100}) {
        int count=0;
        for(int bucket=0;bucket<bucketCount;++bucket) count+=selected(bucket,percent);
        require(count==percent*100);
    }
    require(selected(299,3) && !selected(300,3));
    require(selected(499,5) && !selected(500,5));
    require(selected(699,7) && !selected(700,7));
    require(selected(674,6.75) && !selected(675,6.75));
    require(percentageLabel(7)=="7" && percentageLabel(6.75)=="6.75");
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
        R"({"schema":1,"features":[{"id":1,"percentage":5.555}]})",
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
    const Configuration defaults{{mainMenu,100},{slimLoading,7},{slimStartup,7},{slimGameOver,7},
        {unifiedMenus,3},{slimLevelIntro,5},{slimGameplayHud,5},{deadlinePartialFrames,0}};
    require(cachedConfig(root)==defaults);
    // Previous installations may have both pre-ID and ID-based bucket files.
    require(writeFile(root/"main-menu-ab-bucket.txt","451\n"));
    require(writeFile(root/"main-menu-ab-percentage.txt","15\n"));
    require(cachedConfig(root)==defaults);
    require(loadOrCreateBucket(root,mainMenu)==invalidBucket);
    require(!std::filesystem::exists(bucketPath(root,mainMenu)));
    require(writeFile(bucketPath(root,mainMenu),"451\n"));
    require(Session(std::filesystem::path{}).enabled(mainMenu));
    require(writeFile(bucketPath(root,2),"1500\n"));
    require(cacheConfig(root,two));
    Session bothEnabled(root);
    require(bothEnabled.enabled(mainMenu) && bothEnabled.enabled(2) && !bothEnabled.enabled(3));
    require(!bothEnabled.enabled(0) && !bothEnabled.enabled(maxFeatureId+1));

    // A stale percentage for retired ID 1 is ignored; ID 2 remains independent.
    require(cacheConfig(root,serializeConfig({{1,0},{2,20},{37,100}})));
    require(!cacheConfig(root,"bad") && cachedConfig(root).at(2)==20);
    require(bothEnabled.enabled(1) && bothEnabled.enabled(2) && !bothEnabled.enabled(37));
    Session next(root);
    require(next.enabled(mainMenu) && next.percentage(mainMenu)==100 && next.enabled(2) && next.enabled(37));
    const auto newBucket=readNumber(bucketPath(root,37),9999);
    require(newBucket && *newBucket>=0 && *newBucket<bucketCount);
    Session afterRestart(root);
    require(afterRestart.enabled(37) && readNumber(bucketPath(root,37),9999)==newBucket);
    require(readNumber(bucketPath(root,1),9999)==451 && readNumber(bucketPath(root,2),9999)==1500);

    // Empty valid config turns off actual experiments, not the permanent title.
    require(cacheConfig(root,serializeConfig({})));
    Session disabled(root);
    require(disabled.enabled(mainMenu) && !disabled.enabled(2) && !disabled.enabled(37));
    require(cacheConfig(root,serializeConfig({{1,100},{2,100}})));
    require(writeFile(bucketPath(root,2),"10000\n"));
    Session corrupt(root);
    require(corrupt.enabled(1) && !corrupt.enabled(2));
    // Reroll all features together, without changing the configured percentages,
    // the old buckets, or the behavior of a running session (even unqueried IDs).
    require(currentGeneration(root)==std::string{});
    require(cacheConfig(root,serializeConfig({{1,5},{2,20},{37,100},{49,5}})));
    require(writeFile(bucketPath(root,2),"1500\n"));
    require(writeFile(bucketPath(root,49),"499\n"));
    Session oldSession(root);
    require(oldSession.enabled(1));
    const auto configBefore=cachedConfig(root);
    require(reroll(root));
    const auto generation=currentGeneration(root);
    require(generation && validGeneration(*generation));
    require(cachedConfig(root)==configBefore);
    require(readNumber(bucketPath(root,1),9999)==451);
    require(readNumber(bucketPath(root,2),9999)==1500);
    require(oldSession.enabled(1) && oldSession.enabled(2) && oldSession.enabled(49));
    require(!std::filesystem::exists(bucketPath(root,1,*generation)));
    require(!std::filesystem::exists(bucketPath(root,2,*generation)));
    // Reroll never generates a bucket for the graduated main menu.
    require(writeFile(root/"main-menu-ab-bucket.txt","invalid\n"));
    require(loadOrCreateBucket(root,mainMenu,*generation)==invalidBucket);
    require(!std::filesystem::exists(bucketPath(root,mainMenu,*generation)));
    require(writeFile(bucketPath(root,2,*generation),"2000\n"));
    require(writeFile(bucketPath(root,49,*generation),"500\n"));
    Session rerolled(root);
    require(rerolled.enabled(mainMenu) && !rerolled.enabled(2) && !rerolled.enabled(49));
    require(rerolled.enabled(37));
    const auto rerolled37=readNumber(bucketPath(root,37,*generation),9999);
    require(rerolled37 && *rerolled37>=0 && *rerolled37<bucketCount);
    Session rerolledRestart(root);
    require(rerolledRestart.enabled(37) &&
        readNumber(bucketPath(root,37,*generation),9999)==rerolled37);
    require(reroll(root));
    const auto generation2=currentGeneration(root);
    require(generation2 && validGeneration(*generation2) && generation2!=generation);
    require(!std::filesystem::exists(bucketPath(root,37,*generation2)));
    require(rerolled.enabled(37));
    require(!validGeneration("../bad"));
    require(writeFile(generationPath(root),"../bad\n"));
    Session invalidGeneration(root);
    require(!invalidGeneration.enabled(37) && invalidGeneration.enabled(mainMenu));
    require(reroll(root) && currentGeneration(root) && validGeneration(*currentGeneration(root)));
    require(!reroll({}));
    require(!isRegistered(mainMenu) && isRegistered(slimLoading) && isRegistered(slimStartup) && isRegistered(slimGameOver) && isRegistered(unifiedMenus) && isRegistered(slimLevelIntro) && isRegistered(slimGameplayHud) && isRegistered(deadlinePartialFrames) && !isRegistered(17));
    const auto hudRoot=root/"intro-and-hud";
    for(int introBucket:{499,500}) for(int hudBucket:{499,500}) {
        require(writeFile(bucketPath(hudRoot,slimLevelIntro),std::to_string(introBucket)));
        require(writeFile(bucketPath(hudRoot,slimGameplayHud),std::to_string(hudBucket)));
        Session cohort(hudRoot);
        require(cohort.percentage(slimLevelIntro)==5 && cohort.percentage(slimGameplayHud)==5);
        require(cohort.enabled(slimLevelIntro)==(introBucket==499));
        require(cohort.enabled(slimGameplayHud)==(hudBucket==499));
    }
    require(cacheConfig(hudRoot,serializeConfig({{slimLevelIntro,100},{slimGameplayHud,0}})));
    Session serverChoice(hudRoot);
    require(serverChoice.enabled(slimLevelIntro) && !serverChoice.enabled(slimGameplayHud));
    Preferences hudOverrides;
    hudOverrides.overrides={{slimLevelIntro,Override::ForceOff},{slimGameplayHud,Override::ForceOn}};
    require(savePreferences(hudRoot,hudOverrides));
    Session forcedHud(hudRoot);
    require(!forcedHud.enabled(slimLevelIntro) && forcedHud.enabled(slimGameplayHud));
    hudOverrides.disabled=true;
    require(savePreferences(hudRoot,hudOverrides));
    Session disabledHud(hudRoot);
    require(!disabledHud.enabled(slimLevelIntro) && !disabledHud.enabled(slimGameplayHud));
    // Partial rendering is opt-in by default and respects the session/global override.
    const auto partialRoot=root/"partial-frames";
    Session partialOff(partialRoot);
    require(partialOff.percentage(deadlinePartialFrames)==0 && !partialOff.enabled(deadlinePartialFrames));
    Preferences partialPrefs;
    partialPrefs.overrides={{deadlinePartialFrames,Override::ForceOn}};
    require(savePreferences(partialRoot,partialPrefs));
    require(!partialOff.enabled(deadlinePartialFrames) && Session(partialRoot).enabled(deadlinePartialFrames));
    partialPrefs.disabled=true;
    require(savePreferences(partialRoot,partialPrefs) && !Session(partialRoot).enabled(deadlinePartialFrames));
    // The preview reserves the next launch's actual random bucket; listing
    // it repeatedly does not reroll. Unknown server IDs are only informational.
    const auto listRoot=root/"list-preview";
    require(cacheConfig(listRoot,serializeConfig({{mainMenu,0},{slimLoading,5},{17,100}})));
    require(writeFile(bucketPath(listRoot,slimLoading),"499\n"));
    Session listCurrent(listRoot);
    auto rows=collectStatus(listCurrent,listRoot);
    require(rows.size()==8 && rows[0].id==slimLoading && rows[0].available &&
        rows[0].name=="Slim loading screen" && rows[0].currentEnabled && rows[0].nextEnabled);
    require(rows[3].id==unifiedMenus && rows[3].available && !rows[3].currentEnabled);
    require(rows[4].id==slimLevelIntro && rows[4].available && rows[5].id==slimGameplayHud && rows[5].available);
    require(rows[6].id==deadlinePartialFrames && rows[6].available && !rows[6].currentEnabled && !rows[6].nextEnabled);
    require(rows[7].id==17 && !rows[7].available && !rows[7].currentEnabled &&
        !rows[7].nextEnabled && rows[7].nextPercentage==100);
    for(const auto& row:rows) require(row.id!=mainMenu);
    require(!std::filesystem::exists(bucketPath(listRoot,17)));
    require(reroll(listRoot));
    const auto listGeneration=currentGeneration(listRoot);
    require(listGeneration && validGeneration(*listGeneration));
    require(cacheConfig(listRoot,serializeConfig({{mainMenu,5},{slimLoading,5},{18,20}})));
    rows=collectStatus(listCurrent,listRoot);
    require(rows.size()==9 && rows[0].currentEnabled && rows[0].nextPercentage==5);
    require(rows[7].id==17 && rows[7].currentPercentage==100 && rows[7].nextPercentage==0 &&
        !rows[7].available);
    require(rows[8].id==18 && !rows[8].available && rows[8].nextPercentage==20);
    const auto previewBucket=readNumber(bucketPath(listRoot,slimLoading,*listGeneration),9999);
    require(previewBucket && rows[0].nextEnabled==selected(*previewBucket,5));
    const auto repeat=collectStatus(listCurrent,listRoot);
    require(repeat[0].nextEnabled==rows[0].nextEnabled &&
        readNumber(bucketPath(listRoot,slimLoading,*listGeneration),9999)==previewBucket);
    require(!std::filesystem::exists(bucketPath(listRoot,mainMenu,*listGeneration)));
    Session actualNextLaunch(listRoot);
    require(actualNextLaunch.enabled(slimLoading)==rows[0].nextEnabled && actualNextLaunch.enabled(mainMenu));
    require(cacheConfig(listRoot,serializeConfig({})));
    const auto disabledPreview=collectStatus(listCurrent,listRoot);
    require(disabledPreview[0].available && disabledPreview[0].currentEnabled &&
        !disabledPreview[0].nextEnabled && disabledPreview[0].nextPercentage==0);

    // Explicit overrides work independently, and global disable takes priority.
    const auto overrideRoot=root/"override-test";
    require(cacheConfig(overrideRoot,serializeConfig({{1,6.75},{2,0},{3,100},{4,7},{5,3}})));
    require(cachedConfig(overrideRoot).at(mainMenu)==100);
    require(writeFile(bucketPath(overrideRoot,slimStartup),"0\n"));
    require(writeFile(bucketPath(overrideRoot,slimGameOver),"699\n"));
    require(writeFile(bucketPath(overrideRoot,unifiedMenus),"299\n"));
    Session beforeOverrides(overrideRoot);
    require(beforeOverrides.enabled(unifiedMenus));
    require(writeFile(bucketPath(overrideRoot,unifiedMenus),"300\n"));
    Session outsideUnified(overrideRoot);
    require(!outsideUnified.enabled(unifiedMenus) && beforeOverrides.enabled(unifiedMenus));
    require(!beforeOverrides.enabled(slimLoading) && beforeOverrides.enabled(slimStartup) && beforeOverrides.enabled(slimGameOver));
    Preferences prefs;
    prefs.overrides={{mainMenu,Override::ForceOff},{slimLoading,Override::ForceOn},{slimStartup,Override::ForceOff},{unifiedMenus,Override::ForceOn}};
    require(savePreferences(overrideRoot,prefs));
    Session forced(overrideRoot);
    require(forced.enabled(unifiedMenus) && forced.enabled(mainMenu) && forced.preferences().mode(mainMenu)==Override::Automatic);
    require(forced.enabled(slimLoading) && !forced.enabled(slimStartup) && forced.enabled(slimGameOver));
    require(!beforeOverrides.enabled(slimLoading) && beforeOverrides.enabled(slimStartup));
    auto preview=collectStatus(beforeOverrides,overrideRoot);
    require(preview[0].nextEnabled && preview[0].nextOverride==Override::ForceOn && !preview[1].nextEnabled);
    prefs.overrides[unifiedMenus]=Override::ForceOff;
    require(savePreferences(overrideRoot,prefs));
    require(!Session(overrideRoot).enabled(unifiedMenus));
    prefs.overrides[unifiedMenus]=Override::ForceOn;
    prefs.disabled=true;
    require(savePreferences(overrideRoot,prefs));
    Session allOff(overrideRoot);
    for(const auto& feature:registeredFeatures) require(!allOff.enabled(feature.id));
    require(allOff.enabled(mainMenu));
    require(reroll(overrideRoot));
    require(loadPreferences(overrideRoot).mode(slimLoading)==Override::ForceOn);
    prefs.disabled=false;
    require(savePreferences(overrideRoot,prefs));
    Session reenabled(overrideRoot);
    require(reenabled.enabled(slimLoading) && !reenabled.enabled(slimStartup) && reenabled.enabled(unifiedMenus));
    require(writeFile(preferencesPath(overrideRoot),"corrupt"));
    Session corruptPreferences(overrideRoot);
    require(!corruptPreferences.enabled(slimLoading) && corruptPreferences.enabled(mainMenu));

    // Check the installed MenuScript expands the status rows and exposes the
    // reroll action, including in Lite and stable builds.
    std::ifstream menuFile("assets/menus/settingsexperiments.menu");
    require(bool(menuFile));
    const std::string menuSource((std::istreambuf_iterator<char>(menuFile)),std::istreambuf_iterator<char>());
    MenuScript::Tables data;
    data["feature_experiments"].push_back({{"id","2"},{"name","Slim loading screen"},
        {"current","ENABLED"},{"next","DISABLED"},{"current_percent","5"},{"next_percent","0"},{"available","true"},{"override","AUTOMATIC"}});
    data["feature_experiments"].push_back({{"id","8"},{"name","Deadline-based partial frames"},
        {"current","DISABLED"},{"next","ENABLED"},{"current_percent","0"},{"next_percent","0"},{"available","true"},{"override","FORCE ON"}});
    const auto expanded=MenuScript::expand(MenuScript::parse(menuSource),data,[](const std::string&){return false;});
    bool foundCurrent=false,foundNext=false,foundReroll=false,foundOverride=false,foundToggle=false,foundDeadlineOverride=false;
    for(const auto& line:expanded) {
        if(line.parts.size()>=2 && line.parts[0]=="text") {
            foundCurrent|=line.parts[1]=="Current: ENABLED (5%)";
            foundNext|=line.parts[1]=="On restart: DISABLED (0%)";
        }
        if(line.parts.size()>=3 && line.parts[0]=="button") {
            foundReroll|=line.parts[2]=="reroll_feature_experiments";
            foundToggle|=line.parts[2]=="toggle_feature_experiments";
            foundOverride|=line.parts.size()==4 && line.parts[2]=="override_feature_experiment" && line.parts[3]=="2";
            foundDeadlineOverride|=line.parts.size()==4 && line.parts[2]=="override_feature_experiment" && line.parts[3]=="8";
        }
    }
    require(foundCurrent && foundNext && foundReroll && foundOverride && foundToggle && foundDeadlineOverride);
    require(Edition::menuAllowed("settingsexperiments") &&
        Edition::commandAllowed("reroll_feature_experiments",""));
    require(ExperimentPolicy::menuAllowed("3.0.1","settingsexperiments") &&
        ExperimentPolicy::commandAllowed("3.0.1","reroll_feature_experiments",""));
    std::filesystem::remove_all(root);
    std::cout<<"Independent feature IDs, overlapping random groups, migration, reroll, next-launch preview and backend cache tests passed ("
        <<both<<" of 200000 sample players selected both 5% features)\n";
}
