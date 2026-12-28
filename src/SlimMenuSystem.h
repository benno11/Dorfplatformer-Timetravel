#pragma once
#include "IosBackgroundAudio.h"
#include "AudioQuality.h"
#include "GraphicsPolicy.h"
#include "FpsCounterPolicy.h"

#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>

struct Frame;
struct SlimMenuSession;
namespace NativeMods { class Loader; }
struct GameProgression;
class Achievements;
class ModalBackdrop;
namespace CharacterCreator { struct Appearance; }

std::shared_ptr<SlimMenuSession> CreateSlimMenuSession();
std::string PendingSlimMenu(const std::shared_ptr<SlimMenuSession>& session);

struct SlimMenuContext {
    std::shared_ptr<SlimMenuSession> session;
    GameProgression* progression = nullptr;
    const Achievements* achievements = nullptr;
    const std::set<std::string>* campaignCoinCatalog = nullptr;
    CharacterCreator::Appearance* characterAppearance = nullptr;
    NativeMods::Loader* mods = nullptr;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* gameTarget = nullptr;
    // Exactly one origin: the title's parallax scene, or the pre-pause gameplay blur.
    std::function<void()> renderTitleBackground;
    ModalBackdrop* pausedGameplayBackdrop = nullptr;
    // Named, preloaded render-only menus. Providers paint into the currently
    // selected target at unit scale; they must never poll or dispatch input,
    // start a menu loop, present, or queue native-window text.
    std::unordered_map<std::string,std::function<void(SDL_Texture*)>> backgroundMenus;
    // Optional assets borrowed from the frontend for this menu session.
    SDL_Texture* menuTexture = nullptr;
    const std::unordered_map<std::string, Frame>* menuFrames = nullptr;
    int baseScreenW = 0;
    int baseScreenH = 0;
    std::string buildUuid;
    std::string buildTimestamp;
    std::string buildTimezone;
    std::string versionString;
    std::string versionIdString;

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
    bool* menuMusicEnabled = nullptr;
    bool* muteAllAudio = nullptr;
    bool* levelSelectEnabled = nullptr;
    bool* nativeTextResolutionEnabled = nullptr;
    bool* waterEffectsEnabled = nullptr;
    bool* androidPauseButtonEnabled = nullptr;
    bool* fixJumpCancellation = nullptr;
    GraphicsPolicy::State* graphics = nullptr;
    int* musicVolume = nullptr;
    int* sfxVolume = nullptr;
    IosBackgroundAudio::Mode* iosBackgroundAudio = nullptr;
    const AudioQuality::Settings* audioQuality = nullptr;
    std::function<std::string(AudioQuality::Settings)> applyAudioQuality;
    int* uiScalePercent = nullptr;
    int* uiEdgePadding = nullptr;
    int* uiMenuPadding = nullptr;
    int* levelListPageSize = nullptr;
    int* activeSaveSlotIndex = nullptr;
    bool* extraSettings = nullptr;
    int extraSettingsCount = 0;
    SDL_Scancode* keyMoveLeft = nullptr;
    SDL_Scancode* keyMoveRight = nullptr;
    SDL_Scancode* keyMoveDown = nullptr;
    SDL_Scancode* keyJump = nullptr;
    SDL_Scancode* keyPause = nullptr;
    // Worker snapshots retain their captured server even if the UI switches servers.
    bool capturedServer = false;
    std::string* levelServerUrl = nullptr;
    std::string* accountManagerUrl = nullptr;
    std::string* levelServerAuthToken = nullptr;
    std::string* levelServerAccountUsername = nullptr;
    std::string* selectedLevelPath = nullptr;
    std::string* selectedLevelName = nullptr;
    bool* debuggerAttached = nullptr;

    std::function<void()> applyAudioVolumes;
    std::function<void()> applyMenuMusicToggle;
    std::function<bool(bool)> applyFullscreen;
    std::function<void()> applyRenderVsync;
    std::function<void()> updateDynamicResolution;
    std::function<void()> saveClientSettings;
    std::function<void()> restartGame;
    std::string localBackupPath;
    std::function<std::string(bool, const std::string&)> localBackup;
    bool* gameLogEnabled = nullptr;
    bool* saveLogcatToFile = nullptr;
    std::function<void()> applyLoggingSettings;
    std::function<std::vector<std::string>()> getLogLines;
    std::function<std::string()> getLogPath, getLogcatStatus;
    std::function<void(int, int)> drawNotifications;
    std::function<bool(const std::string&, const std::string&, std::string&)> signIn;
    std::function<std::string()> getUpdaterStatusText;
    std::function<std::string()> getUpdateChannel;
    std::function<bool(const std::string&)> selectUpdateChannel;
    std::function<bool()> launchUpdater;
    std::function<std::string()> getUpdaterStatusDetail;
    std::function<std::string()> getUpdaterLatestVersionText;
    std::function<std::string()> getUpdaterNotesText;
    std::function<float()> getUpdaterProgress01;
    std::function<void()> pollUpdaterAutoRelaunch;
};

enum class SlimMenuExit {
    Continue,
    Back,
    Exit, // Unwind nested popups to the title/pause screen, not just one menu.
    StartGame,
    Quit
};

SlimMenuExit RunSlimMenu(SlimMenuContext& ctx, const std::string& menuName);
