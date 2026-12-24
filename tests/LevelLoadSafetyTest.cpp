#include "LevelLoader.h"
#include "LevelLoadSafety.h"
#include "SoundEvents.h"
#include <SDL3/SDL.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <new>
#include <string>
#include <vector>
#ifdef LEVEL_LOADER_STANDALONE_TEST
extern "C" void SDLCALL SDL_Log(const char*, ...) {}
#endif

static std::string fixture;
std::string ReadTextFile(const std::string& path) {
    if(path=="oom")throw std::bad_alloc{};
    if(path=="test.bin")return fixture;
    return {};
}
int main() {
    TileMap map;
    LevelMeta meta;
    std::vector<ObjectInstance> objects;
    fixture="DFLVL4 2 2\n2 2 2 28\nOBJ 1\n31 16 16\n";
    assert(loadLevelBNNLVL("test.bin",map,objects,meta));
    assert(lastLevelLoadError()==LevelLoadError::None);
    const auto tiles=map.tileIds;
    const auto oldName=meta.name;
    auto expect=[&](const std::string& data,LevelLoadError error,const std::string& path="test.bin"){
        fixture=data;SoundEvents::take();
        assert(!loadLevelBNNLVL(path,map,objects,meta));
        assert(lastLevelLoadError()==error);
        assert(map.w==2 && map.h==2 && map.tileIds==tiles);
        assert(objects.size()==1 && objects[0].id=="31" && objects[0].x==16);
        assert(meta.name==oldName);
        assert(SoundEvents::take()&(1u<<static_cast<unsigned>(SoundEvents::Event::Error)));
    };
    // Experimental gameplay is a level property, not a global/player A/B flag.
    assert(!LevelAllowsInDevelopmentFeatures(meta));
    assert(std::string(LevelRequiredGameVersion(meta)).empty());
    const auto normal = SerializeLevelBNNLVL(map, objects, meta);
    assert(normal.find("DFLVL4 ") != std::string::npos);
    assert(normal.find("required_game_version") == std::string::npos);
    LevelMeta experimental = meta;
    experimental.useInDevelopmentFeatures = true;
    const auto optedIn = SerializeLevelBNNLVL(map, objects, experimental);
    assert(optedIn.find("DFLVL5 ") != std::string::npos);
    assert(optedIn.find("use_in_development_features=1 required_game_version=3.1.0") != std::string::npos);
    fixture = optedIn;
    assert(loadLevelBNNLVL("test.bin", map, objects, meta));
    assert(meta.formatVersion == 5 && LevelAllowsInDevelopmentFeatures(meta));
    assert(std::string(LevelRequiredGameVersion(meta)) == "3.1.0");
    assert(map.tileIds == tiles && objects.size() == 1);
    assert(SerializeLevelBNNLVL(map, objects, meta) == optedIn);
    meta.useInDevelopmentFeatures = false;
    assert(SerializeLevelBNNLVL(map, objects, meta) == normal);
    fixture = normal;
    assert(loadLevelBNNLVL("test.bin", map, objects, meta));
    assert(meta.formatVersion == 4 && !LevelAllowsInDevelopmentFeatures(meta));
    // Mismatched flags, format markers, versions, and duplicate fields fail
    // transactionally, before allocating the grid.
    expect("DFLVL5 2 2\n2 2 2 28\nOBJ 0\n", LevelLoadError::InvalidFormat);
    expect("META use_in_development_features=1 ENDMETA\nDFLVL5 1 1\n2\n", LevelLoadError::InvalidFormat);
    expect("META required_game_version=3.1.0 ENDMETA\nDFLVL5 1 1\n2\n", LevelLoadError::InvalidFormat);
    expect("META use_in_development_features=1 required_game_version=3.1.0 ENDMETA\nDFLVL4 1 1\n2\n", LevelLoadError::InvalidFormat);
    expect("META use_in_development_features=0 required_game_version=3.1.0 ENDMETA\nDFLVL5 1 1\n2\n", LevelLoadError::InvalidFormat);
    expect("META use_in_development_features=1 use_in_development_features=1 required_game_version=3.1.0 ENDMETA\nDFLVL5 1 1\n2\n", LevelLoadError::InvalidFormat);
    expect("META use_in_development_features=1 required_game_version=3.2.0 ENDMETA\nDFLVL5 1 1\n2\n", LevelLoadError::UnsupportedVersion);
    expect("DFLVL6 2 2\n", LevelLoadError::UnsupportedVersion);
    expect("META use_in_development_features=1 required_game_version=3.1.0 ENDMETA\nDFLVL5 4097 1\n", LevelLoadError::MemoryError);
    assert(!LevelAllowsInDevelopmentFeatures(meta));
    expect("DFLVL4 4096 4096\n",LevelLoadError::MemoryError);
    expect("DFLVL4 4097 1\n",LevelLoadError::MemoryError);
    expect("DFLVL4 1 1\n2\nOBJ 200001\n",LevelLoadError::MemoryError);
    expect("DFLVL4 1 1\n2\nOBJ 1\n31 1e20 16\n",LevelLoadError::MemoryError);
    expect("DFLVL4 1 1\n2\nOBJ 1\n31 16 16\nOBJLAYER1 1\n1 0\n",LevelLoadError::MemoryError);
    expect("1 1 1 1 2z",LevelLoadError::MemoryError);
    expect("DFLVL4 2 2\n2\n",LevelLoadError::InvalidFormat);
    expect("{broken",LevelLoadError::InvalidFormat);
    expect("",LevelLoadError::ReadFailed);
    expect("",LevelLoadError::MemoryError,"oom");
    expect(std::string(LevelLoadSafety::maxSourceBytes+1,'x'),LevelLoadError::MemoryError);
    expect(std::string(40,'[')+std::string(40,']'),LevelLoadError::MemoryError);
    // Recovery: a valid level can still be loaded after all failure types.
    fixture="DFLVL4 1 1\n2\nOBJ 0\n";
    assert(loadLevelBNNLVL("test.bin",map,objects,meta));
    assert(lastLevelLoadError()==LevelLoadError::None && map.w==1 && objects.empty());
}
