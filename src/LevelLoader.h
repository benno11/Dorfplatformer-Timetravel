#pragma once
#include <string>
#include <vector>
#include <optional>
#include "TileMap.h"

struct ObjectInstance {
    std::string id;
    float x=0,y=0;
    // Present only for versioned parameter objects; old clients retain the ID/position.
    std::optional<int> parameterValue;
    int layer = 0; // Object layers 0-9, drawn from back to front.
};

struct LevelMeta {
    int formatVersion = 0;
    bool legacyEncoding = false;
    std::string name;
    int levelId = 0;
    int themeOverride = 0;
    bool wrapX = false;
    bool wrapY = false;
    int world = 0; // Zero preserves the legacy/path-derived setting.
    int area = 0;
    int time = 0;
    bool bouncyTile12 = false;
    std::vector<int> entitySpawnPos;
    std::vector<int> entitySpawnType;
};

enum class LevelLoadError { None, ReadFailed, InvalidFormat, MemoryError, InternalError };
// Diagnostics belong to the calling thread, so background preview loads
// cannot overwrite a gameplay failure. Messages use static storage.
LevelLoadError lastLevelLoadError() noexcept;
const char* levelLoadErrorMessage(LevelLoadError error) noexcept;
void reportLevelLoadFailure(LevelLoadError error) noexcept;
bool loadLevelBNNLVL(const std::string& path, TileMap& map, std::vector<ObjectInstance>& objects, LevelMeta& meta);
std::string SerializeLevelMetaHeader(const LevelMeta& meta);

std::string SerializeLevelObjects(const std::vector<ObjectInstance>& objects);

inline constexpr int kCurrentLevelFormatVersion = 4;
bool LevelNeedsUpgrade(const LevelMeta& meta);
std::string SerializeLevelBNNLVL(const TileMap& map, const std::vector<ObjectInstance>& objects, const LevelMeta& meta);
