#pragma once
#include "IosBackgroundAudio.h"
#include "AudioQuality.h"
#include "GraphicsPolicy.h"
#include "FpsCounterPolicy.h"

#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <set>
#include <vector>

struct SlimMenuSession;
namespace NativeMods { class Loader; }
struct GameProgression;
class Achievements;
class ModalBackdrop;
namespace CharacterCreator { struct Appearance; }

enum class FrontendAction {
    StartGame,
    Quit
};

struct FrontendMenuContext {
    std::shared_ptr<SlimMenuSession> menuSession;
    GameProgression* progression = nullptr;
    const Achievements* achievements = nullptr;
    const std::set<std::string>* campaignCoinCatalog = nullptr;
    CharacterCreator::Appearance* characterAppearance = nullptr;
    NativeMods::Loader* mods = nullptr;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* gameTarget = nullptr;
    SDL_Texture** gameTargetRef = nullptr;
    // Borrowed clean, already-blurred gameplay frame for pause settings.
    ModalBackdrop* pausedGameplayBackdrop = nullptr;
    int baseScreenW = 0;
    int baseScreenH = 0;
    std::string buildUuid;
    std::string buildTimestamp;
    std::string buildTimezone;
    std::string versionString;
    std::string versionIdString;
    std::string updateManifestUrl;

    bool* running = nullptr;
    bool* fullscreen = nullptr;
    bool* vsyncEnabled = nullptr;
    int* gameplayFpsCap = nullptr;
    int* renderFpsCap = nullptr;
    bool* clampCamX = nullptr;
    bool* defaultShowFpsCounter = nullptr;
    FpsCounter::Mode* fpsCounterMode = nullptr;
    bool* defaultShowDetailedDebugger = nullptr;
    bool* defaultShowHitboxes = nullptr;
    bool* defaultShowPlayerHitbox = nullptr;
    bool* defaultShowDebugView = nullptr;
    bool* defaultHideUnknownObjectTypes = nullptr;
    bool* powerManagementEnabled = nullptr;
    bool* lowPowerModeEnabled = nullptr;
    bool* showExperimentalFeatures = nullptr;
    bool* levelSelectEnabled = nullptr;
    bool* menuMusicEnabled = nullptr;
    bool* muteAllAudio = nullptr;
    bool* nativeTextResolutionEnabled = nullptr;
    bool* waterEffectsEnabled = nullptr;
    bool* androidPauseButtonEnabled = nullptr;
    bool* fixJumpCancellation = nullptr;
    GraphicsPolicy::State* graphics = nullptr;
    SDL_Scancode* keyMoveLeft = nullptr;
    SDL_Scancode* keyMoveRight = nullptr;
    SDL_Scancode* keyMoveDown = nullptr;
    SDL_Scancode* keyJump = nullptr;
    SDL_Scancode* keyPause = nullptr;
    int* musicVolume = nullptr;
    int* sfxVolume = nullptr;
    IosBackgroundAudio::Mode* iosBackgroundAudio = nullptr;
    const AudioQuality::Settings* audioQuality = nullptr;
    std::function<std::string(AudioQuality::Settings)> applyAudioQuality;
    int* uiScalePercent = nullptr;
    int* uiEdgePadding = nullptr;
    int* uiMenuPadding = nullptr;
    int* levelListPageSize = nullptr;
    std::string* levelServerUrl = nullptr;
    std::string* levelServerAuthToken = nullptr;
    std::string* levelServerAccountUsername = nullptr;
    std::string* accountManagerUrl = nullptr;
    int* activeSaveSlotIndex = nullptr;
    bool* extraSettings = nullptr; // flattened [5 categories * 11 options]
    int extraSettingsCount = 0;
    std::string* selectedLevelPath = nullptr;
    std::string* selectedLevelName = nullptr;
    bool* debuggerAttached = nullptr;

    std::function<void()> applyAudioVolumes;
    std::function<void()> applyMenuMusicToggle;
    std::function<void()> updateDynamicResolution;
    std::function<void()> saveClientSettings;
    bool* showWelcome3 = nullptr;
    std::function<void()> dismissWelcome3;
    std::function<void()> restartGame;
    std::string localBackupPath;
    std::function<std::string(bool, const std::string&)> localBackup;
    bool* gameLogEnabled = nullptr;
    bool* saveLogcatToFile = nullptr;
    std::function<void()> applyLoggingSettings;
    std::function<std::vector<std::string>()> getLogLines;
    std::function<std::string()> getLogPath, getLogcatStatus;
    std::function<void(int, int)> drawNotifications;
    std::function<std::string()> getUpdateChannel;
    std::function<bool(const std::string&)> selectUpdateChannel;
    std::function<bool()> launchUpdater;
    std::function<std::string()> getUpdaterStatusText;
    std::function<std::string()> getUpdaterStatusDetail;
    std::function<std::string()> getUpdaterLatestVersionText;
    std::function<std::string()> getUpdaterNotesText;
    std::function<float()> getUpdaterProgress01;
    std::function<void()> pollUpdaterAutoRelaunch;
};

FrontendAction runFrontendMenu(FrontendMenuContext& ctx, bool settingsOnly = false, bool welcomeOnly = false);

