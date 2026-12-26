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
    bool useInDevelopmentFeatures = false; // Per-level opt-in, never a player A/B assignment.
};

enum class LevelLoadError { None, ReadFailed, InvalidFormat, MemoryError, InternalError, UnsupportedVersion };
// Diagnostics belong to the calling thread, so background preview loads
// cannot overwrite a gameplay failure. Messages use static storage.
LevelLoadError lastLevelLoadError() noexcept;
const char* levelLoadErrorMessage(LevelLoadError error) noexcept;
void reportLevelLoadFailure(LevelLoadError error) noexcept;
bool loadLevelBNNLVL(const std::string& path, TileMap& map, std::vector<ObjectInstance>& objects, LevelMeta& meta);
std::string SerializeLevelMetaHeader(const LevelMeta& meta);

std::string SerializeLevelObjects(const std::vector<ObjectInstance>& objects);

// Ordinary levels retain the stable file format. Experimental levels opt into a
// deliberately incompatible format so older games cannot silently play them.
inline constexpr int kCurrentLevelFormatVersion = 4;
inline constexpr int kInDevelopmentLevelFormatVersion = 5;
inline constexpr char kInDevelopmentGameVersion[] = "3.1.0";
inline bool LevelAllowsInDevelopmentFeatures(const LevelMeta& meta) noexcept {
    return meta.useInDevelopmentFeatures;
}
inline int LevelFormatForMeta(const LevelMeta& meta) noexcept {
    return LevelAllowsInDevelopmentFeatures(meta) ? kInDevelopmentLevelFormatVersion : kCurrentLevelFormatVersion;
}
inline const char* LevelRequiredGameVersion(const LevelMeta& meta) noexcept {
    return LevelAllowsInDevelopmentFeatures(meta) ? kInDevelopmentGameVersion : "";
}
bool LevelNeedsUpgrade(const LevelMeta& meta);
std::string SerializeLevelBNNLVL(const TileMap& map, const std::vector<ObjectInstance>& objects, const LevelMeta& meta);
