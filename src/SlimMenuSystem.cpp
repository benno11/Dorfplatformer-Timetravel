#include "FrameRateCaps.h"
#include "LevelListPagination.h"
#include "LevelCatalogIndex.h"
#include "QuickLaunch.h"
#include "SlimMenuBackground.h"
#include "SliderTexture.h"
#include "Platform.h"
#include "AndroidRetirement.h"
#include "IosAppSleep.h"
#include "EditionPolicy.h"
#include "NativeMods.h"
#include "Achievements.h"
#include "BuildInfo.h"
#include "ExperimentPolicy.h"
#include "FeatureExperiments.h"
#include "UnifiedMenuStyle.h"
#include "SlimButtonSurface.h"
#include "SandboxVersion.h"
#include "SlimMenuSystem.h"
#include "SlimMenuLayout.h"
#include "MenuFocus.h"
#include "SavedLevels.h"
#include "LevelLoader.h"
#include "ModalBackdrop.h"
#include "SlimFpsCounter.h"
#include "MenuScriptTemplate.h"
#include "MenuImage.h"
#include "ButtonAnimation.h"
#include "DifficultySelector.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "AssetPath.h"
#include "NetworkTransport.h"
#include "GameSupport.h"
#include "LevelSelect.h"
#include "monocypher.h"
#include "LevelManager.h"
#include "GameProgression.h"
#include "UiScale.h"
#include "UpdaterMenuState.h"
#include "AccountMenuForm.h"
#include "CharacterRenderer.h"
#include "CharacterAttributes.h"
#include "CharacterHairCollision.h"
#include "CharacterHairInteraction.h"
#include "CharacterFile.h"
#include "CharacterSpriteImport.h"

#if defined(DrawGameText)
#undef DrawGameText
#endif

#include "TextRenderer.h"

#if defined(HAVE_CURL) && HAVE_CURL
#include <curl/curl.h>
#endif
#ifdef DrawGameText
#undef DrawGameText
#endif

namespace {

constexpr const char* kSavedGameSelectionToken = "__DF_SAVEGAME_CONTINUE__";
constexpr const char* kSlimMenuUserAgent = PLATFORMER_CLIENT_USER_AGENT;

struct MenuItem {
    using Type = MenuScript::ItemKind;
    Type type = Type::Text;
    std::string label;
    std::string command;
    std::string arg;
    std::string iconPath;
    MenuScript::Image image;
    bool interactive() const { return MenuScript::interactive(type); }
    bool docked = false;
    int footerRow = 0;
    SlimMenuLayout::Align horizontal = SlimMenuLayout::Align::Center;
    SlimMenuLayout::Align vertical = SlimMenuLayout::Align::Center;
    SlimMenuLayout::Align labelHorizontal = SlimMenuLayout::Align::Center;
    SlimMenuLayout::Align labelVertical = SlimMenuLayout::Align::Center;
};

struct SlimMenu {
    std::string name;
    std::string title;
    std::string backgroundMenu;
    std::vector<MenuItem> items;
    int cutTop = 0, cutBottom = 0;
    int dialogWidth = 0, dialogHeight = 0;
    int sheetPercent = 0;
    bool sheetTwoColumns = false, settingsSidebar = false;
    float scale = 1.0f;
    SlimMenuLayout::Align horizontal = SlimMenuLayout::Align::Center;
    SlimMenuLayout::Align vertical = SlimMenuLayout::Align::Center;
};

struct SlimLevelEntry {
    std::string label;
    std::string path;
    int difficulty = 0;
    int downloads = 0;
    int likes = 0;
    int dislikes = 0;
    std::string displayName;
    std::string owner;
};

struct OnlineLevelPage {
    std::vector<SlimLevelEntry> levels;
    int page = 0;
    int pageCount = 1;
    int total = 0;
    bool maintenance = false;
};

// Public, build-compatible metadata only; level contents are still downloaded on demand.
struct OnlineLevelCatalog {
    std::vector<SlimLevelEntry> levels;
    LevelCatalogIndex::Index index;
    bool maintenance = false;
};

// Only the UI thread reads or publishes this immutable snapshot. The worker
// builds its own catalog before handing it over through the future.
struct OnlineCatalogCache {
    std::string server;
    std::shared_ptr<const OnlineLevelCatalog> catalog;
    std::chrono::steady_clock::time_point expires{};
    std::shared_future<std::shared_ptr<const OnlineLevelCatalog>> request;
    std::string pendingServer;
    std::uint64_t revision = 0, requestSerial = 0;
};
OnlineCatalogCache& onlineCatalogCache() {
    static OnlineCatalogCache cache;
    return cache;
}

struct CharacterFileDialog {
    enum class Operation { TextureImport, HairImport, CharacterImport, CharacterExport };
    Operation operation = Operation::TextureImport;
    std::mutex mutex;
    bool ready = false, failed = false;
    std::string path;
    int part = 0;
    CharacterCreator::Appearance exportSnapshot;
};

void SDLCALL characterFileChosen(void* userdata, const char* const* files, int) {
    std::unique_ptr<std::shared_ptr<CharacterFileDialog>> owner(
        static_cast<std::shared_ptr<CharacterFileDialog>*>(userdata));
    const auto request = *owner;
    std::lock_guard<std::mutex> lock(request->mutex);
    request->failed = !files;
    if (files && files[0]) request->path = files[0];
    request->ready = true;
}

struct SlimRuntime {
    AudioQuality::Draft audioQualityDraft;
    bool audioQualityMenuOpen = false;
    std::string audioQualityStatus;
    ModalBackdrop titleBackdrop, dialogBackdrop, difficultyBackdrop, buttonBackdrop;
    SlimMenuBackground::Selection backgroundLayer;
    Uint64 lastTitleBackdropTicks = 0, lastButtonBackdropTicks = 0;
    Uint64 fpsSampleTicks = 0;
    int fpsSampleFrames = 0;
    double menuFps = 0;
    SDL_Rect buttonBackdropPanel{};
    float buttonBackdropScale = 0;
    bool titleBackdropAttempted = false, buttonBackdropAttempted = false;
    bool dialogOpen = false, dialogCaptured = false, hasRenderedMenu = false;
    ButtonAnimations buttonAnimations;
    AccountMenu::Form accountForm;
    SDL_Window* accountInputWindow = nullptr;
    bool accountComposing = false;
    UpdaterMenu::State updater;
    std::string updaterNotice;
    struct PendingGet {
        std::string variable;
        std::future<std::string> response;
    };
    SDL_Texture* menuTexture = nullptr;
    bool ownsMenuTexture = true;
    std::unordered_map<std::string, Frame> menuFrames;
    MenuImage::Cache images;
    std::unordered_map<std::string, SDL_Texture*> modIcons;
    MenuScript::View difficultyMenu;
    std::array<SDL_Texture*, 3> sliderTextures{};
    struct SliderMotion {float value=0; Uint64 ticks=0;};
    std::unordered_map<std::string, SliderMotion> sliderMotion;
    SDL_Texture* difficultyTexture = nullptr;
    Frame difficultyFrame{};
    bool difficultyAssetLoaded = false;
    std::unordered_map<std::string, std::string> scriptSources;
    std::vector<SlimLevelEntry> localLevels, onlineLevels, quickHighlights;
    QuickLaunch::Rotation quickRotation;
    std::string sheetOwner;
    Uint64 sheetOpenedAt=0,sheetClosingAt=0;
    bool localLevelsLoaded = false, onlineLevelsLoaded = false;
    std::shared_future<std::shared_ptr<const OnlineLevelCatalog>> onlineLevelsRequest;
    std::uint64_t pendingCatalogRevision = 0, pendingCatalogSerial = 0;
    std::shared_ptr<const OnlineLevelCatalog> onlineCatalog;
    std::string onlineLevelsKey, pendingOnlineLevelsKey;
    std::string indexedQuery, indexedAuthor, indexedFilter;
    std::vector<std::size_t> onlineMatches;
    bool onlineMatchesValid = false;
    int onlinePageCount = 1, onlineTotal = 0;
    std::future<bool> accountRoleRequest;
    std::string accountRoleKey, pendingAccountRoleKey;
    MenuScript::Tables menuRows;
    std::unordered_map<std::string, std::string> vars;
    std::string waitingBind;
    std::vector<PendingGet> pendingGets;
    SlimMenuLayout::ScrollPositions scrollY{};
    bool difficultyPopupOpen = false, difficultySaving = false;
    SlimLevelEntry difficultyLevel;
    int difficultyChoice = 0, difficultyFocus = 0;
    std::string difficultyStatus;
    CharacterCreator::PartPhysics characterParts;
    CharacterCreator::HairMouseInteraction hairMouse;
    Uint64 characterPreviewTicks = 0;
    std::shared_ptr<CharacterFileDialog> characterFileDialog;
    std::vector<CharacterCreator::Appearance> importedCharacters;

    SlimRuntime() = default;
    SlimRuntime(const SlimRuntime&) = delete;
    SlimRuntime& operator=(const SlimRuntime&) = delete;
    ~SlimRuntime() {
        if (accountInputWindow) SDL_StopTextInput(accountInputWindow);
        if (menuTexture && ownsMenuTexture) SDL_DestroyTexture(menuTexture);
        if (difficultyTexture) SDL_DestroyTexture(difficultyTexture);
        for (auto* texture : sliderTextures) if (texture) SDL_DestroyTexture(texture);
        for (const auto& icon : modIcons) if (icon.second) SDL_DestroyTexture(icon.second);
    }
};



bool menuNetworkBusy(const SlimRuntime& runtime) {
    if (runtime.difficultySaving) return true;
    auto pending = [](const auto& request) {
        return request.valid() && request.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready;
    };
    if (pending(runtime.accountRoleRequest)) return true;
    return std::any_of(runtime.pendingGets.begin(), runtime.pendingGets.end(),
        [&](const SlimRuntime::PendingGet& request) { return pending(request.response); });
}

using ParsedLine = MenuScript::Line;


std::string trim(const std::string& in) {
    std::size_t first = 0;
    while (first < in.size() && std::isspace(static_cast<unsigned char>(in[first]))) ++first;
    std::size_t last = in.size();
    while (last > first && std::isspace(static_cast<unsigned char>(in[last - 1]))) --last;
    return in.substr(first, last - first);
}

std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    std::size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

std::string toLowerAscii(std::string text) {
    for (char& ch : text) ch = (char)std::tolower(static_cast<unsigned char>(ch));
    return text;
}

std::string normalizeVarName(std::string name) {
    name = trim(name);
    if (name.size() >= 3 && name[0] == '$' && name[1] == '{' && name.back() == '}') {
        name = name.substr(2, name.size() - 3);
    }
    return name;
}

constexpr int kSaveSlotCount = 3;

int parseSaveSlotArg(const std::string& arg) {
    return std::clamp(std::atoi(arg.c_str()) - 1, 0, kSaveSlotCount - 1);
}

std::filesystem::path saveSlotPath(int slotIndex) {
    return GameSaveSlotPath(slotIndex);
}

bool saveSlotExists(int slotIndex) {
    std::error_code ec;
    return std::filesystem::exists(saveSlotPath(slotIndex), ec);
}

std::string saveSlotStatus(int slotIndex, const SlimMenuContext& ctx) {
    const int slot = std::clamp(slotIndex, 0, kSaveSlotCount - 1);
    if (ctx.activeSaveSlotIndex && *ctx.activeSaveSlotIndex == slot) return "ACTIVE";
    return saveSlotExists(slot) ? "READY" : "EMPTY";
}

bool* boolSettingPtr(const std::string& var, SlimMenuContext& ctx) {
    if (var == "game_log_enabled") return ctx.gameLogEnabled;
    if (var == "save_logcat_to_file") return ctx.saveLogcatToFile;
    if (var == "fullscreen") return ctx.fullscreen;
    if (var == "vsync_enabled") return ctx.vsyncEnabled;
    if (var == "camera_clamp_x") return ctx.clampCamX;
    if (var == "show_fps_counter") return ctx.defaultShowFpsCounter;
    if (var == "show_detailed_debugger") return ctx.defaultShowDetailedDebugger;
    if (var == "show_hitboxes") return ctx.defaultShowHitboxes;
    if (var == "show_player_hitbox") return ctx.defaultShowPlayerHitbox;
    if (var == "show_debug_view") return ctx.defaultShowDebugView;
    if (var == "hide_unknown_object_types") return ctx.defaultHideUnknownObjectTypes;
    if (var == "power_management_enabled") return ctx.powerManagementEnabled;
    if (var == "low_power_mode_enabled") return ctx.lowPowerModeEnabled;
    if (var == "show_experimental_features") return ExperimentPolicy::versionAllows(PLATFORMER_CLIENT_VERSION) ? ctx.showExperimentalFeatures : nullptr;
    if (var == "menu_music_enabled") return ctx.menuMusicEnabled;
    if (var == "mute_all_audio") return ctx.muteAllAudio;
    if (var == "level_select_enabled") return ctx.levelSelectEnabled;
    if (var == "native_text_resolution_enabled") return ctx.nativeTextResolutionEnabled;
    if (var == "water_effects_enabled") return ctx.waterEffectsEnabled;
    if (var == "simplified_graphics") return &GraphicsEffects::simplified;
    if (var == "fix_jump_cancellation") return ctx.fixJumpCancellation;
#if defined(__ANDROID__)
    if (var == "android_pause_button_enabled") return ctx.androidPauseButtonEnabled;
#endif
    if (var == "send_anonymous_metrics" && ctx.extraSettings && ctx.extraSettingsCount > 44) return &ctx.extraSettings[44];
    return nullptr;
}

SDL_Scancode* keyBindingPtr(const std::string& var, SlimMenuContext& ctx) {
    if (var == "move_left") return ctx.keyMoveLeft;
    if (var == "move_right") return ctx.keyMoveRight;
    if (var == "slide" || var == "move_down") return ctx.keyMoveDown;
    if (var == "jump") return ctx.keyJump;
    if (var == "pause") return ctx.keyPause;
    return nullptr;
}

std::string keyBindingValue(const std::string& name, const SlimMenuContext& ctx) {
    SlimMenuContext mutableCtx = ctx;
    SDL_Scancode* value = keyBindingPtr(name, mutableCtx);
    if (!value) return {};
    const char* keyName = SDL_GetScancodeName(*value);
    return (keyName && *keyName) ? std::string(keyName) : std::string("Unbound");
}

std::string boolSettingValue(const std::string& name, const SlimMenuContext& ctx) {
    if(name=="controllers_enabled")return InputSystem::enabled()?"ON":"OFF";
    SlimMenuContext mutableCtx = ctx;
    bool* value = boolSettingPtr(name, mutableCtx);
    if (!value) return {};
    return *value ? "ON" : "OFF";
}

std::string fallbackText(const std::string& value, const std::string& fallback = "") {
    return value.empty() ? fallback : value;
}

std::string aboutVarValue(const std::string& var, const SlimMenuContext& ctx) {
    if (var == "about_sandbox_version") return GameSandbox::version;
    if (var == "about_game_name") return Edition::name;
    if (var == "about_version") return fallbackText(ctx.versionString, "dev");
    if (var == "about_version_id") return fallbackText(ctx.versionIdString, "dev");
    if (var == "about_build_uuid") return fallbackText(ctx.buildUuid);
    if (var == "about_build_time") return fallbackText(ctx.buildTimestamp);
    if (var == "about_build_timezone") return fallbackText(ctx.buildTimezone);
    if (var == "about_base_size") return std::to_string(ctx.baseScreenW) + "x" + std::to_string(ctx.baseScreenH);
    if (var == "about_window_size") {
        int winW = 0;
        int winH = 0;
        getWindowSizeInPixelsCompat(ctx.win, winW, winH);
        return std::to_string(winW) + "x" + std::to_string(winH);
    }
    if (var == "about_sdl_version") {
        const int sdlVer = SDL_GetVersion();
        return std::to_string(SDL_VERSIONNUM_MAJOR(sdlVer)) + "." +
               std::to_string(SDL_VERSIONNUM_MINOR(sdlVer)) + "." +
               std::to_string(SDL_VERSIONNUM_MICRO(sdlVer));
    }
    if (var == "about_sdl_revision") return fallbackText(SDL_GetRevision() ? SDL_GetRevision() : "");
    if (var == "about_platform") return fallbackText(SDL_GetPlatform() ? SDL_GetPlatform() : "");
    if (var == "about_renderer") return fallbackText(SDL_GetRendererName(ctx.ren) ? SDL_GetRendererName(ctx.ren) : "");
    if (var == "about_video_driver") return fallbackText(SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "");
    if (var == "about_audio_driver") return fallbackText(SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "");
    if (var == "about_cpu_cores") return std::to_string(SDL_GetNumLogicalCPUCores());
    if (var == "about_cpu_cache") return std::to_string(SDL_GetCPUCacheLineSize()) + " bytes";
    if (var == "about_cpu_simd") {
        std::string features;
        const auto append=[&](bool available,const char* name){if(available){if(!features.empty())features+=" ";features+=name;}};
        append(SDL_HasSSE2(),"SSE2");append(SDL_HasSSE41(),"SSE4.1");append(SDL_HasAVX(),"AVX");
        append(SDL_HasAVX2(),"AVX2");append(SDL_HasNEON(),"NEON");
        return features.empty()?"Not reported":features;
    }
    if(var=="about_gpu_selection")return ctx.graphics?ctx.graphics->status():"Unavailable";
    if(var=="about_gamepads")return std::to_string(InputSystem::connectedNow());
    if (var == "about_system_ram") return std::to_string(SDL_GetSystemRAM()) + " MiB";
    if (var == "about_ui_scale" && ctx.uiScalePercent) return std::to_string(UiScale::effectivePercent(*ctx.uiScalePercent)) + "%";
    if (var == "about_ui_menu_padding" && ctx.uiMenuPadding) return std::to_string(*ctx.uiMenuPadding) + " PX";
    if (var == "about_ui_edge_padding" && ctx.uiEdgePadding) return std::to_string(*ctx.uiEdgePadding) + " PX";
    if (var == "about_updater_status") return ctx.getUpdaterStatusText ? ctx.getUpdaterStatusText() : "not configured";
    return {};
}

bool localServerEnabled(const SlimMenuContext& ctx) {
    return !ctx.capturedServer && GetLocalServerPreferences().enabled;
}
std::string selectedServer(const SlimMenuContext& ctx) {
    if(!ctx.capturedServer) {
        const auto prefs=GetLocalServerPreferences();
        if(prefs.enabled) return prefs.activeUrl();
    }
    return ctx.levelServerUrl?*ctx.levelServerUrl:std::string{};
}
std::string selectedToken(const SlimMenuContext& ctx) {
    return !localServerEnabled(ctx) && ctx.levelServerAuthToken?*ctx.levelServerAuthToken:std::string{};
}
std::string contextVarValue(const std::string& name, const SlimRuntime& runtime, const SlimMenuContext& ctx) {
    if (name == "clipboard_status") {
        const auto found = runtime.vars.find(name);
        return found == runtime.vars.end() ? "Select an information button to copy its value." : found->second;
    }
    if(name=="local_server_enabled") return localServerEnabled(ctx)?"true":"false";
    if(name=="level_server_mode") {
        const auto prefs=GetLocalServerPreferences();
        return prefs.enabled?(prefs.integrated?"Integrated":"LAN guest"):"Public";
    }
    if(name=="integrated_server_enabled") {
        const auto prefs=GetLocalServerPreferences();
        return prefs.enabled&&prefs.integrated?"true":"false";
    }
    if(name=="integrated_lan_enabled") return !GetLocalServerPreferences().lanUrl.empty()?"true":"false";
    if(name=="integrated_server_status") return IntegratedLevelServerStatus();
    if(name=="local_server_address") return GetLocalServerPreferences().url;
    if (name == "account_email") return runtime.accountForm.display(AccountMenu::Field::Email);
    if (name == "account_password") return runtime.accountForm.display(AccountMenu::Field::Password);
    if (name == "account_signed_out" || name == "account_signed_in" || name == "account_needs_repair") {
        if(localServerEnabled(ctx)) return "false";
        const bool user = ctx.levelServerAccountUsername && !ctx.levelServerAccountUsername->empty();
        const bool token = ctx.levelServerAuthToken && !ctx.levelServerAuthToken->empty();
        const bool value = name == "account_signed_in" ? user && token :
            (name == "account_signed_out" ? !(user && token) : user && !token);
        return value ? "true" : "false";
    }
    const std::string var = normalizeVarName(name);
    if(var=="controllers_enabled")return InputSystem::enabled()?"ON":"OFF";
    if(var.rfind("controller_",0)==0) {
        const auto& d=InputSystem::diagnostics();
        if(var=="controller_scan")return d.scan;
        if(var=="controller_detected")return std::to_string(d.detected);
        if(var=="controller_mapped")return std::to_string(d.mapped);
        if(var=="controller_active")return d.active;
        if(var=="controller_selected")return d.selection;
        if(var=="controller_status")return d.status;
        if(var=="controller_guid")return d.guid;
        if(var=="controller_device_toggle")return !d.gamepad?"Unavailable":d.deviceEnabled?"ON":"OFF";
        if(var=="controller_sticks")return d.sticks;
        if(var=="controller_triggers")return d.triggers;
        if(var=="controller_face")return d.face;
        if(var=="controller_dpad")return d.dpad;
        if(var=="controller_other")return d.other;
        if(var=="controller_raw_axes")return d.rawAxes;
        if(var=="controller_raw_buttons")return d.rawButtons;
        if(var=="controller_raw_hats")return d.rawHats;
    }
    if (var == "lite_edition") return Edition::lite?"true":"false";
    if (var == "experiments_allowed") return !Edition::lite && ExperimentPolicy::versionAllows(PLATFORMER_CLIENT_VERSION) ? "true" : "false";
    if (var == "ui_scale_enabled") return UiScale::kUserScalingEnabled ? "true" : "false";
    if (var == "graphics_picker_available") return ctx.graphics && ctx.graphics->pickerAvailable() ? "true" : "false";
    if (var == "graphics_apply_pending") return ctx.graphics && ctx.graphics->canApply() ? "true" : "false";
    if (var == "graphics_status") return ctx.graphics ? ctx.graphics->status() : "Unavailable";
    if (var == "graphics_notice") return ctx.graphics ? ctx.graphics->notice : "";
    if (var == "graphics_selection") return ctx.graphics ? ctx.graphics->choiceLabel() : "Automatic";
    if (var == "show_experimental_features" && !ExperimentPolicy::versionAllows(PLATFORMER_CLIENT_VERSION)) return "OFF";
    if (var == "platform") return PLATFORMER_IOS ? "ios" : toLowerAscii(SDL_GetPlatform() ? SDL_GetPlatform() : "unknown");
    if (var == "fps_counter_mode") return FpsCounter::label(ctx.fpsCounterMode ? *ctx.fpsCounterMode : FpsCounter::defaultMode);
    if (var == "gameplay_fps_cap") return FrameRateCaps::label(ctx.gameplayFpsCap ? *ctx.gameplayFpsCap : 0);
    if (var == "render_fps_cap") return FrameRateCaps::label(ctx.renderFpsCap ? *ctx.renderFpsCap : 60);
    if (var == "android_final_warning") return AndroidRetirement::currentStage()==2?"true":"false";
    if (var == "native_audio_quality") return AudioQuality::nativeOutput ? "true" : "false";
    if (var == "audio_quality_available") return ctx.audioQuality && ctx.applyAudioQuality ? "true" : "false";
    if (var == "audio_quality_status") return runtime.audioQualityStatus;
    if (var == "platform_android") return toLowerAscii(SDL_GetPlatform() ? SDL_GetPlatform() : "unknown")=="android" ? "true":"false";
    if (var == "platform_ios") return PLATFORMER_IOS ? "true" : "false";
    auto it = runtime.vars.find(var);
    if (it != runtime.vars.end()) return it->second;
    if (var == "world_select_unlocked") return ctx.progression && ctx.progression->worldSelectUnlocked ? "true" : "false";
    if (var == "hardmode_unlocked") return ctx.progression && ctx.progression->hardmodeUnlocked ? "true" : "false";
    if (var == "hardmode_complete") return ctx.progression && ctx.progression->hardmodeComplete ? "YES" : "NO";
    if (var == "hardmode_furthest_level") return std::to_string(ctx.progression ? ctx.progression->hardmodeFurthestLevel : 0);
    if (var == "hardmode_save_exists") return HasGameSnapshot(ctx.activeSaveSlotIndex ? *ctx.activeSaveSlotIndex : 0, true) ? "true" : "false";
    if (var == "username" && ctx.levelServerAccountUsername) return localServerEnabled(ctx)?std::string{}:*ctx.levelServerAccountUsername;
    if (var == "api") return selectedServer(ctx);
    if (var == "debugger_attached" && ctx.debuggerAttached) return *ctx.debuggerAttached ? "true" : "false";
    if (var == "account_manager_url" && ctx.accountManagerUrl) return *ctx.accountManagerUrl;
    if (var == "account_status") {
        if(localServerEnabled(ctx)) return "LOCAL GUEST - NO LOGIN REQUIRED";
        const bool hasUser = ctx.levelServerAccountUsername && !ctx.levelServerAccountUsername->empty();
        const bool hasToken = ctx.levelServerAuthToken && !ctx.levelServerAuthToken->empty();
        if (hasUser && hasToken) return "SIGNED IN: " + *ctx.levelServerAccountUsername;
        if (hasUser) return "INVALID LOGIN";
        return "SIGNED OUT";
    }
    const std::string boolValue = boolSettingValue(var, ctx);
    if (!boolValue.empty()) return boolValue;
    const std::string keyValue = keyBindingValue(var, ctx);
    if (!keyValue.empty()) return keyValue;
    if (var == "music_volume" && ctx.musicVolume) return std::to_string(*ctx.musicVolume);
    if (var == "sfx_volume" && ctx.sfxVolume) return std::to_string(*ctx.sfxVolume);
    if (var == "ios_background_audio" && ctx.iosBackgroundAudio)
        return IosBackgroundAudio::label(*ctx.iosBackgroundAudio);
    if (var == "ui_scale_percent" && ctx.uiScalePercent) return std::to_string(UiScale::effectivePercent(*ctx.uiScalePercent));
    if (var == "ui_menu_padding" && ctx.uiMenuPadding) return std::to_string(*ctx.uiMenuPadding);
    if (var == "ui_edge_padding" && ctx.uiEdgePadding) return std::to_string(*ctx.uiEdgePadding);
    if (var == "level_list_page_size") return std::to_string(LevelListPagination::clamp(ctx.levelListPageSize ? *ctx.levelListPageSize : LevelListPagination::kDefault));
    if (var == "active_save_slot" && ctx.activeSaveSlotIndex) return std::to_string(*ctx.activeSaveSlotIndex + 1);
    if (var == "save_slot_1_status") return saveSlotStatus(0, ctx);
    if (var == "save_slot_2_status") return saveSlotStatus(1, ctx);
    if (var == "save_slot_3_status") return saveSlotStatus(2, ctx);
    if (var == "save_slot_1_exists") return saveSlotExists(0) ? "true" : "false";
    if (var == "save_slot_2_exists") return saveSlotExists(1) ? "true" : "false";
    if (var == "save_slot_3_exists") return saveSlotExists(2) ? "true" : "false";
    const std::string aboutValue = aboutVarValue(var, ctx);
    if (!aboutValue.empty()) return aboutValue;
    return {};
}

bool varIsTruthy(const std::string& name, const SlimRuntime& runtime, const SlimMenuContext& ctx) {
    const std::string value = toLowerAscii(trim(contextVarValue(name, runtime, ctx)));
    if (value.empty()) return false;
    if (value == "false" || value == "0" || value == "off" || value == "no" || value == "null") return false;
    return true;
}

std::string expandVars(std::string text, const SlimRuntime& runtime, const SlimMenuContext& ctx) {
    return MenuScript::resolveVariables(text, [&](const std::string& name) {
        const auto value = contextVarValue(name, runtime, ctx);
        const auto lower = toLowerAscii(trim(value));
        return (lower == "unknown" || lower == "null") ? std::string{} : value;
    });
}

std::string menuPath(const std::string& name) {
    if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) return name;
    return "assets/menus/" + name + ".menu";
}

std::string makeApiUrl(const SlimMenuContext& ctx, std::string path);
void prepareMenuData(const std::string& name, SlimRuntime& runtime, const SlimMenuContext& ctx);

bool parseMenuAlignment(std::string value, SlimMenuLayout::Align& out) {
    value = toLowerAscii(value);
    if (value == "left" || value == "top" || value == "start") out = SlimMenuLayout::Align::Start;
    else if (value == "center" || value == "middle") out = SlimMenuLayout::Align::Center;
    else if (value == "right" || value == "bottom" || value == "end") out = SlimMenuLayout::Align::End;
    else return false;
    return true;
}

UpdaterMenu::State readUpdaterState(const SlimMenuContext& ctx) {
    UpdaterMenu::State state;
    if (Edition::lite) {
        state.status = "UNAVAILABLE";
        state.detail = "Install Lite updates using a Lite edition package.";
        return state;
    }
    state.available = (bool)ctx.launchUpdater;
    state.status = ctx.getUpdaterStatusText ? ctx.getUpdaterStatusText() : "";
    if (state.status.empty()) state.status = state.available ? "READY" : "UNAVAILABLE";
    if (ctx.getUpdaterStatusDetail) state.detail = ctx.getUpdaterStatusDetail();
    if (ctx.getUpdaterLatestVersionText) state.latestVersion = ctx.getUpdaterLatestVersionText();
    if (ctx.getUpdaterNotesText) state.notes = ctx.getUpdaterNotesText();
    if (ctx.getUpdaterProgress01) state.percent = UpdaterMenu::progressPercent(ctx.getUpdaterProgress01());
    return state;
}

SlimMenu loadMenu(const std::string& name, SlimRuntime& runtime, const SlimMenuContext& ctx) {
    if (!Edition::menuAllowed(name) || !AndroidRetirement::menuAllowed(name)) return loadMenu("mainsetting", runtime, ctx);
    if (!ExperimentPolicy::menuAllowed(PLATFORMER_CLIENT_VERSION, name)) return loadMenu("settingsextras", runtime, ctx);
    prepareMenuData(name, runtime, ctx);
    SlimMenu menu;
    menu.name = name;
    MenuItem style;
    auto source = runtime.scriptSources.find(name);
    if (source == runtime.scriptSources.end()) {
        source = runtime.scriptSources.emplace(name, ReadTextFile(menuPath(name.rfind("achievement:", 0) == 0 ? "achievementrequirements" : name))).first;
    }
    const std::string& text = source->second;
    auto lines = MenuScript::parse(text);
    try {
        lines = MenuScript::include(lines,[&](const std::string& fragment){
            if(fragment=="settingssidebar")menu.settingsSidebar=true;
            auto cached=runtime.scriptSources.find(fragment);
            if(cached==runtime.scriptSources.end())cached=runtime.scriptSources.emplace(fragment,ReadTextFile(menuPath(fragment))).first;
            return cached->second;
        });
        lines = MenuScript::expand(lines, runtime.menuRows,
            [&](const std::string& key) { return varIsTruthy(key, runtime, ctx); });
    } catch (const std::exception& error) {
        SDL_Log("MenuScript %s: %s", name.c_str(), error.what());
        return menu;
    }
    for (std::size_t i = 0; i < lines.size();) {
        const ParsedLine& lineInfo = lines[i];
        const std::vector<std::string>& parts = lineInfo.parts;
        const std::string& op = parts[0];
        if (op == "title" && parts.size() >= 2) {
            menu.title = expandVars(parts[1], runtime, ctx);
            ++i;
        } else if(op=="background_menu" && parts.size()>=2) {
            menu.backgroundMenu=parts[1];
            ++i;
        } else if(op=="sheet" && parts.size()>=2) {
            menu.sheetPercent=std::clamp(std::atoi(parts[1].c_str()),50,95);
            menu.sheetTwoColumns=varIsTruthy("quick_two_columns",runtime,ctx);
            ++i;
        } else if (op == "dialog" && parts.size() >= 3) {
            menu.dialogWidth=std::max(1,std::atoi(parts[1].c_str()));
            menu.dialogHeight=std::max(1,std::atoi(parts[2].c_str()));
            ++i;
        } else if (op == "image") {
            auto image=MenuScript::parseImage(parts);
            if(image.valid()) {
                MenuItem item=style;
                item.type=MenuItem::Type::Image;
                item.image=std::move(image);
                menu.items.push_back(std::move(item));
            } else SDL_Log("SLIM MENU: invalid image at %s:%d",menuPath(name).c_str(),lineInfo.lineNo);
            ++i;
        } else if (op == "text" && parts.size() >= 2) {
            MenuItem item = style;
            item.type = MenuItem::Type::Text;
            item.label = parts[1];
            if (parts.size() >= 3) item.command = parts[2];
            if (item.command == "wrap") {
                const auto wrapLayout=SlimMenuLayout::build(ctx.baseScreenW,ctx.baseScreenH,
                    menu.scale*UiScale::multiplier(ctx.uiScalePercent?*ctx.uiScalePercent:100),menu.horizontal,menu.vertical,{},
                    menu.cutTop,menu.cutBottom,menu.dialogWidth,menu.sheetPercent?ctx.baseScreenH*menu.sheetPercent/100:menu.dialogHeight,
                    menu.sheetTwoColumns,ctx.uiEdgePadding?*ctx.uiEdgePadding:0,ctx.uiMenuPadding?*ctx.uiMenuPadding:0,menu.settingsSidebar);
                const int maxWidth=std::max(1,wrapLayout.body.w-48);
                std::istringstream paragraphs(expandVars(item.label, runtime, ctx));
                std::string paragraph;
                while (std::getline(paragraphs, paragraph)) while (!paragraph.empty()) {
                    size_t count = 1;
                    while (count < paragraph.size() && MeasureTextWidth(2, paragraph.substr(0, count + 1)) <= maxWidth) ++count;
                    if (count < paragraph.size()) {
                        const auto space = paragraph.rfind(' ', count);
                        if (space != std::string::npos && space > 0) count = space;
                    }
                    MenuItem wrapped = item; wrapped.command.clear(); wrapped.label = paragraph.substr(0, count);
                    menu.items.push_back(std::move(wrapped));
                    paragraph.erase(0, count);
                    while (!paragraph.empty() && paragraph.front() == ' ') paragraph.erase(0, 1);
                }
            } else menu.items.push_back(std::move(item));
            ++i;
        } else if ((op == "button" || op == "slider") && parts.size() >= 3) {
            const std::string arg = parts.size() >= 4 ? expandVars(parts[3], runtime, ctx) : std::string();
            MenuItem item = style;
            item.type = op == "slider" ? MenuItem::Type::Slider : MenuItem::Type::Button;
            item.label = parts[1];
            item.command = parts[2];
            item.arg = arg;
            if (parts.size() >= 5) item.iconPath = parts[4];
            menu.items.push_back(std::move(item));
            ++i;
        } else if (op == "scale" && parts.size() >= 2) {
            char* end = nullptr;
            const float value = std::strtof(parts[1].c_str(), &end);
            if (end != parts[1].c_str() && *end == '\0' && std::isfinite(value) && value > 0.0f) {
                menu.scale = std::clamp(value, 0.25f, 4.0f);
            } else {
                SDL_Log("SLIM MENU: invalid scale at %s:%d", menuPath(name).c_str(), lineInfo.lineNo);
            }
            ++i;
        } else if ((op == "align" || op == "menu_align" || op == "text_align") && parts.size() >= 3) {
            SlimMenuLayout::Align horizontal, vertical;
            if (parseMenuAlignment(parts[1], horizontal) && parseMenuAlignment(parts[2], vertical)) {
                if (op == "menu_align") {
                    menu.horizontal = horizontal;
                    menu.vertical = vertical;
                } else if (op == "text_align") {
                    style.labelHorizontal = horizontal;
                    style.labelVertical = vertical;
                } else {
                    style.horizontal = horizontal;
                    style.vertical = vertical;
                }
            } else {
                SDL_Log("SLIM MENU: invalid alignment at %s:%d", menuPath(name).c_str(), lineInfo.lineNo);
            }
            ++i;
        } else if (op == "tabs") {
            style.footerRow = 4;
            style.horizontal = SlimMenuLayout::Align::Center;
            style.vertical = SlimMenuLayout::Align::Start;
            style.docked = true;
            ++i;
        } else if (op == "footer" && parts.size() >= 2) {
            style.footerRow = std::clamp(std::atoi(parts[1].c_str()), 1, 3);
            style.horizontal = SlimMenuLayout::Align::Center;
            style.vertical = SlimMenuLayout::Align::End;
            style.docked = true;
            ++i;
        } else if (op == "snap" && parts.size() >= 3) {
            style.footerRow = 0;
            SlimMenuLayout::Align horizontal, vertical;
            if (SlimMenuLayout::parseSnap(parts[1], parts[2], horizontal, vertical)) {
                style.horizontal = horizontal; style.vertical = vertical;
                style.docked = horizontal != SlimMenuLayout::Align::Center || vertical != SlimMenuLayout::Align::Center;
            }
            ++i;
        } else if (op == "center") {
            style.footerRow = 0;
            style.horizontal = style.vertical = SlimMenuLayout::Align::Center;
            style.docked = false;
            ++i;
        } else if (op == "cut" && parts.size() >= 3) {
            menu.cutTop = std::clamp(std::atoi(parts[1].c_str()), 0, 4096);
            menu.cutBottom = std::clamp(std::atoi(parts[2].c_str()), 0, 4096);
            ++i;
        } else if (op == "get" && parts.size() >= 3) {
            const std::string url = makeApiUrl(ctx, expandVars(parts[2], runtime, ctx));
            runtime.vars[normalizeVarName(parts[1])] = url.empty() ? std::string() : ReadTextFile(url);
            ++i;
        } else if (op == "set" && parts.size() >= 3) {
            runtime.vars[normalizeVarName(parts[1])] = expandVars(parts[2], runtime, ctx);
            ++i;
        } else if (op == "if" && parts.size() >= 4) {
            int skipLines = 0;
            if (parts.size() >= 4 && parts[2] == "skip") {
                skipLines = std::max(0, std::atoi(parts[3].c_str()));
            } else if (parts.size() >= 5 && parts[2] == "false" && parts[3] == "skip") {
                skipLines = std::max(0, std::atoi(parts[4].c_str()));
            }
            if (skipLines <= 0) {
                SDL_Log("SLIM MENU: ignored malformed if at %s:%d: %s",
                        menuPath(name).c_str(), lineInfo.lineNo, lineInfo.text.c_str());
                ++i;
                continue;
            }
            i += varIsTruthy(parts[1], runtime, ctx) ? 1 : (std::size_t)skipLines + 1;
        } else {
            SDL_Log("SLIM MENU: ignored %s:%d: %s", menuPath(name).c_str(), lineInfo.lineNo, lineInfo.text.c_str());
            ++i;
        }
    }
    if (menu.title.empty()) menu.title = name;
    return menu;
}

std::string makeApiUrl(const SlimMenuContext& ctx, std::string path) {
    if (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) return path;
    std::string base = selectedServer(ctx);
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.empty()) return {};
    if (path.empty() || path[0] != '/') path = "/" + path;
    return base + path;
}

std::string localLevelsFolderPath() {
    std::filesystem::path dir = std::filesystem::path(GetAppSaveRootPath()) / "local levels";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.string();
}

std::string joinUrlPath(std::string base, std::string path) {
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (path.empty() || path.front() != '/') path = "/" + path;
    return base + path;
}

std::string urlEncodePathSegment(const std::string& in) {
    std::ostringstream out;
    const char* hex = "0123456789ABCDEF";
    for (unsigned char ch : in) {
        const bool safe = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                          (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
                          ch == '.' || ch == '~';
        if (safe) {
            out << (char)ch;
        } else {
            out << '%' << hex[ch >> 4] << hex[ch & 15];
        }
    }
    return out.str();
}

bool jsonValueLooksMod(const nlohmann::json& value) {
    if (!value.is_object()) return false;
    const auto boolField = [&](const char* key) {
        return value.contains(key) && value[key].is_boolean() && value[key].get<bool>();
    };
    if (boolField("mod") || boolField("moderator") || boolField("isMod") ||
        boolField("isModerator") || boolField("admin") || boolField("isAdmin")) {
        return true;
    }
    auto roleLooksMod = [](std::string role) {
        role = toLowerAscii(trim(role));
        return role == "mod" || role == "moderator" || role == "admin" || role == "owner";
    };
    if (value.contains("role") && value["role"].is_string() && roleLooksMod(value["role"].get<std::string>())) return true;
    if (value.contains("roles") && value["roles"].is_array()) {
        for (const auto& role : value["roles"]) {
            if (role.is_string() && roleLooksMod(role.get<std::string>())) return true;
        }
    }
    if (value.contains("claims") && jsonValueLooksMod(value["claims"])) return true;
    if (value.contains("customClaims") && jsonValueLooksMod(value["customClaims"])) return true;
    return false;
}

bool accountLookupResponseIsMod(const std::string& body) {
    if (body.empty()) return false;
    try {
        const nlohmann::json resp = nlohmann::json::parse(body);
        if (jsonValueLooksMod(resp)) return true;
        if (resp.is_object() && resp.contains("users") && resp["users"].is_array()) {
            for (const auto& user : resp["users"]) {
                if (jsonValueLooksMod(user)) return true;
            }
        }
    } catch (...) {}
    return false;
}

std::string accountLookupBody(const SlimMenuContext& ctx) {
    const std::string token = selectedToken(ctx);
    std::string base = selectedServer(ctx);
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (token.empty() || base.empty()) return {};

#if defined(__ANDROID__)
    {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (env) {
            jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
            jclass cls = activity ? env->GetObjectClass(activity) : nullptr;
            if (activity) env->DeleteLocalRef(activity);
            if (cls) {
                jmethodID mid = env->GetStaticMethodID(
                    cls, "gameServerLookupAccount",
                    "(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/String;");
                if (mid) {
                    jstring jBase = env->NewStringUTF(base.c_str());
                    jstring jToken = env->NewStringUTF(token.c_str());
                    jobject jRespObj = PerformJavaNetworkObject(env, cls, mid, {jBase, jToken}, (jint)10000);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    if (jBase) env->DeleteLocalRef(jBase);
                    if (jToken) env->DeleteLocalRef(jToken);
                    std::string respBody;
                    if (jRespObj) {
                        jstring jResp = static_cast<jstring>(jRespObj);
                        const char* cResp = env->GetStringUTFChars(jResp, nullptr);
                        if (cResp) {
                            respBody = cResp;
                            env->ReleaseStringUTFChars(jResp, cResp);
                        }
                        env->DeleteLocalRef(jRespObj);
                    }
                    env->DeleteLocalRef(cls);
                    if (!respBody.empty()) return respBody;
                } else {
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    env->DeleteLocalRef(cls);
                }
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }
#endif

#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) return {};
    const std::string url = base + "/api/auth/lookup";
    nlohmann::json req;
    req["idToken"] = token;
    const std::string body = req.dump();
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    const std::string authorization = "Authorization: Bearer " + token;
    headers = curl_slist_append(headers, authorization.c_str());
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kSlimMenuUserAgent);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
            std::string* out = static_cast<std::string*>(userdata);
            out->append(ptr, size * nmemb);
            return size * nmemb;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    const CURLcode rc = PerformNetworkRequest(curl, &respBody);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc == CURLE_OK && code >= 200 && code < 300) return respBody;
#endif

    return {};
}

bool currentAccountIsMod(SlimRuntime& runtime, const SlimMenuContext& ctx) {
    std::string base = selectedServer(ctx);
    std::string token = selectedToken(ctx);
    const std::string key = base + "\n" + token;
    if (runtime.accountRoleKey != key) runtime.vars.erase("__account_is_mod");
    auto cached = runtime.vars.find("__account_is_mod");
    if (cached != runtime.vars.end()) return cached->second == "true";
    if (base.empty() || token.empty()) return false;
    if (!runtime.accountRoleRequest.valid()) {
        runtime.pendingAccountRoleKey = key;
        runtime.accountRoleRequest = SubmitNetworkOperation([base, token]() mutable {
            SlimMenuContext snapshot;
            snapshot.capturedServer = true;
            snapshot.levelServerUrl = &base;
            snapshot.levelServerAuthToken = &token;
            return accountLookupResponseIsMod(accountLookupBody(snapshot));
        });
    }
    return false;
}

std::string prettyLevelLabelFromPath(const std::filesystem::path& path, const std::filesystem::path& root) {
    std::string label = path.stem().string();
    if (label.empty()) label = path.filename().string();
    const std::string relParent = path.parent_path().lexically_relative(root).generic_string();
    if (!relParent.empty() && relParent != ".") label = relParent + "/" + label;
    for (char& ch : label) {
        if (ch == '_') ch = ' ';
    }
    return label;
}

void addUniqueLevel(std::vector<SlimLevelEntry>& out, SlimLevelEntry entry) {
    for (const auto& existing : out) {
        if (existing.path == entry.path) return;
    }
    out.push_back(std::move(entry));
}

std::vector<SlimLevelEntry> loadSlimLevelsFromDir(const std::string& dirPath) {
    std::vector<SlimLevelEntry> out;
    std::filesystem::path root(dirPath);
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || ec) return out;
    std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
    std::filesystem::recursive_directory_iterator end;
    while (!ec && it != end) {
        const auto entry = *it;
        std::error_code typeEc;
        if (entry.is_regular_file(typeEc) && !typeEc) {
            const std::filesystem::path p = entry.path();
            const std::string ext = toLowerAscii(p.extension().string());
            if (ext.empty() || ext == ".txt" || ext == ".bnnlvl" || ext == ".bin") {
                addUniqueLevel(out, SlimLevelEntry{prettyLevelLabelFromPath(p, root), p.string(), 0});
            }
        }
        it.increment(ec);
    }
    return out;
}

std::vector<SlimLevelEntry> loadSlimLevelsFromJson(const std::string& jsonPath, const std::string& baseDir) {
    std::vector<SlimLevelEntry> out;
    const std::string text = ReadTextFile(jsonPath);
    if (text.empty()) return out;
    nlohmann::json j;
    try { j = nlohmann::json::parse(text); } catch (...) { return out; }
    if (!j.contains("levels") || !j["levels"].is_array()) return out;
    for (const auto& v : j["levels"]) {
        if (!v.is_string()) continue;
        const std::string name = v.get<std::string>();
        std::filesystem::path labelPath(name);
        std::string label = labelPath.stem().string();
        if (label.empty()) label = labelPath.filename().string();
        const std::string parent = labelPath.parent_path().generic_string();
        if (!parent.empty() && parent != ".") label = parent + "/" + label;
        std::string path = baseDir.empty() ? name : (baseDir + "/" + name);
        const std::string bnn = ".bnnlvl";
        if (!FileExists(path) && path.size() > bnn.size() && path.substr(path.size() - bnn.size()) == bnn) {
            const std::string txtPath = path.substr(0, path.size() - bnn.size()) + ".txt";
            if (FileExists(txtPath)) path = txtPath;
        }
        if (FileExists(path)) addUniqueLevel(out, SlimLevelEntry{label, path, 0});
    }
    return out;
}

std::vector<SlimLevelEntry> loadLocalSlimLevels() {
    std::vector<SlimLevelEntry> out;
    for (const auto& e : loadSlimLevelsFromJson("assets/custom_levels/levels.json", "assets/custom_levels")) addUniqueLevel(out, e);
    for (const auto& e : loadSlimLevelsFromDir(localLevelsFolderPath())) addUniqueLevel(out, e);
#if !PLATFORMER_MOBILE
    for (const auto& e : loadSlimLevelsFromDir("custom_levels")) addUniqueLevel(out, e);
    for (const auto& e : loadSlimLevelsFromDir("assets/custom_levels")) addUniqueLevel(out, e);
#endif
    std::sort(out.begin(), out.end(), [](const SlimLevelEntry& a, const SlimLevelEntry& b) { return a.label < b.label; });
    return out;
}

int configuredLevelPageSize(const SlimMenuContext& ctx) {
    return LevelListPagination::clamp(ctx.levelListPageSize ? *ctx.levelListPageSize : LevelListPagination::kDefault);
}

OnlineLevelPage loadOnlineSlimLevels(const SlimMenuContext& ctx, int page, int pageSize, const std::string& filter,
                                    const std::string& query, const std::string& author) {
    OnlineLevelPage result;
    if (selectedServer(ctx).empty()) return result;
    const std::string rootText = ReadTextFile(makeApiUrl(ctx, "/levels.json?metadata=true&page=" +
        std::to_string(page) + "&page_size=" + std::to_string(std::clamp(pageSize, 1, 100)) + "&filter=" + filter +
        "&q=" + urlEncodePathSegment(query) + "&author=" + urlEncodePathSegment(author)));
    const auto response = nlohmann::json::parse(rootText);
    const auto& j = response.at("levels");
    if (!j.is_object()) throw std::runtime_error("Invalid level page response");
    result.page = response.at("page").get<int>();
    result.pageCount = std::max(1, response.at("page_count").get<int>());
    result.total = std::max(0, response.at("total").get<int>());
    result.maintenance = response.value("maintenance", false);
    auto& out = result.levels;
    const std::string base = selectedServer(ctx);
    for (auto it = j.begin(); it != j.end(); ++it) {
        int difficulty = 0;
        if (it.value().is_object() &&
            it.value().contains("difficulty") &&
            it.value()["difficulty"].is_number_integer()) {
            difficulty = std::clamp(it.value()["difficulty"].get<int>(), 0, 9);
        }
        int downloads = 0;
        int likes = 0;
        int dislikes = 0;
        if (it.value().is_object()) {
            if (it.value().contains("downloads") && it.value()["downloads"].is_number_integer()) {
                downloads = std::max(0, it.value()["downloads"].get<int>());
            }
            if (it.value().contains("likes") && it.value()["likes"].is_number_integer()) {
                likes = std::max(0, it.value()["likes"].get<int>());
            }
            if (it.value().contains("dislikes") && it.value()["dislikes"].is_number_integer()) {
                dislikes = std::max(0, it.value()["dislikes"].get<int>());
            }
        }
        const std::string id = it.key();
        addUniqueLevel(out, SlimLevelEntry{id, joinUrlPath(base, "/levels/" + id + "/data.json"), difficulty, downloads, likes, dislikes});
        if (it.value().is_object() && it.value().contains("name") && it.value()["name"].is_string()) {
            out.back().displayName = it.value()["name"].get<std::string>();
        }
        if (it.value().is_object() && it.value().contains("owner") && it.value()["owner"].is_string()) {
            out.back().owner = it.value()["owner"].get<std::string>();
        }
    }
    std::sort(out.begin(), out.end(), [](const SlimLevelEntry& a, const SlimLevelEntry& b) { return a.label < b.label; });
    return result;
}

std::string onlineCatalogKey(const SlimMenuContext& ctx) {
    return selectedServer(ctx);
}

std::shared_ptr<const OnlineLevelCatalog> loadOnlineCatalog(std::string base) {
    SlimMenuContext snapshot;
    snapshot.capturedServer = true;
    snapshot.levelServerUrl = &base;
    constexpr int batchSize = 100;
    auto first = loadOnlineSlimLevels(snapshot, 0, batchSize, "all", "", "");
    auto catalog = std::make_shared<OnlineLevelCatalog>();
    const int pageCount = first.pageCount;
    const int total = first.total;
    if (first.page != 0 || first.levels.size() > static_cast<std::size_t>(total) ||
        pageCount > std::max(1, total))
        throw std::runtime_error("Invalid level catalog pagination");
    catalog->maintenance = first.maintenance;
    catalog->levels = std::move(first.levels);
    for (int page = 1; page < pageCount; ++page) {
        auto next = loadOnlineSlimLevels(snapshot, page, batchSize, "all", "", "");
        if (next.page != page || next.pageCount != pageCount || next.total != total ||
            next.maintenance != catalog->maintenance)
            throw std::runtime_error("Level catalog changed during refresh");
        catalog->levels.insert(catalog->levels.end(), std::make_move_iterator(next.levels.begin()),
                               std::make_move_iterator(next.levels.end()));
    }
    std::sort(catalog->levels.begin(), catalog->levels.end(),
              [](const SlimLevelEntry& a, const SlimLevelEntry& b) { return a.label < b.label; });
    if (catalog->levels.size() != static_cast<std::size_t>(total) ||
        std::adjacent_find(catalog->levels.begin(), catalog->levels.end(),
            [](const SlimLevelEntry& a, const SlimLevelEntry& b) { return a.label == b.label; }) != catalog->levels.end())
        throw std::runtime_error("Incomplete level catalog; refresh to retry");
    for (const auto& level : catalog->levels)
        catalog->index.add(level.label, level.displayName, level.owner, level.difficulty);
    return catalog;
}

void invalidateOnlineCatalog(SlimRuntime& runtime, const SlimMenuContext& ctx) {
    runtime.onlineLevelsLoaded = false;
    auto& cache = onlineCatalogCache();
    if (cache.server == onlineCatalogKey(ctx)) cache.expires = {};
    // Results captured before an upload, vote, rating or explicit refresh may
    // no longer be valid. A later request must not publish that old snapshot.
    ++cache.revision;
    cache.request = {};
    cache.pendingServer.clear();
}

void updateOnlineCatalogPage(SlimRuntime& runtime, const SlimMenuContext& ctx) {
    const auto& query = runtime.vars["online_level_query"];
    const auto& author = runtime.vars["online_level_author"];
    const auto& filter = runtime.vars["online_level_filter"];
    const int size = configuredLevelPageSize(ctx);
    if (!runtime.onlineMatchesValid || query != runtime.indexedQuery ||
        author != runtime.indexedAuthor || filter != runtime.indexedFilter) {
        runtime.indexedQuery = query;
        runtime.indexedAuthor = author;
        runtime.indexedFilter = filter;
        runtime.onlineMatches = runtime.onlineCatalog ?
            runtime.onlineCatalog->index.find(query, author, filter) : std::vector<std::size_t>{};
        runtime.onlineMatchesValid = true;
    }
    runtime.onlineTotal = static_cast<int>(runtime.onlineMatches.size());
    runtime.onlinePageCount = static_cast<int>(LevelListPagination::pageCount(runtime.onlineMatches.size(), size));
    auto& pageValue = runtime.vars["online_level_page"];
    const int page = std::clamp(std::atoi(pageValue.c_str()), 0, runtime.onlinePageCount - 1);
    pageValue = std::to_string(page);
    const auto first = static_cast<std::size_t>(page) * static_cast<std::size_t>(size);
    const auto last = std::min(runtime.onlineMatches.size(), first + static_cast<std::size_t>(size));
    runtime.onlineLevels.clear();
    runtime.onlineLevels.reserve(last - first);
    for (auto i = first; i < last; ++i)
        runtime.onlineLevels.push_back(runtime.onlineCatalog->levels[runtime.onlineMatches[i]]);
}

const std::vector<SlimLevelEntry>& cachedSlimLevels(bool online, SlimRuntime& runtime, const SlimMenuContext& ctx) {
    if (online) {
        if (!runtime.vars.count("online_level_page")) runtime.vars["online_level_page"] = "0";
        if (!runtime.vars.count("online_level_filter")) runtime.vars["online_level_filter"] = "all";
        const std::string key = onlineCatalogKey(ctx);
        auto& cache = onlineCatalogCache();
        if (runtime.onlineLevelsKey != key) {
            runtime.onlineLevelsKey = key;
            runtime.onlineLevelsLoaded = false;
            runtime.onlineCatalog.reset();
            runtime.onlineMatchesValid = false;
            runtime.onlineLevels.clear();
            if (cache.server == key && cache.catalog) {
                runtime.onlineCatalog = cache.catalog;
                runtime.onlineLevelsLoaded = std::chrono::steady_clock::now() < cache.expires;
                runtime.vars["online_level_status"] = cache.catalog->maintenance ?
                    "Main server under maintenance. Published levels are read-only." : "";
            }
        }
        // Check expiry when a menu is entered/rebuilt, not on every rendered frame.
        if (runtime.onlineCatalog && cache.server == key && cache.catalog == runtime.onlineCatalog &&
            std::chrono::steady_clock::now() >= cache.expires)
            runtime.onlineLevelsLoaded = false;
        if (!key.empty() && !runtime.onlineLevelsLoaded && !runtime.onlineLevelsRequest.valid()) {
            runtime.pendingOnlineLevelsKey = key;
            runtime.vars["online_level_status"] = runtime.onlineCatalog ?
                "Refreshing cached levels..." : "";
            if (!cache.request.valid() || cache.pendingServer != key) {
                cache.pendingServer = key;
                ++cache.requestSerial;
                cache.request = SubmitNetworkOperation([base = key] { return loadOnlineCatalog(base); }).share();
            }
            runtime.pendingCatalogRevision = cache.revision;
            runtime.pendingCatalogSerial = cache.requestSerial;
            runtime.onlineLevelsRequest = cache.request;
        }
        if (key.empty()) {
            runtime.vars["online_level_status"] = "No level server configured.";
            runtime.onlineLevelsLoaded = true;
        }
        updateOnlineCatalogPage(runtime, ctx);
        return runtime.onlineLevels;
    }
    if (!runtime.localLevelsLoaded) {
        runtime.localLevels = loadLocalSlimLevels();
        runtime.localLevelsLoaded = true;
    }
    return runtime.localLevels;
}

bool quickOnlineEnabled(const SlimMenuContext& ctx) {
    return !Edition::lite && !AndroidRetirement::active() && (!ctx.levelSelectEnabled || *ctx.levelSelectEnabled);
}

// Recommendations originate from the entire catalog, while the normal
// detail/vote/download actions resolve entries on a paginated online list.
// Locate the exact stable path and align the normal page before opening it.
bool alignQuickLevelPage(SlimRuntime& runtime,const SlimMenuContext& ctx,const std::string& path) {
    if(!quickOnlineEnabled(ctx))return false;
    (void)cachedSlimLevels(true,runtime,ctx);
    if(!runtime.onlineCatalog)return false;
    const auto& levels=runtime.onlineCatalog->levels;
    const auto found=std::find_if(levels.begin(),levels.end(),[&](const SlimLevelEntry& level){return level.path==path;});
    if(found==levels.end())return false;
    runtime.vars["online_level_query"].clear();
    runtime.vars["online_level_author"].clear();
    runtime.vars["online_level_filter"]="all";
    const auto index=static_cast<int>(found-levels.begin());
    runtime.vars["online_level_page"]=std::to_string(index/configuredLevelPageSize(ctx));
    updateOnlineCatalogPage(runtime,ctx);
    return true;
}

std::string levelFilterLabel(const std::string& filter) {
    if (filter == "easy") return "EASY 1-3";
    if (filter == "medium") return "MEDIUM 4-6";
    if (filter == "hard") return "HARD 7-9";
    if (filter == "unrated") return "UNRATED";
    return "ALL";
}

bool levelMatchesFilter(const SlimLevelEntry& level, const std::string& filter) {
    if (filter == "easy") return level.difficulty >= 1 && level.difficulty <= 3;
    if (filter == "medium") return level.difficulty >= 4 && level.difficulty <= 6;
    if (filter == "hard") return level.difficulty >= 7 && level.difficulty <= 9;
    if (filter == "unrated") return level.difficulty == 0;
    return true;
}

std::string difficultySuffix(int difficulty) {
    return difficulty >= 1 && difficulty <= 9 ? (" [D" + std::to_string(difficulty) + "]") : std::string();
}

std::string levelStatsSuffix(const SlimLevelEntry& level) {
    return " [DL " + std::to_string(level.downloads) +
           " +" + std::to_string(level.likes) +
           " -" + std::to_string(level.dislikes) + "]";
}

std::string levelBrowserMenu(const std::string& prefix) {
    return prefix=="online"?"onlinelevels":prefix=="saved"?"savedlevels":"locallevels";
}

std::vector<SlimLevelEntry> filteredGeneratedLevels(const std::string& prefix, SlimRuntime& runtime, const SlimMenuContext& ctx) {
    std::vector<SlimLevelEntry> saved;
    if(prefix=="saved") {
        for(const auto& item:SavedLevels::list(SavedLevels::directory(GetAppSaveRootPath()))) {
            SlimLevelEntry entry{item.path.stem().string(),item.path.string(),item.difficulty};
            entry.displayName=item.name;entry.owner=item.owner;
            saved.push_back(std::move(entry));
        }
    }
    const auto& levels = prefix=="saved"?saved:cachedSlimLevels(prefix == "online", runtime, ctx);
    const std::string filterVar = prefix + "_level_filter";
    if (!runtime.vars.count(filterVar)) runtime.vars[filterVar] = "all";
    std::vector<SlimLevelEntry> filtered;
    for (const auto& level : levels) {
        if (levelMatchesFilter(level, runtime.vars[filterVar])) filtered.push_back(level);
    }
    return filtered;
}

std::string cachePathForOnlineLevel(const SlimLevelEntry& level) {
    const auto dir = SavedLevels::directory(GetAppSaveRootPath());
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string safe = level.label;
    for (char& ch : safe) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok) ch = '_';
    }
    if (safe.empty()) safe = "online_level";
    return (dir / (safe + "_" + std::to_string((unsigned long long)std::hash<std::string>{}(level.path)) + ".bin")).string();
}

bool updateOnlineLevelCache(const SlimLevelEntry& level, std::string& outPath) {
    outPath.clear();
    const std::string body = ReadTextFile(level.path);
    if (body.empty()) return false;
    const std::filesystem::path cachePath = cachePathForOnlineLevel(level);
    const std::filesystem::path tmpPath = cachePath.string() + ".tmp";
    std::error_code linkError;
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(cachePath.parent_path(),linkError)))return false;
    linkError.clear();
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(tmpPath,linkError)))return false;
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << body;
        out.flush();
        if (!out.good()) return false;
    }
    TileMap map; std::vector<ObjectInstance> objects; LevelMeta meta;
    if(!loadLevelBNNLVL(tmpPath.string(),map,objects,meta)) {
        std::error_code cleanup; std::filesystem::remove(tmpPath,cleanup); return false;
    }
    if(!SavedLevels::replaceFile(tmpPath,cachePath)) {
        std::error_code cleanup;std::filesystem::remove(tmpPath,cleanup);return false;
    }
    outPath = cachePath.string();
    SavedLevels::writeMetadata(cachePath,level.displayName.empty()?level.label:level.displayName,level.owner,level.difficulty);
    return true;
}

bool putOnlineLevelDifficulty(const SlimLevelEntry& level, int difficulty, const SlimMenuContext& ctx, std::string& status) {
    status.clear();
    const std::string token = selectedToken(ctx);
    std::string base = selectedServer(ctx);
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.empty()) {
        status = "Level server URL is not configured.";
        return false;
    }
    if (token.empty()) {
        status = "Sign in as a moderator first.";
        return false;
    }
    difficulty = std::clamp(difficulty, 0, 9);
    const std::string url = base + "/levels/" + urlEncodePathSegment(level.label) + "/difficulty";
    nlohmann::json payload;
    payload["difficulty"] = difficulty;
    const std::string body = payload.dump();

#if defined(__ANDROID__)
    {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (env) {
            jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
            if (cls) {
                jmethodID mid = env->GetStaticMethodID(
                    cls, "gameServerUploadLevel",
                    "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)I");
                if (mid) {
                    jstring jUrl = env->NewStringUTF(url.c_str());
                    jstring jBody = env->NewStringUTF(body.c_str());
                    jstring jToken = env->NewStringUTF(token.c_str());
                    jint code = PerformJavaNetworkInt(env, cls, mid, {jUrl, jBody, jToken}, (jint)15000);
                    if (jToken) env->DeleteLocalRef(jToken);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    if (jUrl) env->DeleteLocalRef(jUrl);
                    if (jBody) env->DeleteLocalRef(jBody);
                    env->DeleteLocalRef(cls);
                    if (code >= 200 && code < 300) {
                        status = difficulty > 0 ? ("Rated D" + std::to_string(difficulty) + ".") : "Rating cleared.";
                        return true;
                    }
                    status = "Rate failed (" + std::to_string((int)code) + ").";
                    return false;
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
                env->DeleteLocalRef(cls);
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }
#endif

#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) {
        status = "Rate failed (curl init).";
        return false;
    }
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    const std::string authorization = "Authorization: Bearer " + token;
    headers = curl_slist_append(headers, authorization.c_str());
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kSlimMenuUserAgent);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
            std::string* out = static_cast<std::string*>(userdata);
            out->append(ptr, size * nmemb);
            return size * nmemb;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    const CURLcode rc = PerformNetworkRequest(curl, &respBody);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc == CURLE_OK && code >= 200 && code < 300) {
        status = difficulty > 0 ? ("Rated D" + std::to_string(difficulty) + ".") : "Rating cleared.";
        return true;
    }
    status = "Rate failed (" + std::to_string(code) + ").";
    return false;
#else
    status = "Rate failed (network PUT unavailable).";
    return false;
#endif
}

bool putOnlineLevelVote(const SlimLevelEntry& level, const std::string& vote, const SlimMenuContext& ctx, std::string& status) {
    status.clear();
    const std::string token = selectedToken(ctx);
    std::string base = selectedServer(ctx);
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.empty()) {
        status = "Level server URL is not configured.";
        return false;
    }
    if (token.empty()) {
        status = "Sign in to vote.";
        return false;
    }
    const std::string url = base + "/levels/" + urlEncodePathSegment(level.label) + "/vote";
    nlohmann::json payload;
    payload["vote"] = vote;
    const std::string body = payload.dump();

#if defined(__ANDROID__)
    {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (env) {
            jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
            if (cls) {
                jmethodID mid = env->GetStaticMethodID(
                    cls, "gameServerUploadLevel",
                    "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)I");
                if (mid) {
                    jstring jUrl = env->NewStringUTF(url.c_str());
                    jstring jBody = env->NewStringUTF(body.c_str());
                    jstring jToken = env->NewStringUTF(token.c_str());
                    jint code = PerformJavaNetworkInt(env, cls, mid, {jUrl, jBody, jToken}, (jint)15000);
                    if (jToken) env->DeleteLocalRef(jToken);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    if (jUrl) env->DeleteLocalRef(jUrl);
                    if (jBody) env->DeleteLocalRef(jBody);
                    env->DeleteLocalRef(cls);
                    if (code >= 200 && code < 300) {
                        status = vote == "clear" ? "Vote cleared." : "Vote saved.";
                        return true;
                    }
                    status = "Vote failed (" + std::to_string((int)code) + ").";
                    return false;
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
                env->DeleteLocalRef(cls);
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }
#endif

#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) {
        status = "Vote failed (curl init).";
        return false;
    }
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    const std::string authorization = "Authorization: Bearer " + token;
    headers = curl_slist_append(headers, authorization.c_str());
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kSlimMenuUserAgent);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
            std::string* out = static_cast<std::string*>(userdata);
            out->append(ptr, size * nmemb);
            return size * nmemb;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    const CURLcode rc = PerformNetworkRequest(curl, &respBody);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc == CURLE_OK && code >= 200 && code < 300) {
        status = vote == "clear" ? "Vote cleared." : "Vote saved.";
        return true;
    }
    status = "Vote failed (" + std::to_string(code) + ").";
    return false;
#else
    status = "Vote failed (network PUT unavailable).";
    return false;
#endif
}

bool putServerUpdateTrigger(const SlimMenuContext& ctx, std::string& status) {
    status.clear();
    const std::string token = selectedToken(ctx);
    std::string base = selectedServer(ctx);
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.empty()) {
        status = "Level server URL is not configured.";
        return false;
    }
    if (token.empty()) {
        status = "Sign in as a moderator first.";
        return false;
    }
    const std::string url = base + "/api/server/update";
    const std::string body = "{}";

#if defined(__ANDROID__)
    {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (env) {
            jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
            if (cls) {
                jmethodID mid = env->GetStaticMethodID(
                    cls, "gameServerUploadLevel",
                    "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)I");
                if (mid) {
                    jstring jUrl = env->NewStringUTF(url.c_str());
                    jstring jBody = env->NewStringUTF(body.c_str());
                    jstring jToken = env->NewStringUTF(token.c_str());
                    jint code = PerformJavaNetworkInt(env, cls, mid, {jUrl, jBody, jToken}, (jint)15000);
                    if (jToken) env->DeleteLocalRef(jToken);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    if (jUrl) env->DeleteLocalRef(jUrl);
                    if (jBody) env->DeleteLocalRef(jBody);
                    env->DeleteLocalRef(cls);
                    if (code >= 200 && code < 300) {
                        status = "Server update triggered.";
                        return true;
                    }
                    if (code == 503) status = "Server update is not configured.";
                    else if (code == 403) status = "Moderator account required.";
                    else status = "Server update failed (" + std::to_string((int)code) + ").";
                    return false;
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
                env->DeleteLocalRef(cls);
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }
#endif

#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) {
        status = "Server update failed (curl init).";
        return false;
    }
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    const std::string authorization = "Authorization: Bearer " + token;
    headers = curl_slist_append(headers, authorization.c_str());
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kSlimMenuUserAgent);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
            std::string* out = static_cast<std::string*>(userdata);
            out->append(ptr, size * nmemb);
            return size * nmemb;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    const CURLcode rc = PerformNetworkRequest(curl, &respBody);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc == CURLE_OK && code >= 200 && code < 300) {
        status = "Server update triggered.";
        return true;
    }
    if (code == 503) status = "Server update is not configured.";
    else if (code == 403) status = "Moderator account required.";
    else status = "Server update failed (" + std::to_string(code) + ").";
    return false;
#else
    status = "Server update failed (network PUT unavailable).";
    return false;
#endif
}

void prepareMenuData(const std::string& name, SlimRuntime& runtime, const SlimMenuContext& ctx) {
    runtime.menuRows.clear();
    auto& v = runtime.vars;
    for (const auto* key : {"mod_status", "level_detail_status", "online_level_status", "local_level_status",
            "character_file_status", "character_texture_status", "saved_level_status"}) v.try_emplace(key, "");
    auto flag = [&](const std::string& key, bool value) { v[key] = value ? "true" : "false"; };
    auto row = [&](const std::string& table, MenuScript::Row fields) { runtime.menuRows[table].push_back(std::move(fields)); };
    flag("android", SDL_GetPlatform() == std::string("Android"));
    flag("nightly_build", PLATFORMER_BUILD_NIGHTLY != 0);
    flag("mods_available", ctx.mods != nullptr);
    v["mods_platform"] = NativeMods::Loader::platform();
    v["client_version"] = fallbackText(ctx.versionString,"dev");
    v["client_version_id"] = fallbackText(ctx.versionIdString,"dev");
    v["log_path"] = ctx.getLogPath ? ctx.getLogPath() : "";
    v["logcat_status"] = ctx.getLogcatStatus ? ctx.getLogcatStatus() : "";
    if (name == "settingsgraphics" && ctx.graphics) {
        for (const auto& option : ctx.graphics->options) {
            row("graphics_devices", {{"id",option.id},{"name",(option.id == ctx.graphics->pending ? std::string("Selected: ") : "") + option.label}});
        }
    }
    if(name=="settingsexperiments") {
        // Capture the revision before building rows. If the background fetch
        // finishes during enumeration, the next frame rebuilds this list.
        v["feature_experiment_revision"]=std::to_string(FeatureExperiments::statusRevision());
        v["feature_experiments_current"]=FeatureExperiments::disabledNow()?"DISABLED":"ENABLED";
        v["feature_experiments_next"]=FeatureExperiments::disabledNextLaunch()?"DISABLED":"ENABLED";
        for(const auto& feature:FeatureExperiments::statusList()) {
            const auto state=[&](bool enabled) {
                return feature.available?(enabled?"ENABLED":"DISABLED"):"UNAVAILABLE";
            };
            row("feature_experiments",{
                {"id",std::to_string(feature.id)},{"name",feature.name},
                {"current",state(feature.currentEnabled)},{"next",state(feature.nextEnabled)},
                {"current_percent",FeatureExperiments::percentageLabel(feature.currentPercentage)},
                {"next_percent",FeatureExperiments::percentageLabel(feature.nextPercentage)},
                {"available",feature.available?"true":"false"},
                {"override",FeatureExperiments::overrideLabel(feature.nextOverride)}
            });
        }
    }
    if (name == "gamelog") {
        const auto lines = ctx.getLogLines ? ctx.getLogLines() : std::vector<std::string>{};
        for (size_t i = lines.size() > 50 ? lines.size() - 50 : 0; i < lines.size(); ++i) {
            auto text = lines[i].substr(0, 160);
            std::replace(text.begin(), text.end(), '\n', ' '); std::replace(text.begin(), text.end(), '\r', ' ');
            row("log_lines", {{"text", text}});
        }
        flag("has_log_lines", !lines.empty());
    }
    if (name == "settingsmods" && ctx.mods) {
        for (const auto& mod : ctx.mods->list()) row("mods", {{"id",mod.id},{"name",mod.name},
            {"version",mod.version},{"state",mod.enabled?"ON":"OFF"},{"status",mod.status},{"icon",mod.icon}});
        flag("has_mods", !ctx.mods->list().empty());
    }
    if (name == "achievements") {
        int unlocked = 0, count = 0;
        static const std::set<std::string> emptyCatalog;
        const auto& catalog = ctx.campaignCoinCatalog ? *ctx.campaignCoinCatalog : emptyCatalog;
        const Achievements emptyProgress;
        const auto& progress = ctx.achievements ? *ctx.achievements : emptyProgress;
        for (const auto& def : Achievements::definitions) if (Edition::achievementAvailable(def.id)) {
            const bool earned = ctx.achievements && ctx.achievements->has(def.id);
            ++count; unlocked += earned;
            row("achievements", {{"id",def.id},{"title",def.title},{"state",earned?"UNLOCKED":"LOCKED"},{"unlocked",earned?"true":"false"},
                {"requirements",progress.requirementSummary(def.id,catalog)}});
        }
        v["achievement_count"] = std::to_string(count); v["achievement_unlocked"] = std::to_string(unlocked);
    }
    if (name.rfind("achievement:",0)==0) {
        const auto id=name.substr(12);
        for (const auto& def : Achievements::definitions) if (id==def.id) v["achievement_title"]=def.title;
        flag("achievement_earned",ctx.achievements && ctx.achievements->has(id));
        if (ctx.achievements) for (const auto& req : ctx.achievements->requirements(id,
                ctx.campaignCoinCatalog ? *ctx.campaignCoinCatalog : std::set<std::string>{}))
            row("requirements",{{"label",req.label},{"current",std::to_string(req.current)},
                {"total",std::to_string(req.total)},{"available",req.total>0?"true":"false"}});
    }
    if (name=="settingsupdater") {
        runtime.updater=readUpdaterState(ctx); const auto& state=runtime.updater;
        v["updater_status"]=state.status; v["updater_latest"]=state.latestVersion;
        v["updater_detail"]=state.detail; v["updater_notice"]=runtime.updaterNotice;
        v["updater_notes"]=state.notes; v["updater_action"]=state.actionLabel();
        v["updater_percent"]=std::to_string(state.percent);
        v["update_channel"]=ctx.getUpdateChannel?ctx.getUpdateChannel():"stable";
        flag("updater_available",state.available); flag("updater_not_configured",state.status=="NOT CONFIGURED");
        flag("updater_progress",state.status.rfind("DOWNLOADING",0)==0||state.percent>0);
        flag("can_select_channel",ctx.selectUpdateChannel&&!state.busy());
    }
    const int slot=ctx.activeSaveSlotIndex?*ctx.activeSaveSlotIndex:0;
    v["save_slot_number"]=std::to_string(slot+1);
    flag("save_exists",name=="saveplay"&&HasGameSnapshot(slot));
    flag("world_select_unlocked",ctx.progression&&ctx.progression->worldSelectUnlocked);
    flag("hardmode_unlocked",!Edition::lite&&ctx.progression&&ctx.progression->hardmodeUnlocked);
    if (name=="worldselect") for(int world=1;world<=7;++world) if(Edition::worldSelectable(world))
        row("worlds",{{"number",std::to_string(world)}});
    const auto practiceButtons=LoadGameButtonStates(slot);
    bool practiceAvailable=false;
    for(int level=1;level<=kHardmodeLevelCount;++level) {
        const bool unlocked=!Edition::lite && ctx.progression && CanPracticeHardmodeLevel(level,*ctx.progression,practiceButtons);
        practiceAvailable=practiceAvailable || unlocked;
        if(name=="hardmodepractice") row("practice_levels",{{"number",std::to_string(level)},
            {"world",std::to_string((level-1)/3+1)},{"unlocked",unlocked?"true":"false"}});
    }
    flag("hardmode_practice_available",practiceAvailable);
    flag("character_available",ctx.characterAppearance&&!Edition::lite);
    if (name.rfind("character",0)==0 && ctx.characterAppearance) {
        auto a=*ctx.characterAppearance; a.normalize();
        flag("character_enabled",a.enabled); flag("sprite_layers",!a.sprites.base.empty());
        flag("has_custom_hair",!a.hairPixels.empty()); flag("uncap_hair",a.uncapHairLength);
        flag("hair_parts_selected",a.hairStyle==CharacterCreator::customPartsHairStyle&&a.sprites.base.empty());
        v["sprite_name"]=a.sprites.name;
        v["hair_limit"]=std::to_string(a.uncapHairLength?CharacterCreator::overrideHairLengthLimit:CharacterCreator::normalHairLengthLimit);
        v["skin_color"]=CharacterCreator::skinColors[a.skin].name;
        v["hair_style"]=CharacterCreator::hairStyles[a.hairStyle];
        v["hair_color"]=CharacterCreator::colors[a.hairColor].name;
        v["shirt_color"]=CharacterCreator::colors[a.shirt].name;
        v["pants_color"]=CharacterCreator::colors[a.pants].name;
        v["hat_style"]=CharacterCreator::hats[a.hat];
        v["accent_color"]=CharacterCreator::colors[a.accent].name;
        v["hair_texture"]=CharacterCreator::textureNames[a.textures[(int)CharacterCreator::Part::Hair]];
        v["visual_build"]=CharacterCreator::builds[a.build];
        for (size_t i=0;i<runtime.importedCharacters.size();++i)
            row("imported_characters",{{"index",std::to_string(i)},{"name",runtime.importedCharacters[i].sprites.name}});
        for (const auto& preset:CharacterCreator::placeholderCharacters)
            row("character_presets",{{"id",preset.id},{"name",preset.name},
                {"selected",CharacterCreator::save(a)==CharacterCreator::save(preset.appearance)?"true":"false"}});
        for(int i=0;i<(int)a.hairShape.size();++i)
            row("hair_shapes",{{"id",CharacterCreator::hairShapeIds[i]},{"name",CharacterCreator::hairShapeNames[i]},
                {"value",std::to_string(a.hairShape[i])},{"shortenable",a.uncapHairLength&&CharacterCreator::isHairLength(i)?"true":"false"}});
        const int attributes[]={a.speed,a.jump,a.acceleration,a.springiness,a.gravity};
        const char* attributeIds[]={"speed","jump","acceleration","springiness","gravity"};
        for(int i=0;i<5;++i) v[std::string("attribute_")+attributeIds[i]]=std::to_string(CharacterCreator::statPercent[attributes[i]]);
        for(int i=0;i<6;++i) row("character_parts",{{"id",CharacterCreator::partIds[i]},
            {"name",CharacterCreator::partNames[i]},{"texture",CharacterCreator::textureNames[a.textures[i]]}});
    }
    if(name=="quicklaunch") {
        if(runtime.sheetOwner!="quicklaunch")runtime.quickRotation={};
        const int active=std::clamp(slot,0,kSaveSlotCount-1);
        bool hasSaves=false;
        for(int offset=0;offset<kSaveSlotCount;++offset) {
            const int saveSlot=(active+offset)%kSaveSlotCount;
            const auto number=std::to_string(saveSlot+1);
            const auto prefix="Slot "+number+(saveSlot==active?" (Active)":"");
            if(HasGameSnapshot(saveSlot)) {
                row("quick_saves",{{"label",prefix+" - Adventure"},{"choice",number+":adventure"}});
                hasSaves=true;
            }
            if(!Edition::lite && HasGameSnapshot(saveSlot,true) && LoadGameProgression(saveSlot).hardmodeUnlocked) {
                row("quick_saves",{{"label",prefix+" - Hardmode"},{"choice",number+":hardmode"}});
                hasSaves=true;
            }
        }
        flag("quick_has_saves",hasSaves);
        const bool online=quickOnlineEnabled(ctx);
        flag("quick_online_enabled",online);
        flag("quick_two_columns",online&&QuickLaunch::wideSheet(ctx.baseScreenW,ctx.baseScreenH));
        runtime.quickHighlights.clear();
        if(online) {
            (void)cachedSlimLevels(true,runtime,ctx);
            if(runtime.onlineCatalog) {
                const auto& catalog=runtime.onlineCatalog->levels;
                if(!catalog.empty()&&!runtime.quickRotation.started) {
                    const auto epoch=std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();
                    runtime.quickRotation.begin(SDL_GetTicks(),static_cast<std::uint64_t>(std::max<std::int64_t>(0,epoch))/QuickLaunch::rotationMilliseconds);
                }
                for(const auto index:QuickLaunch::rotationPicks(catalog.size(),runtime.quickRotation.round)) {
                    const auto& level=catalog[index];
                    const auto label=QuickLaunch::label(level.displayName.empty()?level.label:level.displayName,48)+
                        difficultySuffix(level.difficulty)+(level.owner.empty()?"":" by "+QuickLaunch::label(level.owner,24));
                    row("quick_levels",{{"index",std::to_string(runtime.quickHighlights.size())},{"label",label}});
                    runtime.quickHighlights.push_back(level);
                }
            }
        }
        flag("quick_levels_empty",runtime.quickHighlights.empty());
        flag("quick_levels_loading",online&&runtime.onlineLevelsRequest.valid());
        v["quick_level_status"]=v["online_level_status"].empty()?"No published levels yet.":v["online_level_status"];
    }
    if (name=="leveldetail") {
        const auto source=v.count("detail_source")?v["detail_source"]:"local";
        int index=v.count("detail_index")?std::atoi(v["detail_index"].c_str()):-1;
        if(source=="online" && v["detail_from_quick"]=="1" && !v["detail_path"].empty())
            (void)alignQuickLevelPage(runtime,ctx,v["detail_path"]);
        const auto levels=filteredGeneratedLevels(source,runtime,ctx);
        if(source=="online" && !v["detail_path"].empty()) {
            const auto found=std::find_if(levels.begin(),levels.end(),[&](const SlimLevelEntry& level){return level.path==v["detail_path"];});
            index=found==levels.end()?-1:static_cast<int>(found-levels.begin());
            v["detail_index"]=std::to_string(index);
        }
        if(source=="saved") {
            const auto found=std::find_if(levels.begin(),levels.end(),[&](const SlimLevelEntry& level){return level.path==v["saved_detail_path"];});
            index=found==levels.end()?-1:static_cast<int>(found-levels.begin());
            v["detail_index"]=std::to_string(index);
        }
        flag("account_is_mod", source=="online" && currentAccountIsMod(runtime,ctx));
        flag("detail_online",source=="online"); flag("detail_available",index>=0&&index<(int)levels.size());
        flag("detail_has_owner",false);
        flag("detail_saved",source=="saved"); flag("detail_downloaded",false);
        v["detail_back"]=source=="online"&&v["detail_from_quick"]=="1"?"quicklaunch":levelBrowserMenu(source);
        if(index>=0&&index<(int)levels.size()) {
            const auto& level=levels[index];
            v["detail_label"]=level.displayName.empty()?level.label:level.displayName; v["detail_path"]=level.path;
            v["detail_owner"]=level.owner;
            flag("detail_has_owner", (source=="online"||source=="saved") && !level.owner.empty());
            if(source=="online") flag("detail_downloaded",SavedLevels::validFile(cachePathForOnlineLevel(level)));
            v["detail_difficulty"]=level.difficulty>0?std::to_string(level.difficulty):"?";
            v["detail_downloads"]=std::to_string(level.downloads);v["detail_likes"]=std::to_string(level.likes);
            v["detail_dislikes"]=std::to_string(level.dislikes);
            if(source=="local")v["detail_verified"]=IsLocalLevelVerified(level.path)?"true":"false";
            flag("can_rate_level",source=="online"&&currentAccountIsMod(runtime,ctx));
        }
    }
    if(name=="locallevels"||name=="onlinelevels"||name=="savedlevels") {
        const bool online=name=="onlinelevels";const std::string prefix=online?"online":name=="savedlevels"?"saved":"local";
        const auto pageVar=prefix+"_level_page",filterVar=prefix+"_level_filter";
        const int pageSize = configuredLevelPageSize(ctx);
        const std::string pageSizeKey = std::to_string(pageSize);
        if (v["active_level_list_page_size"] != pageSizeKey) {
            v["active_level_list_page_size"] = pageSizeKey;
            v["local_level_page"] = v["online_level_page"] = v["saved_level_page"] = "0";
            runtime.onlinePageCount = 1;
            runtime.onlineTotal = 0;
            runtime.scrollY = {};
        }
        if(!v.count(pageVar))v[pageVar]="0";if(!v.count(filterVar))v[filterVar]="all";
        const auto filtered=filteredGeneratedLevels(prefix,runtime,ctx);
        const int pages=online?runtime.onlinePageCount:static_cast<int>(LevelListPagination::pageCount(filtered.size(), pageSize));
        const int page=online?std::max(0,std::atoi(v[pageVar].c_str())):std::clamp(std::atoi(v[pageVar].c_str()),0,pages-1);
        v[pageVar]=std::to_string(page);v["level_prefix"]=prefix;v["level_filter_label"]=levelFilterLabel(v[filterVar]);
        v["level_page_number"]=std::to_string(page+1);v["level_page_count"]=std::to_string(pages);
        v["level_total"]=online?std::to_string(runtime.onlineTotal):std::to_string(filtered.size());
        v["online_search_label"] = v["online_level_query"].empty() ? "All" : v["online_level_query"];
        v["online_author_label"] = v["online_level_author"].empty() ? "All" : v["online_level_author"];
        flag("levels_online",online);flag("levels_empty",filtered.empty());
        flag("levels_loading",online&&runtime.onlineLevelsRequest.valid());flag("levels_loaded",online&&runtime.onlineLevelsLoaded);
        const int start=online?0:page*pageSize,end=std::min((int)filtered.size(),start+pageSize);
        for(int i=start;i<end;++i) {
            const auto& level=filtered[i];
            row("levels",{{"index",std::to_string(i)},{"path",level.path},{"label",(level.displayName.empty()?level.label:level.displayName)+ difficultySuffix(level.difficulty)+(online?levelStatsSuffix(level):std::string())}});
        }
    }
}


SlimMenuLayout::Layout layoutFor(const SlimMenu& menu, const SlimRuntime& runtime, const SlimMenuContext& ctx) {
    std::vector<SlimMenuLayout::Item> items;
    const int buttonWidth = std::clamp(ctx.baseScreenW * 2 / 5, 220, 520);
    for (const auto& item : menu.items) {
        if(item.type==MenuItem::Type::Image) {
            items.push_back({item.image.width,item.image.height,item.horizontal,item.vertical,item.docked,item.footerRow});
            continue;
        }
        const bool button = item.interactive();
        if (item.command == "difficulty_badge") {
            items.push_back({64, 64, item.horizontal, item.vertical, item.docked});
            continue;
        }
        if (item.command == "updater_progress") {
            items.push_back({buttonWidth, 44, item.horizontal, item.vertical, item.docked});
            continue;
        }
        items.push_back({button ? buttonWidth : MeasureTextWidth(2, item.command == "literal_log" ? item.label : expandVars(item.label, runtime, ctx)),
                         item.type == MenuItem::Type::Slider ? 80 : (button ? (menu.sheetPercent?46:54) : 24), item.horizontal, item.vertical, item.docked, item.footerRow});
    }
    const auto panelHeight=menu.sheetPercent?ctx.baseScreenH*menu.sheetPercent/100:menu.dialogHeight;
    auto layout=SlimMenuLayout::build(ctx.baseScreenW,ctx.baseScreenH,menu.scale*UiScale::multiplier(ctx.uiScalePercent?*ctx.uiScalePercent:100),menu.horizontal,
        menu.sheetPercent?SlimMenuLayout::Align::End:menu.vertical,items,menu.cutTop,menu.cutBottom,
        menu.dialogWidth,panelHeight,menu.sheetTwoColumns,ctx.uiEdgePadding?*ctx.uiEdgePadding:0,ctx.uiMenuPadding?*ctx.uiMenuPadding:0,menu.settingsSidebar);
    if(menu.sheetPercent) {
        const auto now=SDL_GetTicks();
        const auto started=runtime.sheetClosingAt?runtime.sheetClosingAt:runtime.sheetOpenedAt;
        const auto elapsed=started&&now>=started?now-started:QuickLaunch::slideMilliseconds;
        const auto hiddenY=static_cast<int>(std::ceil(ctx.baseScreenH/layout.scale))+1;
        const auto displacement=QuickLaunch::slideOffset(layout.panel.y,hiddenY,elapsed,runtime.sheetClosingAt!=0);
        layout=SlimMenuLayout::translated(std::move(layout),displacement);
    }
    return layout;
}

size_t buttonItemIndex(const SlimMenu& menu, int button) {
    for (size_t i = 0; i < menu.items.size(); ++i) {
        if (menu.items[i].interactive() && button-- == 0) return i;
    }
    return menu.items.size();
}

bool drawMenuSprite(const SlimRuntime& runtime, SDL_Renderer* ren, const char* name,
                    const SDL_Rect& dst, float border = 0.0f) {
    const auto it=runtime.menuFrames.find(name);
    return it!=runtime.menuFrames.end() &&
        SlimButtonSurface::sprite(ren,runtime.menuTexture,it->second,dst,border);
}

// Preserve the existing window art but let the blurred originating scene show
// through the whole panel, while keeping the menu art readable.
void drawTranslucentMenuPanel(const SlimRuntime& runtime, SDL_Renderer* ren, const SDL_Rect& panel) {
    if(UnifiedMenu::enabled()) { UnifiedMenu::window(ren,panel); return; }
    constexpr Uint8 panelOpacity = 224; // About 88% opaque; keep the frosted scene subtle.
    bool textured = false;
    if (runtime.menuTexture) {
        Uint8 previousAlpha = 255;
        SDL_GetTextureAlphaMod(runtime.menuTexture, &previousAlpha);
        SDL_SetTextureAlphaMod(runtime.menuTexture, panelOpacity);
        textured = drawMenuSprite(runtime, ren, "window", panel, 56.0f);
        SDL_SetTextureAlphaMod(runtime.menuTexture, previousAlpha);
    }
    if (!textured) {
        SDL_BlendMode previousBlend = SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(ren, &previousBlend);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 34, 49, 65, panelOpacity);
        SDL_RenderFillRect(ren, &panel);
        SDL_SetRenderDrawBlendMode(ren, previousBlend);
    }
}

// Keep the bevels, outlines, badges and text sharp; only the button fill
// reveals the lightly blurred panel. The difficulty dialog already has a
// blurred parent backdrop, so it can use the same translucent artwork.
void drawFrostedMenuButton(SlimRuntime& runtime, SDL_Renderer* ren, const SDL_Rect& rect,
                           SDL_Color fallback, ModalBackdrop* backdrop = nullptr) {
    const auto it=runtime.menuFrames.find("button_genreaic");
    SlimButtonSurface::draw(ren,runtime.menuTexture,it!=runtime.menuFrames.end()?&it->second:nullptr,
        rect,fallback,backdrop);
}

int* audioSliderValue(const MenuItem& item, SlimRuntime& runtime, const SlimMenuContext& ctx) {
    if (item.type != MenuItem::Type::Slider) return nullptr;
    const std::string name = normalizeVarName(item.command);
    if (name == "music_volume") return ctx.musicVolume;
    if (name == "sfx_volume") return ctx.sfxVolume;
    return runtime.audioQualityMenuOpen ? runtime.audioQualityDraft.slider(AudioQuality::control(name)) : nullptr;
}

bool drawSliderTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect& rect) {
    return DrawSliderTexture(renderer, texture, rect);
}

SDL_Rect audioSliderTrack(const SDL_Rect& row) {
    const int inset = std::min(20, (row.w - 1) / 2);
    return {row.x + inset, row.y + row.h - 24, std::max(1, row.w - 2 * inset), 12};
}

SDL_Rect menuExitRect(const SlimMenuContext& ctx) {
    const int edge=UiScale::safePadding(ctx.baseScreenW,ctx.baseScreenH,ctx.uiEdgePadding?*ctx.uiEdgePadding:0);
    const int size=std::clamp(int(44*UiScale::multiplier(ctx.uiScalePercent?*ctx.uiScalePercent:100)),20,
        std::max(20,std::min(ctx.baseScreenW,ctx.baseScreenH)/8));
    return {12+edge,12+edge,size,size};
}
DifficultySelector::Layout difficultyLayout(const SlimMenuContext& ctx) {
    return DifficultySelector::build(ctx.baseScreenW,ctx.baseScreenH,UiScale::multiplier(ctx.uiScalePercent?*ctx.uiScalePercent:100),
        ctx.uiEdgePadding?*ctx.uiEdgePadding:0,ctx.uiMenuPadding?*ctx.uiMenuPadding:0);
}
SDL_Rect sheetExitRect(const SlimMenuLayout::Layout& layout) {
    const int size=std::clamp(int(44*layout.scale),20,88);
    return {layout.window.x+layout.window.w-size-12,layout.window.y+12,size,size};
}

void renderMenuExit(SlimRuntime& runtime, const SlimMenuContext& ctx, bool focused,const SDL_Rect& exitRect) {
    ScopedTextScale exitText(exitRect.h/44.f);
    const bool enabled = !menuNetworkBusy(runtime);
    const SDL_Rect animatedRect = runtime.buttonAnimations.drawRect(-1, exitRect, focused,
        ctx.win, ctx.baseScreenW, ctx.baseScreenH, 1.0f, enabled);
    if(UnifiedMenu::enabled()) {
        UnifiedMenu::button(ctx.ren,animatedRect,focused,true,255,!enabled);
        const int size=std::max(1,int(std::min(animatedRect.w,animatedRect.h)*.62f));
        UnifiedMenu::icon(ctx.ren,UnifiedMenu::Icon::Close,SDL_Rect{animatedRect.x+(animatedRect.w-size)/2,animatedRect.y+(animatedRect.h-size)/2,size,size},
            UnifiedMenu::buttonInk(UnifiedMenu::Icon::Close,!enabled));
        return;
    }
    if (runtime.menuTexture) {
        Uint8 red = 255, green = 255, blue = 255;
        SDL_GetTextureColorMod(runtime.menuTexture, &red, &green, &blue);
        const Uint8 brightness = enabled ? (focused ? 255 : 220) : 100;
        SDL_SetTextureColorMod(runtime.menuTexture, brightness, brightness, brightness);
        const bool textured = drawMenuSprite(runtime, ctx.ren, "close-window", animatedRect);
        SDL_SetTextureColorMod(runtime.menuTexture, red, green, blue);
        if (textured) return;
    }
    SDL_SetRenderDrawColor(ctx.ren, enabled ? (focused ? 100 : 55) : 45, enabled ? 80 : 48, enabled ? 100 : 52, 255);
    SDL_RenderFillRect(ctx.ren, &animatedRect);
    SDL_SetRenderDrawColor(ctx.ren, enabled ? 210 : 85, enabled ? 225 : 90, enabled ? 245 : 95, 255);
    SDL_RenderRect(ctx.ren, &animatedRect);
    const SDL_Color color = enabled ? SDL_Color{255, 255, 255, 255} : SDL_Color{125, 130, 140, 255};
    DrawTextColored(ctx.ren, animatedRect.x + (animatedRect.w - MeasureTextWidth(2, "X")) / 2,
        animatedRect.y + (animatedRect.h-MeasureTextHeight(2))/2, 2, "X", color);
}

bool drawDifficultyBadge(SlimRuntime& runtime, SDL_Renderer* ren, const SDL_Rect& rect,
                         const std::string& label, bool chosen = false) {
    if (!runtime.difficultyAssetLoaded) {
        runtime.difficultyAssetLoaded = true;
        const auto frames = loadPlistFrames("assets/Sheets/df_menu-uhd.plist");
        const auto frame = frames.find("Diff");
        if (frame != frames.end()) {
            runtime.difficultyFrame = frame->second;
            runtime.difficultyTexture = loadTextureSafe(ren, "assets/Sheets/df_menu-uhd.png");
            if (runtime.difficultyTexture) {
                SDL_SetTextureScaleMode(runtime.difficultyTexture, SDL_SCALEMODE_LINEAR);
                SDL_SetTextureBlendMode(runtime.difficultyTexture, SDL_BLENDMODE_BLEND);
            }
        }
    }
    if (!runtime.difficultyTexture) return false;
    SDL_SetTextureColorMod(runtime.difficultyTexture, chosen ? 140 : 255, chosen ? 225 : 255, 255);
    renderFrame(ren, runtime.difficultyTexture, runtime.difficultyFrame, rect);
    SDL_SetTextureColorMod(runtime.difficultyTexture, 255, 255, 255);
    const int scale = rect.h >= 60 ? 3 : (rect.h >= 32 ? 2 : 1);
    DrawTextColored(ren, rect.x + (rect.w - MeasureTextWidth(scale, label)) / 2,
        rect.y + (rect.h - MeasureTextHeight(scale)) / 2, scale, label, SDL_Color{30, 30, 30, 255});
    return true;
}

void renderDifficultyPopup(SlimRuntime& runtime, const SlimMenuContext& ctx) {
    int savedW = 0, savedH = 0;
    SDL_RendererLogicalPresentation savedPresentation;
    SDL_GetRenderLogicalPresentation(ctx.ren, &savedW, &savedH, &savedPresentation);
    SDL_SetRenderLogicalPresentation(ctx.ren, ctx.baseScreenW, ctx.baseScreenH, SDL_LOGICAL_PRESENTATION_STRETCH);
    SDL_SetRenderViewport(ctx.ren, nullptr);
    SDL_SetRenderScale(ctx.ren, 1.0f, 1.0f);
    if (!UnifiedMenu::enabled()) {
        SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ctx.ren, 0, 0, 0, 100);
        const SDL_Rect canvas{0, 0, ctx.baseScreenW, ctx.baseScreenH};
        SDL_RenderFillRect(ctx.ren, &canvas);
        SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_NONE);
    }
    const auto layout = difficultyLayout(ctx);
    UnifiedMenu::ScopedSkin popupSkin(ctx.ren,&runtime.difficultyBackdrop);
    ScopedTextScale popupText(layout.scale);
    drawTranslucentMenuPanel(runtime, ctx.ren, layout.panel);
    auto centered = [&](const std::string& text, int y, int scale) {
        while (scale > 1 && MeasureTextWidth(scale, text) > layout.content.w - 24) --scale;
        DrawGameText(ctx.ren, layout.content.x + (layout.content.w - MeasureTextWidth(scale, text)) / 2, y, scale, text);
    };
    centered(runtime.difficultyMenu.title, layout.content.y + int(12*layout.scale), 3);
    centered(runtime.difficultyMenu.text("instructions"), layout.content.y + layout.content.h * 15 / 100, 1);
    for (int i = 0; i < (int)layout.buttons.size(); ++i) {
        const bool chosen = i <= 9 && i == runtime.difficultyChoice;
        const bool focused = i == runtime.difficultyFocus;
        const auto rect = runtime.buttonAnimations.drawRect(10000 + i, layout.buttons[i], focused,
            ctx.win, ctx.baseScreenW, ctx.baseScreenH, 1.0f, !runtime.difficultySaving);
        if(UnifiedMenu::enabled()) UnifiedMenu::button(ctx.ren,rect,chosen||focused,i==11,255,runtime.difficultySaving);
        else drawFrostedMenuButton(runtime, ctx.ren, rect,
            chosen ? SDL_Color{65,135,170,255} : SDL_Color{48,73,98,255});
        if (i <= 9) {
            const int size = std::max(1, std::min(rect.w - 8, rect.h - 8));
            const SDL_Rect badge{i == 0 ? rect.x + 8 : rect.x + (rect.w - size) / 2,
                rect.y + (rect.h - size) / 2, size, size};
            if (drawDifficultyBadge(runtime, ctx.ren, badge, i == 0 ? "?" : std::to_string(i), chosen)) {
                if (i == 0) {
                    const int scale = MeasureTextWidth(2, runtime.difficultyMenu.control("unrated").label) < rect.w - size - 24 ? 2 : 1;
                    DrawGameText(ctx.ren, rect.x + size + 16, rect.y + (rect.h - MeasureTextHeight(scale)) / 2, scale, runtime.difficultyMenu.control("unrated").label);
                }
                continue;
            }
        }
        const std::string text = i == 0 ? runtime.difficultyMenu.control("unrated").label : (i == 10 ? runtime.difficultyMenu.control("apply").label : (i == 11 ? runtime.difficultyMenu.control("cancel").label : std::to_string(i)));
        if(UnifiedMenu::enabled() && (i==10||i==11)) {
            UnifiedMenu::label(ctx.ren,rect,i==10?UnifiedMenu::Icon::Check:UnifiedMenu::Icon::Close,text,2,255,false,runtime.difficultySaving);
            continue;
        }
        const int scale = MeasureTextWidth(2, text) < rect.w - 12 ? 2 : 1;
        DrawGameText(ctx.ren, rect.x + (rect.w - MeasureTextWidth(scale, text)) / 2,
            rect.y + (rect.h - MeasureTextHeight(scale)) / 2, scale, text);
    }
    if (runtime.difficultySaving) centered(runtime.difficultyMenu.text("saving"), layout.content.y + layout.content.h * 80 / 100, 1);
    else if (!runtime.difficultyStatus.empty()) centered(runtime.difficultyStatus, layout.content.y + layout.content.h * 80 / 100, 1);
    renderMenuExit(runtime, ctx, false, menuExitRect(ctx));
    SDL_SetRenderScale(ctx.ren, 1.0f, 1.0f);
    SDL_SetRenderViewport(ctx.ren, nullptr);
    SDL_SetRenderLogicalPresentation(ctx.ren, savedW, savedH, savedPresentation);
}

std::string fitSheetLabel(std::string text,int width) {
    if(MeasureTextWidth(1,text)<=width)return text;
    const std::string ellipsis="...";
    while(!text.empty() && MeasureTextWidth(1,text+ellipsis)>width) {
        auto end=text.size()-1;
        while(end>0 && (static_cast<unsigned char>(text[end])&0xc0)==0x80)--end;
        text.resize(end);
    }
    return MeasureTextWidth(1,text+ellipsis)<=width?text+ellipsis:text;
}

void renderMenu(const SlimMenu& menu, SlimRuntime& runtime, const SlimMenuContext& ctx, int selected,
                const SlimMenuLayout::Layout& layout, const SDL_Rect& nativeTextDst) {
    SDL_SetRenderTarget(ctx.ren, ctx.gameTarget);
    SDL_SetRenderViewport(ctx.ren, nullptr);
    SDL_SetRenderClipRect(ctx.ren, nullptr);
    SDL_SetRenderScale(ctx.ren, 1.0f, 1.0f);
    bool backgroundDrawn = false;
    const bool transparent = UnifiedMenu::enabled();
    const bool parentDialog = menu.dialogWidth > 0 && runtime.dialogCaptured;
    if (parentDialog) {
        backgroundDrawn = transparent ? runtime.dialogBackdrop.drawOriginal(ctx.ren) : runtime.dialogBackdrop.draw(ctx.ren);
    } else if (runtime.backgroundLayer.visible() || ctx.renderTitleBackground) {
        const auto provider=ctx.backgroundMenus.find(runtime.backgroundLayer.name);
        const bool layered=runtime.backgroundLayer.visible() && provider!=ctx.backgroundMenus.end();
        const auto paintOrigin=[&]() {
            if (layered) provider->second(ctx.gameTarget);
            else if (ctx.renderTitleBackground) ctx.renderTitleBackground();
            SDL_SetRenderScale(ctx.ren,1,1);
            SDL_SetRenderViewport(ctx.ren,nullptr);
            SDL_SetRenderClipRect(ctx.ren,nullptr);
        };
        const Uint64 now = SDL_GetTicks();
        // Repaint the prepared passive menu (or plain scenery) at 10 Hz.
        // Never sample the foreground menu or retain a previous menu's layer.
        if (!runtime.titleBackdropAttempted || now - runtime.lastTitleBackdropTicks >= 100) {
            runtime.titleBackdropAttempted = true;
            runtime.lastTitleBackdropTicks = now;
            paintOrigin();
            runtime.titleBackdrop.capture(ctx.ren,ctx.gameTarget,
                transparent?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal,transparent||layered);
            backgroundDrawn = true;
        }
        // Keep the passive title legible even with the legacy Slim skin.
        if (layered || transparent) {
            if (!backgroundDrawn) backgroundDrawn=runtime.titleBackdrop.drawOriginal(ctx.ren);
        } else if (runtime.titleBackdrop.texture()) backgroundDrawn=runtime.titleBackdrop.draw(ctx.ren);
        if (!backgroundDrawn) { paintOrigin(); backgroundDrawn=true; }
    } else if (ctx.pausedGameplayBackdrop) {
        // The pause renderer captured this before drawing its own panel.
        backgroundDrawn = transparent ? ctx.pausedGameplayBackdrop->drawOriginal(ctx.ren) : ctx.pausedGameplayBackdrop->draw(ctx.ren);
    }
    if (!backgroundDrawn) {
        SDL_SetRenderDrawColor(ctx.ren, 20, 26, 34, 255);
        SDL_RenderClear(ctx.ren);
    }
    if (!transparent) {
        SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ctx.ren, 10, 14, 20, parentDialog ? 92 : 52);
        SDL_RenderFillRect(ctx.ren, static_cast<const SDL_FRect*>(nullptr));
        SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_NONE);
    }

    // Background text was drawn directly into the canvas so foreground
    // windows cover it. Only foreground text may be queued at native resolution.
    if (!runtime.difficultyPopupOpen)
        BeginNativeTextOverlay(ctx.ren,ctx.baseScreenW,ctx.baseScreenH,nativeTextDst);
    runtime.scrollY = SlimMenuLayout::clamped(layout,runtime.scrollY);
    const SDL_Rect panel=layout.panel;
    const ModalBackdrop* origin=parentDialog?&runtime.dialogBackdrop:
        (runtime.backgroundLayer.visible()||ctx.renderTitleBackground)?&runtime.titleBackdrop:ctx.pausedGameplayBackdrop;
    UnifiedMenu::ScopedSkin menuSkin(ctx.ren,origin);
    // Draw the window at scale 1, then scale only the controls and text.
    SDL_SetRenderClipRect(ctx.ren,&layout.window);
    drawTranslucentMenuPanel(runtime,ctx.ren,layout.window);
    SDL_SetRenderScale(ctx.ren,layout.scale,layout.scale);
    SDL_SetRenderClipRect(ctx.ren,&panel);
    // Capture only the scene and panel, before any text or controls. One
    // lightweight cache serves every scrolling/animated button at 10 Hz.
    const Uint64 now = SDL_GetTicks();
    const bool sheetMoving=menu.sheetPercent&&(runtime.sheetClosingAt || (runtime.sheetOpenedAt && now-runtime.sheetOpenedAt<QuickLaunch::slideMilliseconds));
    if (!transparent && !sheetMoving && (!runtime.buttonBackdropAttempted || (!parentDialog && (runtime.backgroundLayer.visible()||ctx.renderTitleBackground) && now - runtime.lastButtonBackdropTicks >= 100) ||
        !SDL_RectsEqual(&runtime.buttonBackdropPanel, &panel) || runtime.buttonBackdropScale != layout.scale)) {
        runtime.buttonBackdropAttempted = true;
        runtime.lastButtonBackdropTicks = now;
        runtime.buttonBackdropPanel = panel;
        runtime.buttonBackdropScale = layout.scale;
        runtime.buttonBackdrop.capture(ctx.ren,ctx.gameTarget,ModalBackdrop::Profile::SlimButtons);
    }

    UnifiedMenu::ScopedSkin controlSkin(ctx.ren,
        !transparent&&!sheetMoving&&runtime.buttonBackdrop.texture()?&runtime.buttonBackdrop:origin);
    if(menu.sheetPercent) {
        const SDL_FRect grip{panel.x+panel.w*.5f-26.f,panel.y+8.f,52.f,4.f};
        SDL_SetRenderDrawColor(ctx.ren,185,205,222,235);SDL_RenderFillRect(ctx.ren,&grip);
    }
    const std::string title = expandVars(menu.title, runtime, ctx);
    const bool characterPreview = (menu.name == "charactercreator" || menu.name == "characterpresets" ||
        menu.name == "characterattributes" || menu.name == "charactertextures" || menu.name == "characterhair" || menu.name == "characterpack") && ctx.characterAppearance && !Edition::lite;
    const int previewSpace = characterPreview ? 96 : 0;
    int titleScale = 4;
    const int titleWidth = std::max(1,panel.w - 40 - previewSpace);
    while (titleScale > 1 && MeasureTextWidth(titleScale, title) > titleWidth) --titleScale;
    { ScopedTextScale fitted(FitTextMultiplier(titleScale,title,titleWidth,48));
      DrawGameText(ctx.ren, panel.x + (panel.w - previewSpace - MeasureTextWidth(titleScale, title)) / 2, panel.y + 22, titleScale, title); }
    if(UnifiedMenu::enabled() && panel.w>56 && panel.h>75) {
        const SDL_FRect underline{float(panel.x+18),float(panel.y+64),float(panel.w-36-previewSpace),2};
        UnifiedMenu::rounded(ctx.ren,underline,1.f,UnifiedMenu::borderColor);
    }
    if (characterPreview) {
        const Uint64 ticks = SDL_GetTicksNS();
        const float time = (float)(ticks / 1000000000.0);
        const float dt = runtime.characterPreviewTicks ? (float)((ticks - runtime.characterPreviewTicks) / 1000000000.0) : 0.0f;
        runtime.characterPreviewTicks = ticks;
        const int scene = (int)std::fmod(time / 2.0f, 4.0f);
        const CharacterCreator::Pose poses[]{CharacterCreator::Pose::Idle, CharacterCreator::Pose::Run,
            CharacterCreator::Pose::Jump, CharacterCreator::Pose::Slide};
        const char* names[]{"IDLE", "RUN", "JUMP", "SLIDE"};
        const SDL_Rect card{panel.x + panel.w - 88, panel.y + 8, 72, 78};
        if (!transparent) {
            SDL_SetRenderDrawColor(ctx.ren, 25, 36, 50, 255);
            SDL_RenderFillRect(ctx.ren, &card);
        }
        SDL_FRect sprite{card.x + 21.0f, card.y + 5.0f, 30, 56};
        if (scene == 3) { sprite.y += 20; sprite.h -= 20; }
        const float jumpPhase = std::fmod(time, 2.0f) / 2.0f;
        const float previewVy = scene == 2 ? -700.0f + jumpPhase * 1400.0f : 0.0f;
        const auto hairScene = CharacterCreator::hairBodyCollisions(*ctx.characterAppearance, 1, scene == 3);
        runtime.characterParts.update(dt, scene == 1 || scene == 3 ? 500.0f * CharacterCreator::attributeMultiplier(ctx.characterAppearance->speed) : 0.0f,
            previewVy * CharacterCreator::attributeMultiplier(ctx.characterAppearance->jump), scene != 2, scene == 3, 1,
            CharacterCreator::attributeMultiplier(ctx.characterAppearance->springiness), &hairScene, ctx.characterAppearance);
        float mouseX = 0, mouseY = 0;
        const auto mouseButtons = SDL_GetMouseState(&mouseX, &mouseY);
        int winW = 0, winH = 0, gameX = 0, gameY = 0;
        SDL_GetWindowSize(ctx.win, &winW, &winH);
        const bool mouseActive = SDL_GetMouseFocus() == ctx.win &&
            (SDL_GetWindowFlags(ctx.win) & SDL_WINDOW_INPUT_FOCUS) && !runtime.difficultyPopupOpen &&
            windowToGamePoint((int)mouseX, (int)mouseY, winW, winH, ctx.baseScreenW, ctx.baseScreenH, gameX, gameY);
        runtime.hairMouse.update(runtime.characterParts, *ctx.characterAppearance, poses[scene], 1,
            {(gameX / layout.scale - sprite.x) * 16 / sprite.w, (gameY / layout.scale - sprite.y) * 28 / sprite.h},
            (mouseButtons & SDL_BUTTON_LMASK) != 0, mouseActive &&
                (runtime.hairMouse.dragging() || SlimMenuLayout::contains(card, gameX / layout.scale, gameY / layout.scale)));
        CharacterCreator::render(ctx.ren, *ctx.characterAppearance, sprite, poses[scene], time,
            1, 255, &runtime.characterParts);
        DrawGameText(ctx.ren, card.x + (card.w - MeasureTextWidth(1, names[scene])) / 2,
            card.y + 64, 1, names[scene]);
    } else {
        runtime.characterPreviewTicks = 0;
        runtime.hairMouse.release(runtime.characterParts);
        runtime.characterParts = CharacterCreator::PartPhysics{};
    }
    if (!runtime.waitingBind.empty() || !runtime.pendingGets.empty() ||
        runtime.onlineLevelsRequest.valid() || runtime.accountRoleRequest.valid()) {
        const std::string status = runtime.waitingBind.empty()
            ? "Loading" + std::string((SDL_GetTicks() / 250) % 4, '.')
            : "Press a key for " + runtime.waitingBind;
        DrawGameText(ctx.ren, panel.x + (panel.w - MeasureTextWidth(1, status)) / 2, panel.y + 70, 1, status);
    }

    SDL_SetRenderClipRect(ctx.ren, &layout.body);
    int buttonIndex = 0;
    for (size_t index = 0; index < menu.items.size(); ++index) {
        const auto& item = menu.items[index];
        const std::string label = item.command == "literal_log" ? item.label : expandVars(item.label, runtime, ctx);
        SDL_Rect r = SlimMenuLayout::itemRect(layout, index, runtime.scrollY);
        const bool isSelected = item.interactive() && buttonIndex++ == selected;
        const auto& clip = layout.clips[index];
        SDL_SetRenderClipRect(ctx.ren, &clip);
        if (r.y + r.h <= clip.y || r.y >= clip.y + clip.h) continue;
        if(item.type==MenuItem::Type::Image) {
            MenuImage::draw(ctx.ren,item.image,Edition::lite,r,runtime.images,
                [&](const std::string& name,SDL_Texture*& texture)->const Frame* {
                    const auto found=runtime.menuFrames.find(name);
                    texture=runtime.menuTexture;
                    return found==runtime.menuFrames.end()?nullptr:&found->second;
                });
            continue;
        }
        if (item.type == MenuItem::Type::Text) {
            if (item.command == "updater_progress") {
                DrawGameText(ctx.ren, r.x + (r.w - MeasureTextWidth(2, label)) / 2, r.y, 2, label);
                const SDL_Rect track{r.x, r.y + 28, r.w, 12};
                if(UnifiedMenu::enabled()) UnifiedMenu::sliderTrack(ctx.ren,UnifiedMenu::rect(track),runtime.updater.percent/100.f);
                else {
                    SDL_SetRenderDrawColor(ctx.ren, 35, 48, 62, 255);
                    SDL_RenderFillRect(ctx.ren, &track);
                    const SDL_Rect fill{track.x, track.y, track.w * runtime.updater.percent / 100, track.h};
                    SDL_SetRenderDrawColor(ctx.ren, 110, 200, 245, 255);
                    SDL_RenderFillRect(ctx.ren, &fill);
                }
                continue;
            }
            if (item.command == "difficulty_badge") {
                if (!drawDifficultyBadge(runtime, ctx.ren, r, label)) {
                    const std::string fallback = "Difficulty: " + runtime.vars["detail_difficulty"];
                    DrawGameText(ctx.ren, r.x + (r.w - MeasureTextWidth(2, fallback)) / 2,
                        r.y + (r.h - 20) / 2, 2, fallback);
                }
                continue;
            }
            const auto visibleLabel=menu.sheetPercent?fitSheetLabel(label,r.w):label;
            const int textScale = 2;
            ScopedTextScale fitted(FitTextMultiplier(textScale,visibleLabel,r.w,r.h));
            DrawGameText(ctx.ren, r.x + SlimMenuLayout::offset(r.w - MeasureTextWidth(textScale, visibleLabel), item.labelHorizontal),
                     r.y + SlimMenuLayout::offset(r.h - MeasureTextHeight(textScale), item.labelVertical), textScale, visibleLabel);
            continue;
        }
        if (item.type != MenuItem::Type::Slider) r = runtime.buttonAnimations.drawRect((int)index, r, isSelected, ctx.win,
            ctx.baseScreenW, ctx.baseScreenH, layout.scale, !runtime.difficultyPopupOpen &&
            !(item.command == "updater" && !runtime.updater.canAct()));
        if (item.type == MenuItem::Type::Slider) {
            const int* volume = audioSliderValue(item, runtime, ctx);
            const int value = volume ? std::clamp(*volume, 0, 128) : 0;
            const auto qualityControl = AudioQuality::control(item.command);
            const std::string sliderLabel = label + ": " + (AudioQuality::supported(qualityControl)
                ? AudioQuality::label(qualityControl, value)
                : std::to_string((int)std::lround(value * 100.0f / 128.0f)) + "%");
            const int textScale = MeasureTextWidth(2, sliderLabel) <= r.w - 16 ? 2 : 1;
            if(UnifiedMenu::enabled()) {
                UnifiedMenu::button(ctx.ren,r,isSelected,false,255,false);
                UnifiedMenu::label(ctx.ren,SDL_Rect{r.x+4,r.y+4,r.w-8,std::max(1,r.h-36)},
                    UnifiedMenu::forAction(item.command,item.arg),sliderLabel,textScale);
            } else DrawGameText(ctx.ren, r.x + (r.w - MeasureTextWidth(textScale, sliderLabel)) / 2, r.y + 8, textScale, sliderLabel);
            const SDL_Rect track = audioSliderTrack(r);
            if(!UnifiedMenu::enabled()) {
                SDL_SetRenderDrawColor(ctx.ren, 24, 35, 48, 255);
                if (!drawSliderTexture(ctx.ren, runtime.sliderTextures[0], track)) SDL_RenderFillRect(ctx.ren, &track);
            }
            auto& motion=runtime.sliderMotion[menu.name+":"+item.command+":"+std::to_string(index)];
            const auto now=SDL_GetTicksNS();
            const float target=value/128.0f;
            if(!motion.ticks || now-motion.ticks>250000000) motion.value=target;
            else {
                const float dt=std::min(0.1f,(now-motion.ticks)/1000000000.0f);
                motion.value+=(target-motion.value)*(1.0f-std::exp(-28.0f*dt));
            }
            if(std::fabs(motion.value-target)<0.0001f)motion.value=target;
            motion.ticks=now;
            const float filled=track.w*motion.value;
            const SDL_FRect fill{(float)track.x,(float)track.y,filled,(float)track.h};
            SDL_SetRenderDrawColor(ctx.ren, 110, 200, 245, 255);
            if(UnifiedMenu::enabled()) UnifiedMenu::sliderTrack(ctx.ren,UnifiedMenu::rect(track),motion.value);
            else if (filled > 0 && !DrawSliderTextureF(ctx.ren, runtime.sliderTextures[1], fill)) SDL_RenderFillRect(ctx.ren, &fill);
            const int rounded=(int)std::lround(filled);
            const SDL_Rect baseThumb{track.x + rounded - 10, track.y - 8, 20, 28};
            const SDL_Rect thumb = runtime.buttonAnimations.drawRect((int)index, baseThumb, isSelected, ctx.win,
                ctx.baseScreenW, ctx.baseScreenH, layout.scale, !runtime.difficultyPopupOpen);
            SDL_SetRenderDrawColor(ctx.ren, isSelected ? 255 : 210, isSelected ? 255 : 230, 255, 255);
            if (runtime.sliderTextures[2]) SDL_SetTextureColorMod(runtime.sliderTextures[2], isSelected ? 255 : 210, isSelected ? 255 : 210, isSelected ? 255 : 210);
            const SDL_FRect smoothThumb{thumb.x+filled-rounded,(float)thumb.y,(float)thumb.w,(float)thumb.h};
            if(UnifiedMenu::enabled()) UnifiedMenu::sliderThumb(ctx.ren,smoothThumb,isSelected);
            else if (!DrawSliderTextureF(ctx.ren, runtime.sliderTextures[2], smoothThumb)) SDL_RenderFillRect(ctx.ren, &smoothThumb);
            continue;
        }
        if(UnifiedMenu::enabled() && item.command!="mod_toggle") {
            auto glyph=UnifiedMenu::forAction(item.command,item.arg,label);
            if (item.command=="toggle") {
                const auto value=boolSettingValue(normalizeVarName(expandVars(item.arg,runtime,ctx)),ctx);
                if(value=="ON") glyph=UnifiedMenu::Icon::ToggleOn;
            } else if(item.command=="toggle_feature_experiments") {
                if(runtime.vars["feature_experiments_next"]=="ENABLED")glyph=UnifiedMenu::Icon::ToggleOn;
            }
            const bool disabled=item.command=="updater"&&!runtime.updater.canAct();
            UnifiedMenu::button(ctx.ren,r,isSelected,UnifiedMenu::destructive(glyph),255,disabled);
            UnifiedMenu::label(ctx.ren,r,glyph,label,2,255,item.labelHorizontal==SlimMenuLayout::Align::Start,disabled);
            continue;
        }
        if (!UnifiedMenu::enabled() && runtime.menuTexture) {
            const Uint8 brightness = isSelected ? 255 : 205;
            SDL_SetTextureColorMod(runtime.menuTexture, brightness, brightness, brightness);
        }
        if(UnifiedMenu::enabled()) UnifiedMenu::button(ctx.ren,r,isSelected,false,255,false);
        else drawFrostedMenuButton(runtime, ctx.ren, r,
            isSelected ? SDL_Color{96,116,134,255} : SDL_Color{54,74,92,255}, sheetMoving?nullptr:&runtime.buttonBackdrop);
        if (runtime.menuTexture) SDL_SetTextureColorMod(runtime.menuTexture, 255, 255, 255);
        SDL_SetRenderDrawColor(ctx.ren, isSelected ? 220 : 160, isSelected ? 232 : 184, isSelected ? 242 : 204, 255);
        if(!UnifiedMenu::enabled()) SDL_RenderRect(ctx.ren, &r);
        const int iconSize = std::max(12, std::min(36, r.h - 6));
        const SDL_Rect icon{r.x + r.w - iconSize - 8, r.y + (r.h - iconSize) / 2, iconSize, iconSize};
        bool hasIcon = false;
        if (item.command == "mod_toggle") {
            SDL_Rect artwork{r.x + 8, r.y + (r.h - iconSize) / 2, iconSize, iconSize};
            SDL_Texture* texture = nullptr;
            if (!item.iconPath.empty()) {
                auto found = runtime.modIcons.find(item.iconPath);
                if (found == runtime.modIcons.end()) {
                    SDL_Surface* surface = IMG_Load(item.iconPath.c_str());
                    if (surface && surface->w <= 1024 && surface->h <= 1024) texture = SDL_CreateTextureFromSurface(ctx.ren, surface);
                    if (surface) SDL_DestroySurface(surface);
                    runtime.modIcons[item.iconPath] = texture;
                } else texture = found->second;
            }
            if (texture) {
                float width = 0, height = 0; SDL_GetTextureSize(texture, &width, &height);
                if (width > 0 && height > 0) {
                    const float fit = std::min(artwork.w / width, artwork.h / height);
                    SDL_FRect dst{artwork.x + (artwork.w - width * fit) / 2, artwork.y + (artwork.h - height * fit) / 2, width * fit, height * fit};
                    SDL_RenderTexture(ctx.ren, texture, nullptr, &dst);
                }
            } else {
                SDL_SetRenderDrawColor(ctx.ren, 75, 140, 175, 255); SDL_RenderFillRect(ctx.ren, &artwork);
                DrawGameText(ctx.ren, artwork.x + 4, artwork.y + 4, 2, "M");
            }
            hasIcon = true;
        } else if (item.command == "toggle") {
            const std::string value = boolSettingValue(normalizeVarName(expandVars(item.arg, runtime, ctx)), ctx);
            if (!value.empty()) {
                hasIcon = drawMenuSprite(runtime, ctx.ren, value == "ON" ? "checkbox_active" : "checkbox_disabled", icon);
            }
        } else if (item.command == "back" || item.command == "quit" || label == "Back") {
            hasIcon = drawMenuSprite(runtime, ctx.ren, "close-window", icon);
        }
        const int labelWidth = std::max(1, r.w - (hasIcon ? 2 * (iconSize + 16) : 16));
        const auto visibleLabel=menu.sheetPercent?fitSheetLabel(label,labelWidth):label;
        const int labelScale = 2;
        ScopedTextScale fitted(FitTextMultiplier(labelScale,visibleLabel,labelWidth,r.h-8));
        const int textInset = hasIcon ? iconSize + 16 : 8;
        DrawGameText(ctx.ren, r.x + textInset + SlimMenuLayout::offset(labelWidth - MeasureTextWidth(labelScale, visibleLabel), item.labelHorizontal),
                 r.y + 4 + SlimMenuLayout::offset(r.h - 8 - MeasureTextHeight(labelScale), item.labelVertical), labelScale, visibleLabel);
        if (item.command == "updater" && !runtime.updater.canAct()) {
            SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ctx.ren, 0, 0, 0, 130);
            SDL_RenderFillRect(ctx.ren, &r);
            SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_NONE);
        }
    }
    SDL_SetRenderClipRect(ctx.ren, &panel);
    for(int col=0;col<3;++col) if(layout.columnLimits[col]>0 && layout.tracks[col].w>0) {
        const SDL_Rect track=layout.tracks[col];
        const SDL_Rect thumb=SlimMenuLayout::scrollThumb(layout,col,runtime.scrollY[col]);
        if(UnifiedMenu::enabled()) {
            UnifiedMenu::scrollbar(ctx.ren,track,thumb);
        } else {
            SDL_SetRenderDrawColor(ctx.ren, 45, 45, 45, 255);
            SDL_RenderFillRect(ctx.ren, &track);
            SDL_SetRenderDrawColor(ctx.ren, 220, 220, 220, 255);
            SDL_RenderFillRect(ctx.ren, &thumb);
        }
    }
    SDL_SetRenderClipRect(ctx.ren, nullptr);
    SDL_SetRenderScale(ctx.ren, 1.0f, 1.0f);
    // The exit control stays in the screen corner, outside scrolling content.
    if(!(AndroidRetirement::gateLocked(menu.name)))renderMenuExit(runtime,ctx,selected==buttonIndex,menu.sheetPercent?sheetExitRect(layout):menuExitRect(ctx));
}

void presentMenuFrame(const SlimMenu& menu, SlimRuntime& runtime, const SlimMenuContext& ctx, int selected,
                      const SlimMenuLayout::Layout* prepared = nullptr) {
    const auto computed = prepared ? SlimMenuLayout::Layout{} : layoutFor(menu, runtime, ctx);
    int outputW = 0, outputH = 0;
    SDL_GetRenderOutputSize(ctx.ren, &outputW, &outputH);
    const SDL_Rect dst = computePresentRect(outputW, outputH, ctx.baseScreenW, ctx.baseScreenH);
    CancelNativeTextOverlay(ctx.ren);
    renderMenu(menu, runtime, ctx, UiHoverInput::allowsKeyboardSelection()?selected:-1,
        prepared ? *prepared : computed,dst);
    runtime.hasRenderedMenu = true;
    // Scripted menus have only a render rate. Sample actual presented frames,
    // not the simulation cap or the animation update rate.
    const Uint64 fpsNow = SDL_GetTicks();
    if (!runtime.fpsSampleTicks) runtime.fpsSampleTicks = fpsNow;
    ++runtime.fpsSampleFrames;
    if (fpsNow-runtime.fpsSampleTicks >= 250) {
        runtime.menuFps = double(runtime.fpsSampleFrames)*1000.0/double(fpsNow-runtime.fpsSampleTicks);
        runtime.fpsSampleFrames=0;
        runtime.fpsSampleTicks=fpsNow;
    }
    if (ctx.defaultShowFpsCounter && *ctx.defaultShowFpsCounter && !runtime.difficultyPopupOpen) {
        const int w=ctx.baseScreenW,h=ctx.baseScreenH;
        const auto prefs=UiScale::preferences;
        const int edge=UiScale::safePadding(w,h,20+UiScale::clampEdgePadding(prefs.edge));
        const int width=std::max(0,(w-2*edge)/4);
        const auto& activeLayout=prepared?*prepared:computed;
        // A slide-up sheet reserves the space underneath the overlay.
        const int bottom=menu.sheetPercent?std::min(h-edge,activeLayout.window.y-8):h-edge;
        const auto card=FpsCounter::layout({w-edge-width,edge,width,std::max(0,bottom-edge)},
            UiScale::menuScreenMultiplier(w,h)*UiScale::multiplier(prefs.percent),prefs.menu,1);
        FpsCounter::draw(ctx.ren,card,FpsCounter::Mode::Render,0,runtime.menuFps,false);
    }
    if (runtime.difficultyPopupOpen) {
        if (runtime.difficultyBackdrop.capture(ctx.ren,ctx.gameTarget,UnifiedMenu::enabled()?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal) && !UnifiedMenu::enabled()) runtime.difficultyBackdrop.draw(ctx.ren);
    } else runtime.difficultyBackdrop.reset();
    if (ctx.drawNotifications) ctx.drawNotifications(ctx.baseScreenW, ctx.baseScreenH);
    SDL_SetRenderTarget(ctx.ren, nullptr);
    SDL_SetRenderViewport(ctx.ren, nullptr);
    SDL_SetRenderClipRect(ctx.ren, nullptr);
    SDL_SetRenderScale(ctx.ren, 1.0f, 1.0f);
    SDL_SetRenderDrawColor(ctx.ren, 0, 0, 0, 255);
    SDL_RenderClear(ctx.ren);
    SDL_RenderTexture(ctx.ren, ctx.gameTarget, static_cast<const SDL_Rect*>(nullptr), &dst);
    FlushNativeTextOverlay(ctx.ren);
    if (runtime.difficultyPopupOpen) renderDifficultyPopup(runtime, ctx);
    AudioSystem::pumpEventSfx();
    SDL_RenderPresent(ctx.ren); IosAppSleep::framePresented();
}

MenuItem* buttonAt(SlimMenu& menu, int selected) {
    int buttonIndex = 0;
    for (auto& item : menu.items) {
        if (!item.interactive()) continue;
        if (buttonIndex == selected) return &item;
        ++buttonIndex;
    }
    return nullptr;
}

int buttonCount(const SlimMenu& menu) {
    int count = 0;
    for (const auto& item : menu.items) if (item.interactive()) ++count;
    return count;
}

bool toggleBool(const std::string& name, SlimMenuContext& ctx) {
    const std::string var = normalizeVarName(name);
    if (!Edition::commandAllowed("toggle", var) || !ExperimentPolicy::commandAllowed(PLATFORMER_CLIENT_VERSION, "toggle", var)) return false;
    if(var=="controllers_enabled") {
        InputSystem::setEnabled(!InputSystem::enabled());
        if(ctx.saveClientSettings)ctx.saveClientSettings();
        return true;
    }
    bool* target = boolSettingPtr(var, ctx);
    if (!target) return false;
    const bool next = !*target;
    if (var == "fullscreen" && ctx.applyFullscreen) {
        if (!ctx.applyFullscreen(next)) return false;
    }
    *target = next;
    if ((var == "game_log_enabled" || var == "save_logcat_to_file") && ctx.applyLoggingSettings) ctx.applyLoggingSettings();
    if (var == "vsync_enabled" && ctx.applyRenderVsync) ctx.applyRenderVsync();
    if (var == "native_text_resolution_enabled") SetNativeTextResolutionEnabled(*target);
    if (var == "simplified_graphics") ClearTextRendererCache(ctx.ren);
    if (var == "menu_music_enabled" && ctx.applyMenuMusicToggle) ctx.applyMenuMusicToggle();
    if ((var == "mute_all_audio" || var == "menu_music_enabled") && ctx.applyAudioVolumes) ctx.applyAudioVolumes();
    if (ctx.saveClientSettings) ctx.saveClientSettings();
    return true;
}

bool adjustInt(const std::string& name, int delta, SlimMenuContext& ctx) {
    int* target = nullptr;
    const std::string var = normalizeVarName(name);
    if (var == "music_volume") target = ctx.musicVolume;
    if (var == "sfx_volume") target = ctx.sfxVolume;
    if (var == "ui_scale_percent") {
        if (!UiScale::kUserScalingEnabled) return false;
        target = ctx.uiScalePercent;
    }
    if (var == "ui_edge_padding") target = ctx.uiEdgePadding;
    if (var == "ui_menu_padding") target = ctx.uiMenuPadding;
    if (var == "level_list_page_size") target = ctx.levelListPageSize;
    if (var == "gameplay_fps_cap") target = ctx.gameplayFpsCap;
    if (var == "render_fps_cap") target = ctx.renderFpsCap;
    if (!target) return false;
    if (var == "gameplay_fps_cap" || var == "render_fps_cap") {
        *target=FrameRateCaps::step(*target,delta);
    } else if (var == "ui_scale_percent") {
        *target = UiScale::stepPercent(*target, delta > 0 ? 1 : -1);

        if (ctx.updateDynamicResolution) ctx.updateDynamicResolution();
    } else if (var == "level_list_page_size") {
        *target = LevelListPagination::step(*target, delta);
    } else if (var == "ui_menu_padding") {
        *target = UiScale::stepMenuPadding(*target, delta > 0 ? 1 : -1);
    } else if (var == "ui_edge_padding") {
        *target = UiScale::stepEdgePadding(*target, delta > 0 ? 1 : -1);
    } else {
        *target = std::clamp(*target + delta, 0, 128);
        if (ctx.applyAudioVolumes) ctx.applyAudioVolumes();
    }
    UiScale::preferences = {ctx.uiScalePercent?*ctx.uiScalePercent:100,ctx.uiEdgePadding?*ctx.uiEdgePadding:0,ctx.uiMenuPadding?*ctx.uiMenuPadding:0};
    if (ctx.saveClientSettings) ctx.saveClientSettings();
    return true;
}

// Volume changes are live; advanced quality changes are staged until Apply.
void changeSlider(MenuItem& item, SlimRuntime& runtime, SlimMenuContext& ctx, int value, bool step = false) {
    const auto control = AudioQuality::control(item.command);
    if (AudioQuality::supported(control) && runtime.audioQualityMenuOpen) {
        runtime.audioQualityDraft.change(control, value, step);
        return;
    }
    if (auto* volume = audioSliderValue(item, runtime, ctx))
        adjustInt(item.command, step ? value : value - *volume, ctx);
}

void stopAccountInput(SlimRuntime& runtime) {
    if (runtime.accountInputWindow) SDL_StopTextInput(runtime.accountInputWindow);
    runtime.accountInputWindow = nullptr;
    runtime.accountForm.editing = AccountMenu::Field::None;
    runtime.accountComposing = false;
}

void startAccountInput(SlimRuntime& runtime, const SlimMenuContext& ctx, AccountMenu::Field field) {
    stopAccountInput(runtime);
    runtime.accountForm.editing = field;
    runtime.accountForm.active().cursor = runtime.accountForm.active().value.size();
    runtime.accountForm.active().selected = false;
    if (!ctx.win) return;
    const auto props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, field == AccountMenu::Field::Password ?
        SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_TEXT_EMAIL);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
    if (SDL_StartTextInputWithProperties(ctx.win, props)) runtime.accountInputWindow = ctx.win;
    SDL_DestroyProperties(props);
}

SlimMenuExit execute(MenuItem& item, SlimRuntime& runtime, SlimMenuContext& ctx, std::string& currentMenu) {
    if (item.type == MenuItem::Type::Slider || item.type == MenuItem::Type::Image) return SlimMenuExit::Continue;
    const std::string arg = expandVars(item.arg, runtime, ctx);
    const std::string command = MenuScript::isExitAction(item.command,arg) ? "exit" : item.command;
    if(AndroidRetirement::ended() && currentMenu=="androidended" && command!="quit")return SlimMenuExit::Continue;
    if(AndroidRetirement::gateLocked(currentMenu) &&
        command!="android_retirement_continue" && command!="quit")return SlimMenuExit::Continue;
    if(!AndroidRetirement::commandAllowed(command,arg))return SlimMenuExit::Continue;
    if (!Edition::commandAllowed(command, arg) || !ExperimentPolicy::commandAllowed(PLATFORMER_CLIENT_VERSION, command, arg)) return SlimMenuExit::Continue;
    if(command=="controller_next" || command=="controller_rescan" || command=="controller_toggle_device") {
        if(currentMenu!="settingscontrollers" && currentMenu!="settingscontrollerdiagnostics")
            return SlimMenuExit::Continue;
        if(command=="controller_next")InputSystem::nextDevice();
        else if(command=="controller_rescan")InputSystem::rescan();
        else if(currentMenu=="settingscontrollers")InputSystem::toggleSelectedDevice();
        return SlimMenuExit::Continue;
    }
    if (command == "apply_audio_quality" || command == "reset_audio_quality") {
        if (currentMenu != "settingsaudioadvanced" || !ctx.audioQuality || !ctx.applyAudioQuality)
            return SlimMenuExit::Continue;
        if (command == "reset_audio_quality") {
            runtime.audioQualityDraft.reset(AudioQuality::Settings{});
            runtime.audioQualityStatus = "Defaults selected. Press Apply to reload audio.";
        } else {
            runtime.audioQualityStatus = ctx.applyAudioQuality(runtime.audioQualityDraft.requested());
            runtime.audioQualityDraft.reset(*ctx.audioQuality);
        }
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "graphics_select" || command == "graphics_restart") {
        if (currentMenu != "settingsgraphics" || !ctx.graphics) return SlimMenuExit::Continue;
        if (command == "graphics_select" && ctx.graphics->select(arg))
            runtime.vars["__reload_menu"] = "1";
        if (command == "graphics_restart" && ctx.restartGame && ctx.graphics->apply()) ctx.restartGame();
        return SlimMenuExit::Continue;
    }
    if(command=="toggle_feature_experiments" || command=="override_feature_experiment") {
        if(currentMenu!="settingsexperiments") return SlimMenuExit::Continue;
        bool saved=false;
        if(command=="toggle_feature_experiments") {
            saved=FeatureExperiments::setDisabledForNextLaunch(!FeatureExperiments::disabledNextLaunch());
        } else {
            // Accept only canonical IDs from the registered menu rows.
            for(const auto& feature:FeatureExperiments::registeredFeatures)
                if(arg==std::to_string(feature.id)) {
                    saved=FeatureExperiments::cycleOverrideForNextLaunch(feature.id);
                    break;
                }
        }
        if(saved) runtime.vars["__reload_menu"]="1";
        else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"A/B Experiments",
            "The experiment settings could not be saved.",ctx.win);
        return SlimMenuExit::Continue;
    }
    if(command=="reroll_feature_experiments") {
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
            {0, 1, "Reroll"}
        };
        SDL_MessageBoxData dialog{};
        dialog.flags=SDL_MESSAGEBOX_INFORMATION;
        dialog.window=ctx.win;
        dialog.title="Reroll A/B testing IDs?";
        dialog.message="New random experiment numbers will be used next time you launch the game. Your saved games, login, and update channel will not change.";
        dialog.numbuttons=2;
        dialog.buttons=buttons;
        int choice=0;
        if(!SDL_ShowMessageBox(&dialog,&choice) || choice!=1) return SlimMenuExit::Continue;
        if(FeatureExperiments::rerollForNextLaunch()) {
            runtime.vars["__reload_menu"]="1";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"A/B testing IDs rerolled",
                "Check the experiment list for the upcoming assignments. Restart the game to apply them.",ctx.win);
        } else {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Could not reroll A/B testing IDs",
                "The experiment settings could not be saved. Your existing assignments have not been changed.",ctx.win);
        }
        return SlimMenuExit::Continue;
    }
    if(command=="local_server_mode" || command=="local_server_address" || command=="local_server_share" || command=="local_server_unshare") {
        auto prefs=GetLocalServerPreferences();
        if(command=="local_server_address") {
            const auto address=PromptLocalServerAddressForMenu(ctx.win,ctx.ren,prefs.url,ctx.gameTarget);
            if(address.empty()) return SlimMenuExit::Continue;
            const auto normalized=LocalServer::normalize(address);
            if(normalized.empty()) {
                runtime.vars["local_server_status"]="Use a private IPv4 address, e.g. 192.168.1.50:8080.";
                runtime.vars["__reload_menu"]="1";
                return SlimMenuExit::Continue;
            }
            prefs.url=normalized;
        } else if(command=="local_server_share") {
            if(!prefs.enabled||!prefs.integrated)return SlimMenuExit::Continue;
            const auto address=PromptLocalServerAddressForMenu(ctx.win,ctx.ren,
                prefs.lanUrl,ctx.gameTarget);
            if(address.empty())return SlimMenuExit::Continue;
            const auto normalized=LocalServer::normalizeLan(address);
            if(normalized.empty()){
                runtime.vars["local_server_status"]="Enter this device's private IPv4 address and port (HTTP).";
                runtime.vars["__reload_menu"]="1";
                return SlimMenuExit::Continue;
            }
            prefs.lanUrl=normalized;
        } else if(command=="local_server_unshare") {
            prefs.lanUrl.clear();
        } else if(arg=="local" || arg=="public" || arg=="integrated") {
            prefs.enabled=arg!="public";
            prefs.integrated=arg=="integrated";
        } else return SlimMenuExit::Continue;
        if(SaveLocalServerPreferences(prefs)) {
            runtime.vars["local_server_status"]=prefs.enabled?(prefs.integrated?"Integrated mode saved.":"LAN guest mode saved."):"Public server restored.";
            runtime.vars["online_level_query"].clear();
            runtime.vars["online_level_author"].clear();
            runtime.vars["online_level_filter"]="all";
            runtime.vars["online_level_page"]="0";
            runtime.vars["detail_path"].clear();
            runtime.vars.erase("__account_is_mod");
            runtime.onlineLevelsKey.clear();
            runtime.onlineLevelsRequest={};
            runtime.onlineCatalog.reset();
            runtime.onlineLevels.clear();
            runtime.onlineMatchesValid=false;
            runtime.quickHighlights.clear();
            invalidateOnlineCatalog(runtime,ctx);
        } else runtime.vars["local_server_status"]="Could not save server settings.";
        runtime.vars["__reload_menu"]="1";
        return SlimMenuExit::Continue;
    }
    if(localServerEnabled(ctx) && (command.rfind("account_",0)==0 || command=="server_update" ||
        command=="vote_online_level" || command=="rate_online_level")) return SlimMenuExit::Continue;
    if (command.rfind("mod_", 0) == 0 && ctx.mods) {
        if (command == "mod_action") {
            ctx.mods->menuAction(currentMenu, arg); runtime.vars["__reload_menu"] = "1";
        }
        if (command == "mod_restart" && ctx.restartGame) ctx.restartGame();
        if (command == "mod_toggle") ctx.mods->toggle(arg, runtime.vars["mod_status"]);
        if (command == "mod_scan") { ctx.mods->rescan(); runtime.vars["mod_status"] = "Scan complete. Restart to load newly installed mods."; }
        if (command == "mod_path") runtime.vars["mod_status"] = SDL_SetClipboardText(ctx.mods->folder().c_str()) ? "Mods folder path copied." : "Could not copy folder path.";
        if (command == "mod_folder") {
            const auto path = std::filesystem::u8path(ctx.mods->folder()).generic_u8string();
            std::string url = "file://";
#ifdef _WIN32
            url += "/";
#endif
            const char* hex = "0123456789ABCDEF";
            for (unsigned char c : path) {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~') url += (char)c;
                else { url += '%'; url += hex[c >> 4]; url += hex[c & 15]; }
            }
            runtime.vars["mod_status"] = SDL_OpenURL(url.c_str()) ? "Opened mods folder." : "Mods folder: " + ctx.mods->folder();
        }
#ifdef __ANDROID__
        if (command == "mod_import") {
            auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
            jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
            if (env && activity) {
                jclass type = env->GetObjectClass(activity);
                jmethodID method = env->GetMethodID(type, "importNativeMod", "(Ljava/lang/String;)V");
                jstring root = env->NewStringUTF(ctx.mods->folder().c_str());
                if (method) env->CallVoidMethod(activity, method, root);
                env->DeleteLocalRef(root);
                if (env->ExceptionCheck()) { env->ExceptionClear(); runtime.vars["mod_status"] = "Could not open mod importer."; }
                else runtime.vars["mod_status"] = "Choose a ZIP, then scan for installed mods.";
                env->DeleteLocalRef(type); env->DeleteLocalRef(activity);
            }
        }
#endif
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "copy") {
        runtime.vars["clipboard_status"] = SDL_SetClipboardText(arg.c_str())
            ? "Copied to clipboard." : "Could not copy to clipboard. Please try again.";
        return SlimMenuExit::Continue;
    }
    if (command == "account_edit") {
        if (arg == "email" || arg == "password")
            startAccountInput(runtime, ctx, arg == "password" ? AccountMenu::Field::Password : AccountMenu::Field::Email);
        return SlimMenuExit::Continue;
    }
    if (command == "account_login") {
        stopAccountInput(runtime);
        std::string error;
        const bool success = runtime.accountForm.submit(ctx.signIn, error);
        runtime.vars["account_action_status"] = success ? "Signed in as " +
            (ctx.levelServerAccountUsername ? *ctx.levelServerAccountUsername : std::string("your account")) : error;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "account_open" || command == "account_logout" || command == "account_repair" || command == "back" || command == "exit" || command == "quit" || command == "menu" || command == "popup")
        stopAccountInput(runtime);
    if (command == "update_channel") {
        if(ctx.selectUpdateChannel && !readUpdaterState(ctx).busy()) {
            runtime.updaterNotice = ctx.selectUpdateChannel(arg) ? "Channel saved. Check for updates to load it." :
                "Could not change the update channel.";
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "updater") {
        const auto state = readUpdaterState(ctx);
        if (state.canAct()) {
            runtime.updaterNotice = ctx.launchUpdater() ? "" : "Could not start the updater. See the status details above.";
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "character_examples" || command == "character_pack_select") {
        if (ctx.characterAppearance && !Edition::lite) {
            if (command == "character_examples") {
                if (CharacterCreator::readSpritePack(ResolveAssetPath("assets/characters/timetravel_examples/sprites.json"), runtime.importedCharacters, IMG_Load))
                    currentMenu = "characterpack";
                else runtime.vars["character_file_status"] = "Could not load the bundled example characters.";
            } else {
                const int index = std::atoi(arg.c_str());
                if (index >= 0 && index < (int)runtime.importedCharacters.size()) {
                    *ctx.characterAppearance = runtime.importedCharacters[index];
                    runtime.hairMouse.release(runtime.characterParts);
                    runtime.characterParts = CharacterCreator::PartPhysics{};
                    if (ctx.saveClientSettings) ctx.saveClientSettings();
                    runtime.vars["character_file_status"] = "Sprite character imported and saved.";
                    currentMenu = "charactercreator";
                }
            }
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "character_file") {
        if (ctx.characterAppearance && !Edition::lite &&
            !runtime.characterFileDialog && (arg == "import" || arg == "export")) {
            auto request = std::make_shared<CharacterFileDialog>();
            request->operation = arg == "export" ? CharacterFileDialog::Operation::CharacterExport :
                CharacterFileDialog::Operation::CharacterImport;
            request->exportSnapshot = *ctx.characterAppearance;
            runtime.characterFileDialog = request;
            static const SDL_DialogFileFilter filters[]{{"DF Character", "dfcharacter;json"}};
            auto* userdata = new std::shared_ptr<CharacterFileDialog>(request);
            if (arg == "export") {
                SDL_ShowSaveFileDialog(characterFileChosen, userdata, ctx.win, filters, 1, "character.dfcharacter");
            } else SDL_ShowOpenFileDialog(characterFileChosen, userdata, ctx.win, filters, 1, nullptr, false);
            runtime.vars["character_file_status"] = arg == "export" ? "Choose where to export your character." : "Choose a character file to import.";
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "character_import") {
        const int part = CharacterCreator::partIndex(arg);
        const bool hair = arg == "custom_hair";
        if ((part >= 0 || hair) && ctx.characterAppearance && !Edition::lite &&
            !runtime.characterFileDialog) {
            runtime.characterFileDialog = std::make_shared<CharacterFileDialog>();
            runtime.characterFileDialog->part = part;
            if (hair) runtime.characterFileDialog->operation = CharacterFileDialog::Operation::HairImport;
            static const SDL_DialogFileFilter filters[]{{"Images", "png;jpg;jpeg;bmp;webp"}};
            SDL_ShowOpenFileDialog(characterFileChosen,
                new std::shared_ptr<CharacterFileDialog>(runtime.characterFileDialog), ctx.win, filters, 1, nullptr, false);
            runtime.vars["character_texture_status"] = "Choose an image in the file picker.";
            if (hair) runtime.vars["character_file_status"] = "Choose transparent hair art. It becomes a 16x16 head layer.";
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "character") {
        if (ctx.characterAppearance && !Edition::lite &&
            CharacterCreator::change(*ctx.characterAppearance, arg)) {
            if (ctx.saveClientSettings) ctx.saveClientSettings();
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if(command=="android_retirement_continue"){
        if(AndroidRetirement::active()){
            if(ctx.levelSelectEnabled)*ctx.levelSelectEnabled=false;
            AndroidRetirement::confirmed=true;
        }
        return SlimMenuExit::Back;
    }
    if (command == "back") {
        if(menuNetworkBusy(runtime))return SlimMenuExit::Continue;
        if(!arg.empty()) {currentMenu=arg;return SlimMenuExit::Continue;}
        return SlimMenuExit::Back;
    }
    if (command == "exit") return menuNetworkBusy(runtime) ? SlimMenuExit::Continue : SlimMenuExit::Exit;
    if (command == "quit") {
        if (ctx.running) *ctx.running = false;
        return SlimMenuExit::Quit;
    }
    if(command=="popup") {
        if(menuNetworkBusy(runtime) || arg.empty())return SlimMenuExit::Continue;
        auto popup=ctx;popup.session=CreateSlimMenuSession();
        const auto result=RunSlimMenu(popup,arg);
        runtime.vars["__reload_menu"]="1";
        return result==SlimMenuExit::Back?SlimMenuExit::Continue:result;
    }
    if (command == "menu") {
        if (!arg.empty()) currentMenu = arg;
        return SlimMenuExit::Continue;
    }
    if (command == "refresh_levels") {
        if (arg == "online") invalidateOnlineCatalog(runtime, ctx);
        else runtime.localLevelsLoaded = false;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "level_page") {
        const std::string::size_type colon = arg.find(':');
        const std::string prefix = colon == std::string::npos ? "local" : arg.substr(0, colon);
        const std::string direction = colon == std::string::npos ? arg : arg.substr(colon + 1);
        const std::string pageVar = prefix + "_level_page";
        int page = std::max(0, std::atoi(runtime.vars[pageVar].c_str()));
        if (direction == "prev") page = std::max(0, page - 1);
        if (direction == "next" && (prefix != "online" || page + 1 < runtime.onlinePageCount)) page += 1;
        runtime.vars[pageVar] = std::to_string(page);
        currentMenu = levelBrowserMenu(prefix);
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "level_search" || command == "level_search_clear" || command == "level_creator") {
        if (command == "level_search") {
            const auto query = PromptLevelSearchForMenu(ctx.win, ctx.ren, runtime.vars["online_level_query"], ctx.gameTarget);
            if (query.empty()) return SlimMenuExit::Continue;
            runtime.vars["online_level_query"] = query;
        } else if (command == "level_search_clear") {
            runtime.vars["online_level_query"].clear();
            runtime.vars["online_level_author"].clear();
        } else {
            if (arg.empty()) return SlimMenuExit::Continue;
            runtime.vars["online_level_author"] = arg;
            runtime.vars["online_level_query"].clear();
            runtime.vars["online_level_filter"] = "all";
        }
        runtime.vars["online_level_page"] = "0";
        currentMenu = "onlinelevels";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "creator_profile") {
        if (!arg.empty() && !selectedServer(ctx).empty()) {
            const bool own = currentMenu == "settingsaccount";
            if(own && localServerEnabled(ctx)) return SlimMenuExit::Continue;
            runtime.vars["profile_back"] = currentMenu;
            runtime.vars["profile_username"] = arg;
            runtime.vars["profile_status"].clear();
            for (const char* key : {"level_count", "downloads", "likes", "dislikes"}) runtime.vars[std::string("profile_") + key].clear();
            try {
                const auto url = makeApiUrl(ctx, own ? "/api/profile" : "/api/profiles/" + urlEncodePathSegment(arg));
                const auto profile = nlohmann::json::parse(ReadTextFile(url));
                runtime.vars["profile_username"] = profile.at("username").get<std::string>();
                for (const char* key : {"level_count", "downloads", "likes", "dislikes"})
                    runtime.vars[std::string("profile_") + key] = std::to_string(profile.at(key).get<int64_t>());
            } catch (...) { runtime.vars["profile_status"] = "Could not load profile. Try again."; }
            currentMenu = "creatorprofile";
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "level_filter") {
        const std::string::size_type colon = arg.find(':');
        const std::string prefix = colon == std::string::npos ? "local" : arg.substr(0, colon);
        const std::string filter = colon == std::string::npos ? arg : arg.substr(colon + 1);
        runtime.vars[prefix + "_level_filter"] = filter.empty() ? "all" : filter;
        runtime.vars[prefix + "_level_page"] = "0";
        currentMenu = levelBrowserMenu(prefix);
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if(command=="quick_level") {
        if(currentMenu!="quicklaunch" || !quickOnlineEnabled(ctx) || arg.size()!=1 || arg[0]<'0' || arg[0]>'2')return SlimMenuExit::Continue;
        const auto index=static_cast<std::size_t>(arg[0]-'0');
        if(index>=runtime.quickHighlights.size())return SlimMenuExit::Continue;
        const auto path=runtime.quickHighlights[index].path;
        if(!alignQuickLevelPage(runtime,ctx,path)) {
            runtime.vars["__reload_menu"]="1";return SlimMenuExit::Continue;
        }
        runtime.vars["detail_source"]="online";
        runtime.vars["detail_path"]=path;
        runtime.vars["detail_from_quick"]="1";
        runtime.vars["level_detail_status"].clear();
        currentMenu="leveldetail";
        runtime.vars["__reload_menu"]="1";
        return SlimMenuExit::Continue;
    }
    if (command == "level_detail") {
        const std::string::size_type colon = arg.find(':');
        const std::string source = colon == std::string::npos ? "local" : arg.substr(0, colon);
        const std::string index = colon == std::string::npos ? arg : arg.substr(colon + 1);
        if(source!="local" && source!="online" && source!="saved")return SlimMenuExit::Continue;
        if(source=="saved") {
            const auto levels=filteredGeneratedLevels(source,runtime,ctx);
            const auto selected=std::find_if(levels.begin(),levels.end(),[&](const SlimLevelEntry& level){return level.path==index;});
            if(selected==levels.end()) {
                runtime.vars["saved_level_status"]="Saved copy no longer available.";
                runtime.vars["__reload_menu"]="1";
                return SlimMenuExit::Continue;
            }
            runtime.vars["saved_detail_path"]=selected->path;
        }
        runtime.vars["detail_source"] = source;
        runtime.vars["detail_from_quick"].clear();
        runtime.vars["detail_path"].clear();
        if (source == "online") {
            const auto levels = filteredGeneratedLevels(source, runtime, ctx);
            const int chosen = std::atoi(index.c_str());
            if (chosen < 0 || chosen >= static_cast<int>(levels.size())) return SlimMenuExit::Continue;
            runtime.vars["detail_path"] = levels[chosen].path;
        }
        runtime.vars["detail_index"] = index;
        runtime.vars["level_detail_status"].clear();
        currentMenu = "leveldetail";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "world") {
        if (!ctx.progression || !ctx.progression->worldSelectUnlocked || !ctx.selectedLevelPath) return SlimMenuExit::Continue;
        const int world = std::atoi(arg.c_str());
        if (!Edition::worldSelectable(world)) return SlimMenuExit::Continue;
        LevelManager manager;
        const auto path = manager.levelPathByCode(world * 100 + 10 + (world >= 6 ? 3 : 1));
        if (path.empty()) return SlimMenuExit::Continue;
        *ctx.selectedLevelPath = path;
        if (ctx.selectedLevelName) ctx.selectedLevelName->clear();
        return SlimMenuExit::StartGame;
    }
    if (command == "hardmode_practice") {
        const int level=std::atoi(arg.c_str());
        const int slot=ctx.activeSaveSlotIndex?*ctx.activeSaveSlotIndex:0;
        if (Edition::lite || !ctx.progression || !ctx.selectedLevelPath ||
            !CanPracticeHardmodeLevel(level,*ctx.progression,LoadGameButtonStates(slot))) return SlimMenuExit::Continue;
        const auto selection = HardmodePracticeSelection(level);
        if (selection.empty()) return SlimMenuExit::Continue;
        *ctx.selectedLevelPath = selection;
        if (ctx.selectedLevelName) ctx.selectedLevelName->clear();
        return SlimMenuExit::StartGame;
    }
    if (command == "hardmode") {
        if (!ctx.progression || !ctx.progression->hardmodeUnlocked || !ctx.selectedLevelPath) return SlimMenuExit::Continue;
        if (arg == "continue" && !HasGameSnapshot(ctx.activeSaveSlotIndex ? *ctx.activeSaveSlotIndex : 0, true)) return SlimMenuExit::Continue;
        *ctx.selectedLevelPath = arg == "continue" ? kContinueHardmodeToken : kStartHardmodeToken;
        if (ctx.selectedLevelName) ctx.selectedLevelName->clear();
        return SlimMenuExit::StartGame;
    }
    // Keep menu-script commands on the current Slim menu navigation paths.
    if (command == "campaign" || command == "levels" || command == "custom") {
        currentMenu = command == "campaign" ? "mainplay" : "mainedit";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "create_level") {
        bool playRequested = false;
        const std::string createdPath = OpenLocalLevelEditorForMenu(ctx.win, ctx.ren, {}, &playRequested,
            !ctx.androidPauseButtonEnabled || *ctx.androidPauseButtonEnabled);
        runtime.localLevelsLoaded = false;
        if (playRequested && !createdPath.empty() && ctx.selectedLevelPath) {
            *ctx.selectedLevelPath = createdPath;
            if (ctx.selectedLevelName) ctx.selectedLevelName->clear();
            return SlimMenuExit::StartGame;
        }
        runtime.vars["level_detail_status"] = createdPath.empty() ? "Create cancelled." : "Level saved.";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "edit_level") {
        const int index = std::atoi(arg.c_str());
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("local", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        bool playRequested = false;
        const std::string editedPath = OpenLocalLevelEditorForMenu(ctx.win, ctx.ren, levels[index].path, &playRequested,
            !ctx.androidPauseButtonEnabled || *ctx.androidPauseButtonEnabled);
        runtime.localLevelsLoaded = false;
        if (playRequested && !editedPath.empty() && ctx.selectedLevelPath) {
            *ctx.selectedLevelPath = editedPath;
            if (ctx.selectedLevelName) ctx.selectedLevelName->clear();
            return SlimMenuExit::StartGame;
        }
        runtime.vars["level_detail_status"] = editedPath.empty() ? "Edit cancelled." : "Level saved.";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "rename_level" || command == "resize_level") {
        const int index = std::atoi(arg.c_str());
        const auto levels = filteredGeneratedLevels("local", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
        } else {
            const auto level = levels[index];
            std::string status;
            std::string path = level.path;
            if (command == "rename_level") {
                const auto renamed = RenameLocalLevelForMenu(ctx.win, ctx.ren, path, status);
                if (!renamed.empty()) path = renamed;
                if (ctx.selectedLevelPath && *ctx.selectedLevelPath == level.path) {
                    *ctx.selectedLevelPath = path;
                    if (ctx.selectedLevelName && path != level.path) *ctx.selectedLevelName = std::filesystem::path(path).stem().string();
                }
            } else ResizeLocalLevelForMenu(ctx.win, ctx.ren, path, status, ctx.gameTarget);
            runtime.localLevelsLoaded = false;
            const auto refreshed = filteredGeneratedLevels("local", runtime, ctx);
            for (size_t i = 0; i < refreshed.size(); ++i) {
                std::error_code ec;
                if (refreshed[i].path == path || std::filesystem::equivalent(refreshed[i].path, path, ec)) {
                    runtime.vars["detail_index"] = std::to_string(i);
                    runtime.vars["local_level_page"] = std::to_string(LevelListPagination::pageForIndex(i, configuredLevelPageSize(ctx)));
                    break;
                }
            }
            runtime.vars["level_detail_status"] = status;
        }
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "upload_level") {
        const int index = std::atoi(arg.c_str());
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("local", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        std::string status;
        const bool ok = uploadLocalLevelToServer(LevelEntry{levels[index].label, levels[index].path, levels[index].difficulty}, status);
        if (ok) invalidateOnlineCatalog(runtime, ctx);
        runtime.vars["level_detail_status"] = status.empty() ? (ok ? "Uploaded." : "Upload failed.") : status;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "delete_level") {
        const int index = std::atoi(arg.c_str());
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("local", runtime, ctx);
        if (index >= 0 && index < (int)levels.size()) {
            std::error_code ec;
            const bool removed = std::filesystem::remove(levels[index].path, ec);
            ClearLocalLevelVerification(levels[index].path);
            runtime.vars["level_detail_status"] = removed ? "Deleted local level." : "Could not delete local level.";
        } else {
            runtime.vars["level_detail_status"] = "Level no longer available.";
        }
        currentMenu = "locallevels";
        runtime.localLevelsLoaded = false;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if(command=="remove_saved_level") {
        const auto path=std::filesystem::path(runtime.vars["saved_detail_path"]);
        if(runtime.vars["detail_source"]!="saved"||path.empty())return SlimMenuExit::Continue;
        const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Cancel"},{0,1,"Remove"}};
        SDL_MessageBoxData dialog{};
        dialog.flags=SDL_MESSAGEBOX_WARNING;dialog.window=ctx.win;
        dialog.title="Remove saved level?";
        dialog.message="Remove the downloaded copy from this device? The published level and local creations are unchanged.";
        dialog.numbuttons=2;dialog.buttons=buttons;
        int choice=0;
        if(!SDL_ShowMessageBox(&dialog,&choice)||choice!=1)return SlimMenuExit::Continue;
        const bool ok=SavedLevels::remove(SavedLevels::directory(GetAppSaveRootPath()),path);
        runtime.vars["saved_level_status"]=ok?"Saved copy removed.":"Could not remove saved copy.";
        currentMenu="savedlevels";
        runtime.vars["__reload_menu"]="1";
        return SlimMenuExit::Continue;
    }
    if (command == "update_online_level") {
        const int index = std::atoi(arg.c_str());
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("online", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        std::string cachedPath;
        const bool ok = updateOnlineLevelCache(levels[index], cachedPath);
        runtime.vars["level_detail_status"] = ok ? "Level saved for offline play." : "Download failed. Check your connection and storage.";
        if (ok) {
            runtime.vars["detail_cached_path"] = cachedPath;
        }
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "rate_online_level") {
        if (!currentAccountIsMod(runtime, ctx)) {
            runtime.vars["level_detail_status"] = "Moderator account required.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        const int index = std::atoi(arg.c_str());
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("online", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        runtime.difficultyLevel = levels[index];
        runtime.difficultyChoice = runtime.difficultyFocus = std::clamp(levels[index].difficulty, 0, 9);
        runtime.difficultyStatus.clear();
        runtime.difficultyPopupOpen = true;
        return SlimMenuExit::Continue;
    }
    if (command == "vote_online_level") {
        const std::string::size_type colon = arg.find(':');
        const int index = std::atoi((colon == std::string::npos ? arg : arg.substr(0, colon)).c_str());
        const std::string vote = colon == std::string::npos ? "like" : arg.substr(colon + 1);
        std::vector<SlimLevelEntry> levels = filteredGeneratedLevels("online", runtime, ctx);
        if (index < 0 || index >= (int)levels.size()) {
            runtime.vars["level_detail_status"] = "Level no longer available.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        std::string status;
        const bool ok = putOnlineLevelVote(levels[index], vote, ctx, status);
        if (ok) invalidateOnlineCatalog(runtime, ctx);
        runtime.vars["level_detail_status"] = status.empty() ? (ok ? "Vote saved." : "Vote failed.") : status;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if(command=="quick_resume") {
        if(currentMenu!="quicklaunch" || !ctx.selectedLevelPath || !ctx.activeSaveSlotIndex)return SlimMenuExit::Continue;
        const auto choice=QuickLaunch::parseSaveChoice(arg);
        if(choice.slot<0 || (choice.hardmode && Edition::lite) || !HasGameSnapshot(choice.slot,choice.hardmode)) {
            runtime.vars["quick_resume_error"]="true";runtime.vars["__reload_menu"]="1";return SlimMenuExit::Continue;
        }
        const auto progression=LoadGameProgression(choice.slot);
        if(choice.hardmode && !progression.hardmodeUnlocked){
            runtime.vars["quick_resume_error"]="true";runtime.vars["__reload_menu"]="1";return SlimMenuExit::Continue;
        }
        if(ctx.activeSaveSlotIndex)*ctx.activeSaveSlotIndex=choice.slot;
        if(ctx.progression)*ctx.progression=progression;
        if(ctx.saveClientSettings)ctx.saveClientSettings();
        if(ctx.selectedLevelName)ctx.selectedLevelName->clear();
        *ctx.selectedLevelPath=choice.hardmode?kContinueHardmodeToken:kSavedGameSelectionToken;
        runtime.vars.erase("quick_resume_error");
        return SlimMenuExit::StartGame;
    }
    if (command == "saved") {
        if (ctx.selectedLevelPath) *ctx.selectedLevelPath = kSavedGameSelectionToken;
        return SlimMenuExit::StartGame;
    }
    if (command == "save_slot") {
        const int slot = parseSaveSlotArg(arg);
        if (ctx.activeSaveSlotIndex) *ctx.activeSaveSlotIndex = slot;
        if (ctx.progression) *ctx.progression = LoadGameProgression(slot);
        if (ctx.saveClientSettings) ctx.saveClientSettings();
        if (ctx.progression && (ctx.progression->worldSelectUnlocked || ctx.progression->hardmodeUnlocked)) {
            currentMenu = "saveplay";
            return SlimMenuExit::Continue;
        }
        if (ctx.selectedLevelPath) *ctx.selectedLevelPath = HasGameSnapshot(slot) ? kSavedGameSelectionToken : "";
        return SlimMenuExit::StartGame;
    }
    if (command == "select_save") {
        const int slot = parseSaveSlotArg(arg);
        if (ctx.activeSaveSlotIndex) *ctx.activeSaveSlotIndex = slot;
        if (ctx.progression) *ctx.progression = LoadGameProgression(slot);
        runtime.vars["last_save_action"] = "Selected slot " + std::to_string(slot + 1) + ".";
        if (ctx.saveClientSettings) ctx.saveClientSettings();
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "save_backup" || command == "save_restore") {
        if (!ctx.localBackup) return SlimMenuExit::Continue;
        const bool restore = command == "save_restore";
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
            {0, 1, restore ? "Restore" : "Create backup"}
        };
        SDL_MessageBoxData dialog{};
        dialog.flags = SDL_MESSAGEBOX_WARNING;
        dialog.window = ctx.win;
        dialog.title = restore ? "Restore all saves?" : "Create encrypted backup?";
        dialog.message = restore ? "This replaces all three save slots and protected achievements. Current online login is kept." :
            "This replaces the previous local backup, if one exists. Keep a separate copy of older backups.";
        dialog.numbuttons = 2; dialog.buttons = buttons;
        int choice = 0;
        if (!SDL_ShowMessageBox(&dialog, &choice) || choice != 1) return SlimMenuExit::Continue;
        auto password = PromptSaveBackupPassword(ctx.win, ctx.ren, restore ? "Backup Password" : "Set Backup Password");
        struct PasswordWiper { std::string& value; ~PasswordWiper() { if (!value.empty()) crypto_wipe(value.data(), value.size()); } } wipe{password};
        if (password.empty()) return SlimMenuExit::Continue;
        if (password.size() < 12) runtime.vars["last_save_action"] = "Password must be at least 12 bytes.";
        else {
            bool confirmed = true;
            if (!restore) {
                auto confirmation = PromptSaveBackupPassword(ctx.win, ctx.ren, "Confirm Backup Password");
                PasswordWiper wipeConfirmation{confirmation};
                confirmed = password == confirmation;
            }
            runtime.vars["last_save_action"] = confirmed ? ctx.localBackup(restore, password) : "Passwords do not match.";
        }
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "backup_path") {
        runtime.vars["last_save_action"] = SDL_SetClipboardText(ctx.localBackupPath.c_str()) ?
            "Backup file path copied." : "Could not copy path.";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "delete_save") {
        const int slot = parseSaveSlotArg(arg);
        std::error_code ec;
        const bool removed = std::filesystem::remove(saveSlotPath(slot), ec);
        if (removed && ctx.progression && ctx.activeSaveSlotIndex && *ctx.activeSaveSlotIndex == slot)
            *ctx.progression = {};
        runtime.vars["last_save_action"] = removed
            ? "Deleted slot " + std::to_string(slot + 1) + "."
            : (ec ? "Could not delete slot " + std::to_string(slot + 1) + "." : "Slot " + std::to_string(slot + 1) + " was already empty.");
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "start") {
        if(currentMenu=="leveldetail" && runtime.vars["detail_source"]=="saved" && !SavedLevels::validFile(arg)) {
            runtime.vars["level_detail_status"]="Saved copy no longer available.";
            runtime.vars["__reload_menu"]="1";return SlimMenuExit::Continue;
        }
        if (Edition::lite && !IsCampaignLevelPath(arg)) return SlimMenuExit::Continue;
        if (ctx.selectedLevelPath) *ctx.selectedLevelPath = arg;
        if (ctx.selectedLevelName) {
            *ctx.selectedLevelName = arg == runtime.vars["detail_path"] ? runtime.vars["detail_label"] : std::string();
        }
        return SlimMenuExit::StartGame;
    }
    if (command == "account_open") {
        std::string url = ctx.accountManagerUrl ? *ctx.accountManagerUrl : std::string();
        if (url.empty() && ctx.levelServerUrl) url = *ctx.levelServerUrl;
        if (url.empty()) {
            runtime.vars["account_action_status"] = "Account manager unavailable.";
        } else if (!SDL_OpenURL(url.c_str())) {
            runtime.vars["account_action_status"] = "Could not open account manager.";
        } else {
            runtime.vars["account_action_status"] = "Opened account manager.";
        }
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "account_logout") {
        runtime.accountForm.password.clear();
        RevokeLevelServerSession();
        if (ctx.levelServerAuthToken) ctx.levelServerAuthToken->clear();
        if (ctx.levelServerAccountUsername) ctx.levelServerAccountUsername->clear();
        SetLevelServerAuthToken(ctx.levelServerAuthToken ? *ctx.levelServerAuthToken : std::string());
        SetLevelServerAccountUsername(ctx.levelServerAccountUsername ? *ctx.levelServerAccountUsername : std::string());
        if (ctx.saveClientSettings) ctx.saveClientSettings();
        runtime.vars["account_action_status"] = "Logged out.";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "account_repair") {
        runtime.accountForm.password.clear();
        if (ctx.levelServerAuthToken) ctx.levelServerAuthToken->clear();
        if (ctx.levelServerAccountUsername) ctx.levelServerAccountUsername->clear();
        SetLevelServerAuthToken(ctx.levelServerAuthToken ? *ctx.levelServerAuthToken : std::string());
        SetLevelServerAccountUsername(ctx.levelServerAccountUsername ? *ctx.levelServerAccountUsername : std::string());
        if (ctx.saveClientSettings) ctx.saveClientSettings();
        runtime.vars["account_action_status"] = "Cleared saved login.";
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "server_update") {
        if (!currentAccountIsMod(runtime, ctx)) {
            runtime.vars["account_action_status"] = "Moderator account required.";
            runtime.vars["__reload_menu"] = "1";
            return SlimMenuExit::Continue;
        }
        std::string status;
        const bool ok = putServerUpdateTrigger(ctx, status);
        runtime.vars["account_action_status"] = status.empty() ? (ok ? "Server update triggered." : "Server update failed.") : status;
        runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "cycle_fps_counter_mode") {
        if (currentMenu == "settingsdisplay" && ctx.fpsCounterMode) {
            *ctx.fpsCounterMode = FpsCounter::next(*ctx.fpsCounterMode);
            if (ctx.saveClientSettings) ctx.saveClientSettings();
            runtime.vars["__reload_menu"] = "1";
        }
        return SlimMenuExit::Continue;
    }
    if (command == "cycle_ios_background_audio") {
        if (PLATFORMER_IOS && ctx.iosBackgroundAudio) {
            *ctx.iosBackgroundAudio = IosBackgroundAudio::next(*ctx.iosBackgroundAudio);
            if (ctx.applyAudioVolumes) ctx.applyAudioVolumes();
            if (ctx.saveClientSettings) ctx.saveClientSettings();
        }
        return SlimMenuExit::Continue;
    }
    if (command == "toggle") {
        if (toggleBool(arg, ctx) && normalizeVarName(arg) == "show_fps_counter")
            runtime.vars["__reload_menu"] = "1";
        return SlimMenuExit::Continue;
    }
    if (command == "bind") {
        runtime.waitingBind = normalizeVarName(arg);
        return SlimMenuExit::Continue;
    }
    if (command == "inc") {
        (void)adjustInt(arg, 8, ctx);
        return SlimMenuExit::Continue;
    }
    if (command == "dec") {
        (void)adjustInt(arg, -8, ctx);
        return SlimMenuExit::Continue;
    }
    if (command == "get") {
        const std::string::size_type eq = arg.find('=');
        if (eq != std::string::npos) {
            const std::string name = arg.substr(0, eq);
            const std::string url = makeApiUrl(ctx, arg.substr(eq + 1));
            if (url.empty()) {
                runtime.vars[name].clear();
            } else {
                const bool pending = std::any_of(runtime.pendingGets.begin(), runtime.pendingGets.end(),
                    [&](const SlimRuntime::PendingGet& get) { return get.variable == name; });
                if (!pending) runtime.pendingGets.push_back({name, ReadTextFileAsync(url)});
            }
        }
        return SlimMenuExit::Continue;
    }
    SDL_Log("SLIM MENU: unknown command '%s'", command.c_str());
    return SlimMenuExit::Continue;
}

} // namespace

// Only menu data survives gameplay. Renderer assets belong to each menu visit.
struct SlimMenuSession {
    std::string menu;
    std::unordered_map<std::string, std::string> vars;
    std::vector<SlimLevelEntry> localLevels;
    bool localLevelsLoaded = false;
    int selected = 0;
    SlimMenuLayout::ScrollPositions scrollY{};
};

std::shared_ptr<SlimMenuSession> CreateSlimMenuSession() {
    return std::make_shared<SlimMenuSession>();
}

std::string PendingSlimMenu(const std::shared_ptr<SlimMenuSession>& session) {
    return session ? session->menu : std::string();
}

SlimMenuExit RunSlimMenu(SlimMenuContext& ctx, const std::string& menuName) {
    ScopedTextScale logicalText(1.0f);
    if (!ExperimentPolicy::versionAllows(PLATFORMER_CLIENT_VERSION) && ctx.showExperimentalFeatures)
        *ctx.showExperimentalFeatures = false;
    if (Edition::lite) {
        if (ctx.showExperimentalFeatures) *ctx.showExperimentalFeatures = false;
        if (ctx.levelSelectEnabled) *ctx.levelSelectEnabled = false;
    }
    // Drop any queued text belonging to the screen that opened this menu.
    CancelNativeTextOverlay(ctx.ren);
    SlimRuntime runtime;
    runtime.difficultyMenu = MenuScript::view(ReadTextFile("assets/menus/difficulty.menu"));
    runtime.ownsMenuTexture = !ctx.menuTexture;
    runtime.menuTexture = ctx.menuTexture ? ctx.menuTexture : loadTextureSafe(ctx.ren, "assets/Sheets/DF_Menus-uhd.png");
    runtime.menuFrames = ctx.menuFrames ? *ctx.menuFrames : loadPlistFrames("assets/Sheets/DF_Menus-uhd.plist");
    if (runtime.menuTexture) {
        SDL_SetTextureScaleMode(runtime.menuTexture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(runtime.menuTexture, SDL_BLENDMODE_BLEND);
    }
    const char* sliderPaths[] = {"assets/UI/slider-track.png", "assets/UI/slider-fill.png", "assets/UI/slider-thumb.png"};
    for (size_t i = 0; i < runtime.sliderTextures.size(); ++i) {
        runtime.sliderTextures[i] = loadTextureSafe(ctx.ren, sliderPaths[i]);
        if (runtime.sliderTextures[i]) SDL_SetTextureBlendMode(runtime.sliderTextures[i], SDL_BLENDMODE_BLEND);
    }
    std::string currentMenu = menuName;
    InputSystem::TestScope controllerTestScope;
    bool controllerTestWasOpen=false, controllerExitArmed=false;
    Uint64 controllerExitStarted=0;
    std::string viewedMenu;
    bool viewedSidebar=false;
    std::string restoreCommand, restoreArgument, restoreLabel;
    bool restoreSelection = false;
    int selected = 0;
    // Gameplay and modal editors can leave release/repeat events queued.
    Uint64 inputBlockUntilTicks = SDL_GetTicks() + 250;
    if (ctx.session && !ctx.session->menu.empty()) {
        currentMenu = ctx.session->menu;
        viewedMenu = currentMenu;
        runtime.vars = ctx.session->vars;
        runtime.localLevels = ctx.session->localLevels;
        runtime.localLevelsLoaded = ctx.session->localLevelsLoaded;
        selected = ctx.session->selected;
        runtime.scrollY = ctx.session->scrollY;
        ctx.session->menu.clear();
    }
    while (ctx.running && *ctx.running) {
        const bool controllerTestOpen=currentMenu=="settingscontrollerdiagnostics";
        InputSystem::setTesting(controllerTestOpen);
        if(controllerTestOpen!=controllerTestWasOpen) {
            controllerTestWasOpen=controllerTestOpen;
            controllerExitArmed=false;
            controllerExitStarted=0;
        }
        if (!ExperimentPolicy::menuAllowed(PLATFORMER_CLIENT_VERSION, currentMenu)) currentMenu = "settingsextras";
        if (currentMenu != "settingsaccount") {
            stopAccountInput(runtime);
            runtime.accountForm.password.clear();
        }
        runtime.buttonAnimations.clear();
        runtime.buttonBackdrop.reset();
        runtime.buttonBackdropAttempted = false;
        const bool qualityMenu = currentMenu == "settingsaudioadvanced";
        if (qualityMenu && !runtime.audioQualityMenuOpen) {
            runtime.audioQualityDraft.reset(ctx.audioQuality ? *ctx.audioQuality : AudioQuality::Settings{});
            runtime.audioQualityStatus = "Press Apply to reload audio with the selected settings.";
        }
        runtime.audioQualityMenuOpen = qualityMenu;
        SlimMenu menu = loadMenu(currentMenu, runtime, ctx);
        const bool backgroundChanged=runtime.backgroundLayer.select(menu.backgroundMenu,
            ctx.backgroundMenus.count(menu.backgroundMenu)!=0);
        if (backgroundChanged) {
            runtime.titleBackdrop.reset();
            runtime.titleBackdropAttempted=false;
            runtime.dialogBackdrop.reset();
            runtime.dialogCaptured=false;
        }
        if(menu.sheetPercent) {
            if(runtime.sheetOwner!=currentMenu){
                runtime.sheetOwner=currentMenu;runtime.sheetOpenedAt=SDL_GetTicks();runtime.sheetClosingAt=0;
                inputBlockUntilTicks=std::max<Uint64>(inputBlockUntilTicks,runtime.sheetOpenedAt+QuickLaunch::slideMilliseconds);
            }
        }else{runtime.sheetOwner.clear();runtime.sheetOpenedAt=runtime.sheetClosingAt=0;}
        const bool enteringDialog = menu.dialogWidth > 0 && !runtime.dialogOpen;
        if (enteringDialog && runtime.hasRenderedMenu && !backgroundChanged)
            runtime.dialogCaptured = runtime.dialogBackdrop.capture(ctx.ren,ctx.gameTarget,UnifiedMenu::enabled()?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal,UnifiedMenu::enabled());
        if (menu.dialogWidth <= 0 && runtime.dialogOpen) {
            runtime.dialogBackdrop.reset();
            runtime.dialogCaptured = false;
        }
        runtime.dialogOpen = menu.dialogWidth > 0;
        // Generated and scripted menus share the fixed Back footer convention.
        for (auto& item : menu.items) if (item.type == MenuItem::Type::Button && item.label == "Back" && !item.docked) {
            item.docked = true; item.horizontal = SlimMenuLayout::Align::Start;
            item.vertical = SlimMenuLayout::Align::End;
        }

        if (ctx.mods && !Edition::lite && !AndroidRetirement::required()) {
            NativeMods::Menu extension{menu.name, menu.title, {}};
            for (size_t i = 0; i < menu.items.size(); ++i) {
                const auto& item = menu.items[i];
                // The native mod ABI only knows text, buttons and sliders. Preserve decorative rows as text placeholders.
                extension.items.push_back({static_cast<int>(item.type==MenuItem::Type::Image?MenuItem::Type::Text:item.type), item.label, item.command, item.arg, static_cast<int>(i)});
            }
            ctx.mods->editMenu(extension);
            const auto original = menu.items;
            menu.title = extension.title; menu.items.clear();
            for (const auto& row : extension.items) {
                MenuItem item;
                if (row.originalIndex >= 0 && row.originalIndex < static_cast<int>(original.size())) item = original[row.originalIndex];
                if(item.type!=MenuItem::Type::Image) {
                    item.type = static_cast<MenuItem::Type>(row.type); item.label = row.label; item.command = row.command; item.arg = row.argument;
                }
                menu.items.push_back(std::move(item));
            }
        }
        menu.items.erase(std::remove_if(menu.items.begin(),menu.items.end(),[](const MenuItem& item){
            return !AndroidRetirement::commandAllowed(item.command,item.arg) ||
                !ExperimentPolicy::commandAllowed(PLATFORMER_CLIENT_VERSION,item.command,item.arg);
        }),menu.items.end());
        if (Edition::lite) {
            menu.items.erase(std::remove_if(menu.items.begin(), menu.items.end(), [](const MenuItem& item) {
                return !Edition::commandAllowed(item.command, item.arg) ||
                    (item.type == MenuItem::Type::Text && item.label.find("${account_") != std::string::npos);
            }), menu.items.end());
        }
        if (restoreSelection) {
            selected = 0;
            int index = 0;
            for (const auto& item : menu.items) {
                if (!item.interactive()) continue;
                if (item.command == restoreCommand && item.arg == restoreArgument &&
                    ((item.command != "level_detail" && item.command!="quick_level") || item.label == restoreLabel)) {
                    selected = index;
                    break;
                }
                ++index;
            }
            runtime.scrollY = SlimMenuLayout::reveal(layoutFor(menu, runtime, ctx), buttonItemIndex(menu, selected), runtime.scrollY);
            restoreSelection = false;
        }
        if (viewedMenu != currentMenu) {
            const float sidebarScroll=menu.settingsSidebar&&viewedSidebar?runtime.scrollY[0]:0.f;
            viewedMenu=currentMenu;
            selected=0;
            if(menu.settingsSidebar) {
                int index=0, firstContent=-1, matching=-1;
                for(const auto& item:menu.items)if(item.interactive()){
                    if(firstContent<0&&item.horizontal==SlimMenuLayout::Align::Center)firstContent=index;
                    if(item.horizontal==SlimMenuLayout::Align::Start&&item.command=="menu"&&item.arg==currentMenu)matching=index;
                    ++index;
                }
                selected=matching>=0?matching:std::max(0,firstContent);
            }
            runtime.scrollY=SlimMenuLayout::reveal(layoutFor(menu,runtime,ctx),buttonItemIndex(menu,selected),
                SlimMenuLayout::ScrollPositions{sidebarScroll,0.f,0.f});
        }
        viewedSidebar=menu.settingsSidebar;
        bool draggingScrollbar = false, touchActive = false, touchDragged = false, touchCanScroll = false;
        bool quickCatalogRefreshPending=false;
        int draggingSlider = -1;
        bool sliderUsesTouch = false;
        bool exitTouchActive = false;
        SDL_FingerID exitFinger = 0;
        bool sheetDrag=false;SDL_FingerID sheetFinger=0;float sheetStartX=0,sheetStartY=0;
        bool popupTouchActive = false;
        SDL_FingerID popupFinger = 0;
        int popupTouchButton = -1;
        SDL_FingerID trackedFinger = 0;
        int scrollbarColumn=-1, touchColumn=-1;
        float thumbGrab = 0.0f, touchStartX = 0.0f, touchStartY = 0.0f, touchStartScroll = 0.0f;
        presentMenuFrame(menu, runtime, ctx, selected);
        SDL_Event e;
        while (ctx.running && *ctx.running) {
            const Uint64 frameStartNs=SDL_GetTicksNS();
            if(runtime.sheetClosingAt && SDL_GetTicks()-runtime.sheetClosingAt>=QuickLaunch::slideMilliseconds)return SlimMenuExit::Back;
            if (ctx.pollUpdaterAutoRelaunch) ctx.pollUpdaterAutoRelaunch();
            if (!*ctx.running) return SlimMenuExit::Quit;
            if (currentMenu == "settingsupdater" && readUpdaterState(ctx) != runtime.updater) goto next_menu;
            if(currentMenu=="settingsexperiments" && runtime.vars["feature_experiment_revision"]!=
                std::to_string(FeatureExperiments::statusRevision())) goto next_menu;
            if (runtime.characterFileDialog) {
                auto request = runtime.characterFileDialog;
                bool ready, failed;
                std::string path;
                {
                    std::lock_guard<std::mutex> lock(request->mutex);
                    ready = request->ready;
                    failed = request->failed;
                    if (ready) path = request->path;
                }
                if (ready) {
                    const bool hair = request->operation == CharacterFileDialog::Operation::HairImport;
                    if (request->operation != CharacterFileDialog::Operation::TextureImport && !hair) {
                        std::string status = failed ? "The file picker is unavailable on this device." : "Character file selection canceled.";
                        if (!path.empty()) {
                            if (request->operation == CharacterFileDialog::Operation::CharacterExport) {
                                status = CharacterCreator::writeCharacterFile(path, request->exportSnapshot) ?
                                    "Character exported with attributes and textures." : "Could not write the character file.";
                            } else if (ctx.characterAppearance) {
                                CharacterCreator::Appearance imported;
                                if (CharacterCreator::readCharacterFile(path, imported)) {
                                    *ctx.characterAppearance = std::move(imported);
                                    runtime.hairMouse.release(runtime.characterParts);
                                    runtime.characterParts = CharacterCreator::PartPhysics{};
                                    if (ctx.saveClientSettings) ctx.saveClientSettings();
                                    status = ctx.characterAppearance->enabled ? "Character imported and saved." :
                                        "Character imported. Turn Use Custom Character on to play.";
                                } else if (CharacterCreator::readSpritePack(path, runtime.importedCharacters, IMG_Load)) {
                                    currentMenu = "characterpack";
                                    status = "Choose a character from the imported sprite pack.";
                                } else status = "Could not import. Choose a character file or extracted sprites.json.";
                            }
                        }
                        runtime.vars["character_file_status"] = status;
                        runtime.characterFileDialog.reset();
                        goto next_menu;
                    }
                    std::string status = failed ? "The file picker is unavailable on this device." : "Image import canceled.";
                    if (!path.empty() && ctx.characterAppearance) {
                        SDL_Surface* surface = IMG_Load(path.c_str());
                        const std::string pixels = hair ? CharacterCreator::pixelsFromSurface(surface, 16, 16) :
                            CharacterCreator::textureFromSurface(surface);
                        if (surface) SDL_DestroySurface(surface);
                        if (!pixels.empty()) {
                            if (hair) {
                                ctx.characterAppearance->hairPixels = pixels;
                                ctx.characterAppearance->hairStyle = CharacterCreator::customHairStyle;
                                ctx.characterAppearance->sprites = {};
                                runtime.hairMouse.release(runtime.characterParts);
                                runtime.characterParts = CharacterCreator::PartPhysics{};
                            } else {
                                ctx.characterAppearance->texturePixels[request->part] = pixels;
                                ctx.characterAppearance->textures[request->part] = 6;
                            }
                            if (ctx.saveClientSettings) ctx.saveClientSettings();
                            status = hair ? "Custom hairstyle saved. Procedural parts active; original image colors are used." :
                                std::string(CharacterCreator::partNames[request->part]) + " texture imported and saved.";
                        } else status = "Could not load that image. Try a PNG, JPG, BMP, or WebP.";
                    }
                    runtime.vars[hair ? "character_file_status" : "character_texture_status"] = status;
                    runtime.characterFileDialog.reset();
                    goto next_menu;
                }
            }
            bool reloadOnline = false;
            if (runtime.onlineLevelsRequest.valid() &&
                runtime.onlineLevelsRequest.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
                auto& cache = onlineCatalogCache();
                const bool current = runtime.pendingOnlineLevelsKey == onlineCatalogKey(ctx) &&
                    runtime.pendingCatalogRevision == cache.revision && runtime.pendingCatalogSerial == cache.requestSerial;
                try {
                    auto catalog = runtime.onlineLevelsRequest.get();
                    if (current) {
                        cache.server = runtime.pendingOnlineLevelsKey;
                        cache.catalog = catalog;
                        cache.expires = std::chrono::steady_clock::now() + std::chrono::minutes(5);
                        runtime.onlineCatalog = std::move(catalog);
                        runtime.onlineMatchesValid = false;
                        runtime.vars["online_level_status"] = runtime.onlineCatalog->maintenance ?
                            "Main server under maintenance. Published levels are read-only." : "";
                    }
                } catch (const std::exception& error) {
                    SoundEvents::emit(SoundEvents::Event::Error); SDL_Log("Online catalog load failed: %s", error.what());
                    if (current) {
                        runtime.vars["online_level_status"] = runtime.onlineCatalog ?
                            "Refresh failed. Showing cached levels." : "Could not load levels. Refresh to retry.";
                        // Back off before an automatic retry, but keep manual Refresh available.
                        if (runtime.onlineCatalog && cache.server == runtime.pendingOnlineLevelsKey &&
                            cache.catalog == runtime.onlineCatalog)
                            cache.expires = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                    }
                }
                runtime.onlineLevelsRequest = {};
                if (runtime.pendingCatalogSerial == cache.requestSerial &&
                    runtime.pendingCatalogRevision == cache.revision) {
                    cache.request = {};
                    cache.pendingServer.clear();
                }
                // Failed requests do not discard the last complete snapshot or loop.
                runtime.onlineLevelsLoaded = current;
                reloadOnline = true;
            }
            if (runtime.accountRoleRequest.valid() &&
                runtime.accountRoleRequest.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
                bool isMod = false;
                try { isMod = runtime.accountRoleRequest.get(); }
                catch (const std::exception& error) { SoundEvents::emit(SoundEvents::Event::Error); SDL_Log("Account role lookup failed: %s", error.what()); }
                const std::string currentRoleKey = (selectedServer(ctx)) + "\n" +
                    (selectedToken(ctx));
                if (runtime.pendingAccountRoleKey == currentRoleKey) {
                    runtime.accountRoleKey = currentRoleKey;
                    runtime.vars["__account_is_mod"] = isMod ? "true" : "false";
                }
                if (currentMenu == "leveldetail") reloadOnline = true;
            }
            if(reloadOnline && currentMenu=="quicklaunch")quickCatalogRefreshPending=true;
            if (reloadOnline && (currentMenu == "onlinelevels" ||
                (currentMenu == "leveldetail" && runtime.vars["detail_source"] == "online"))) {
                if (const MenuItem* focused = buttonAt(menu, selected)) {
                    restoreCommand = focused->command;
                    restoreArgument = focused->arg;
                    restoreLabel = focused->label;
                    restoreSelection = true;
                }
                if (currentMenu == "leveldetail") {
                    const auto levels = filteredGeneratedLevels("online", runtime, ctx);
                    const auto found = std::find_if(levels.begin(), levels.end(), [&](const SlimLevelEntry& level) {
                        return level.path == runtime.vars["detail_path"];
                    });
                    runtime.vars["detail_index"] = found == levels.end() ? "-1" : std::to_string(found - levels.begin());
                }
                goto next_menu;
            }
            for (auto it = runtime.pendingGets.begin(); it != runtime.pendingGets.end();) {
                if (it->response.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
                    ++it;
                    continue;
                }
                try {
                    runtime.vars[it->variable] = it->response.get();
                } catch (const std::exception& error) {
                    runtime.vars[it->variable].clear();
                    SoundEvents::emit(SoundEvents::Event::Error); SDL_Log("Menu GET failed: %s", error.what());
                }
                it = runtime.pendingGets.erase(it);
            }
            // All dismissal inputs follow the visible Back button's destination.
            // Root menus and modal dialogs still close back to their caller.
            auto navigateBack = [&]() -> SlimMenuExit {
                if (menuNetworkBusy(runtime) || AndroidRetirement::gateLocked(currentMenu))
                    return SlimMenuExit::Continue;
                UiClickRelease::request();
                if(menu.sheetPercent){if(!runtime.sheetClosingAt)runtime.sheetClosingAt=SDL_GetTicks();return SlimMenuExit::Continue;}
                for (auto it = menu.items.rbegin(); it != menu.items.rend(); ++it) {
                    if (it->type != MenuItem::Type::Button || (it->command != "back" && it->label != "Back")) continue;
                    if (it->command == "menu" || it->command == "back" || it->command == "exit")
                        return execute(*it, runtime, ctx, currentMenu);
                }
                return SlimMenuExit::Back;
            };
            const int exitIndex = buttonCount(menu);
            const int count = exitIndex + 1;
            selected = std::clamp(selected, 0, count - 1);
            const auto layout = layoutFor(menu, runtime, ctx);
            runtime.scrollY = SlimMenuLayout::clamped(layout,runtime.scrollY);
            auto scrollTo = [&](int col,float y) { if(col>=0 && col<3)runtime.scrollY[col]=std::clamp(y,0.f,float(layout.columnLimits[col])); };
            auto moveFocus = [&](MenuFocus::Direction direction) {
                if(direction==MenuFocus::Direction::None)return;
                std::vector<size_t> items;
                items.reserve(exitIndex);
                for(size_t i=0;i<menu.items.size();++i)if(menu.items[i].interactive())items.push_back(i);
                const auto exit=menu.sheetPercent?sheetExitRect(layout):menuExitRect(ctx);
                const SDL_Rect exitRect{int(exit.x/layout.scale),int(exit.y/layout.scale),
                    std::max(1,int(exit.w/layout.scale)),std::max(1,int(exit.h/layout.scale))};
                selected=SlimMenuLayout::moveFocus(layout,items,exitRect,selected,runtime.scrollY,direction);
            };
            auto pointer = [&](float x, float y, bool normalized, float& outX, float& outY) {
                int winW = 0, winH = 0, gx = 0, gy = 0;
                SDL_GetWindowSize(ctx.win, &winW, &winH);
                if (normalized) { x *= winW; y *= winH; }
                if (!windowToGamePoint((int)x, (int)y, winW, winH, ctx.baseScreenW, ctx.baseScreenH, gx, gy)) return false;
                outX = gx / layout.scale;
                outY = gy / layout.scale;
                return true;
            };
            auto overExit = [&](float x, float y) {
                return SlimMenuLayout::contains(menu.sheetPercent?sheetExitRect(layout):menuExitRect(ctx), x * layout.scale, y * layout.scale);
            };
            auto hitButton = [&](float x, float y) {
                int button = 0;
                for (size_t i = 0; i < menu.items.size(); ++i) {
                    if (!menu.items[i].interactive()) continue;
                    if (SlimMenuLayout::hit(layout, i, x, y, runtime.scrollY)) return button;
                    ++button;
                }
                return -1;
            };
            auto overScrollingContent = [&](float x,float y) {return SlimMenuLayout::scrollColumnAt(layout,x,y)>=0;};
            auto dragScrollbar = [&](float y) {
                if(scrollbarColumn<0)return;
                const auto track=layout.tracks[scrollbarColumn];
                const auto thumb=SlimMenuLayout::scrollThumb(layout,scrollbarColumn,runtime.scrollY[scrollbarColumn]);
                scrollTo(scrollbarColumn,(y-track.y-thumbGrab)*layout.columnLimits[scrollbarColumn]/std::max(1,track.h-thumb.h));
            };
            auto dragVolume = [&](float x) {
                MenuItem* item = buttonAt(menu, draggingSlider);
                if (!item) return;
                int* volume = audioSliderValue(*item, runtime, ctx);
                if (!volume) return;
                const auto row = SlimMenuLayout::itemRect(layout, buttonItemIndex(menu, draggingSlider), runtime.scrollY);
                const auto track = audioSliderTrack(row);
                const int value = (int)std::lround(std::clamp((x - track.x) / track.w, 0.0f, 1.0f) * 128.0f);
                if (value != *volume) changeSlider(*item, runtime, ctx, value);
            };
            auto chooseDifficulty = [&](int option) {
                if (menuNetworkBusy(runtime) || option<0 || option>11) return;
                runtime.buttonAnimations.activate(10000 + option);
                if (option >= 0 && option <= 9) {
                    runtime.difficultyChoice = runtime.difficultyFocus = option;
                    runtime.difficultyStatus.clear();
                } else if (option == 11) {
                    runtime.difficultyPopupOpen = false;
                } else if (option == 10) {
                    runtime.difficultySaving = true;
                    presentMenuFrame(menu, runtime, ctx, selected, &layout);
                    std::string status;
                    bool ok = false;
                    try { ok = putOnlineLevelDifficulty(runtime.difficultyLevel, runtime.difficultyChoice, ctx, status); }
                    catch (const std::exception& error) { SoundEvents::emit(SoundEvents::Event::Error); SDL_Log("Difficulty save failed: %s", error.what()); }
                    runtime.difficultySaving = false;
                    runtime.vars["level_detail_status"] = status.empty() ? (ok ? "Rating updated." : "Rate failed.") : status;
                    if (ok) {
                        runtime.difficultyPopupOpen = false;
                        invalidateOnlineCatalog(runtime, ctx);
                        runtime.vars["__reload_menu"] = "1";
                    } else {
                        runtime.difficultyStatus = "Could not save. Try again.";
                    }
                }
            };
            while (IosAppSleep::pollEvent(&e)) {
                int activate = -1;
                if (e.type == SDL_EVENT_QUIT) {
                    *ctx.running = false;
                    return SlimMenuExit::Quit;
                }
#if !PLATFORMER_MOBILE
                // Global menu shortcut, before rebinding, text fields and modal input.
                if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_F11) {
                    if (!e.key.repeat && ctx.applyFullscreen) (void)toggleBool("fullscreen", ctx);
                    continue;
                }
#endif
                if(runtime.sheetClosingAt)continue;
                if (SDL_GetTicks() < inputBlockUntilTicks &&
                    (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP ||
                     e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
                     e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                     e.type == SDL_EVENT_MOUSE_WHEEL || e.type == SDL_EVENT_FINGER_DOWN ||
                     e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_MOTION ||
                     e.type == SDL_EVENT_FINGER_CANCELED)) continue;
                if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                    runtime.hairMouse.release(runtime.characterParts);
                    stopAccountInput(runtime);
                }
                if (runtime.accountForm.editing != AccountMenu::Field::None) {
                    if (e.type == SDL_EVENT_TEXT_INPUT) {
                        runtime.accountForm.insert(e.text.text ? e.text.text : "");
                        runtime.accountComposing = false;
                        continue;
                    }
                    if (e.type == SDL_EVENT_TEXT_EDITING) {
                        runtime.accountComposing = e.edit.text && *e.edit.text;
                        continue;
                    }
                    const bool keyboard = e.type == SDL_EVENT_KEY_DOWN;
                    const bool controller = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                    const bool accept = (keyboard && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)) ||
                        (controller && e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH);
                    const bool cancel = (keyboard && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK)) ||
                        (controller && (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK));
                    if (cancel) { stopAccountInput(runtime); continue; }
                    if (accept) {
                        if ((keyboard && e.key.repeat) || runtime.accountComposing) continue;
                        if (runtime.accountForm.editing == AccountMenu::Field::Email) {
                            startAccountInput(runtime, ctx, AccountMenu::Field::Password);
                            selected = 1;
                            runtime.scrollY = SlimMenuLayout::reveal(layout, buttonItemIndex(menu, selected), runtime.scrollY);
                        } else {
                            MenuItem login; login.type = MenuItem::Type::Button; login.command = "account_login";
                            execute(login, runtime, ctx, currentMenu);
                            selected = varIsTruthy("account_signed_in", runtime, ctx) ? 0 : 2;
                            inputBlockUntilTicks = SDL_GetTicks() + 250;
                            runtime.vars.erase("__reload_menu");
                            goto next_menu;
                        }
                        continue;
                    }
                    if (keyboard) {
                        auto& entry = runtime.accountForm.active();
                        const bool shortcut = (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
                        if (shortcut && e.key.key == SDLK_v) {
                            char* clipboard = SDL_GetClipboardText();
                            if (clipboard) { runtime.accountForm.insert(clipboard); SDL_free(clipboard); }
                        } else if (shortcut && e.key.key == SDLK_a) entry.selected = true;
                        else if (e.key.key == SDLK_BACKSPACE) entry.backspace();
                        else if (e.key.key == SDLK_DELETE) entry.eraseForward();
                        else if (e.key.key == SDLK_LEFT) entry.move(-1);
                        else if (e.key.key == SDLK_RIGHT) entry.move(1);
                        else if (e.key.key == SDLK_HOME) { entry.cursor = 0; entry.selected = false; }
                        else if (e.key.key == SDLK_END) { entry.cursor = entry.value.size(); entry.selected = false; }
                        else if (e.key.key == SDLK_TAB) {
                            if ((e.key.mod & SDL_KMOD_SHIFT) || runtime.accountForm.editing == AccountMenu::Field::Email) {
                                const auto field = runtime.accountForm.editing == AccountMenu::Field::Email ? AccountMenu::Field::Password : AccountMenu::Field::Email;
                                startAccountInput(runtime, ctx, field);
                                selected = field == AccountMenu::Field::Email ? 0 : 1;
                            } else { stopAccountInput(runtime); selected = 2; }
                            runtime.scrollY = SlimMenuLayout::reveal(layout, buttonItemIndex(menu, selected), runtime.scrollY);
                        } else if (e.key.key == SDLK_UP || e.key.key == SDLK_DOWN) stopAccountInput(runtime);
                        else continue;
                        if (e.key.key != SDLK_UP && e.key.key != SDLK_DOWN) continue;
                    }
                    if (controller) stopAccountInput(runtime);
                }
                if (runtime.difficultyPopupOpen) {
                    const auto popupLayout = difficultyLayout(ctx);
                    auto hitPopup = [&](float x, float y) {
                        if (SlimMenuLayout::contains(menuExitRect(ctx),x*layout.scale,y*layout.scale)) return 12;
                        return DifficultySelector::hit(popupLayout, x * layout.scale, y * layout.scale);
                    };
                    auto navigatePopup = [&](int dx, int dy) {
                        runtime.difficultyFocus = DifficultySelector::navigate(runtime.difficultyFocus, dx, dy);
                        if (runtime.difficultyFocus <= 9) runtime.difficultyChoice = runtime.difficultyFocus;
                    };
                    auto activatePopup = [&](int option) {
                        if (option == 12) {
                            if(menuNetworkBusy(runtime))return false;
                            UiClickRelease::request();return true;
                        }
                        chooseDifficulty(option);
                        return false;
                    };
                    if (e.type == SDL_EVENT_KEY_DOWN) {
                        const auto key = e.key.key;
                        if (key == SDLK_ESCAPE || key == SDLK_AC_BACK) chooseDifficulty(11);
                        else if (key == SDLK_LEFT) navigatePopup(-1, 0);
                        else if (key == SDLK_RIGHT) navigatePopup(1, 0);
                        else if (key == SDLK_UP) navigatePopup(0, -1);
                        else if (key == SDLK_DOWN) navigatePopup(0, 1);
                        else if (key == SDLK_TAB) runtime.difficultyFocus = (runtime.difficultyFocus + ((e.key.mod & SDL_KMOD_SHIFT) ? 11 : 1)) % 12;
                        else if (key >= SDLK_0 && key <= SDLK_9) chooseDifficulty((int)(key - SDLK_0));
                        else if (!e.key.repeat && (key == SDLK_RETURN || key == SDLK_KP_ENTER)) {
                            const int focused = runtime.difficultyFocus;
                            chooseDifficulty(focused);
                            if (focused <= 9) runtime.difficultyFocus = 10;
                        }
                    }
                    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                        const auto button = e.gbutton.button;
                        if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_BACK) chooseDifficulty(11);
                        else if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) navigatePopup(-1, 0);
                        else if (button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) navigatePopup(1, 0);
                        else if (button == SDL_GAMEPAD_BUTTON_DPAD_UP) navigatePopup(0, -1);
                        else if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) navigatePopup(0, 1);
                        else if (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START) {
                            const int focused = runtime.difficultyFocus;
                            chooseDifficulty(focused);
                            if (focused <= 9) runtime.difficultyFocus = 10;
                        }
                    }
                    float px = 0.0f, py = 0.0f;
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID &&
                        pointer(e.button.x, e.button.y, false, px, py) && activatePopup(hitPopup(px, py))) return SlimMenuExit::Back;
                    if (e.type == SDL_EVENT_FINGER_DOWN && !popupTouchActive && pointer(e.tfinger.x, e.tfinger.y, true, px, py)) {
                        popupTouchActive = true;
                        popupFinger = e.tfinger.fingerID;
                        popupTouchButton = hitPopup(px, py);
                    }
                    if (popupTouchActive && (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) && e.tfinger.fingerID == popupFinger) {
                        popupTouchActive = false;
                        if (e.type == SDL_EVENT_FINGER_UP && pointer(e.tfinger.x, e.tfinger.y, true, px, py) &&
                            hitPopup(px, py) == popupTouchButton && activatePopup(popupTouchButton)) return SlimMenuExit::Back;
                    }
                    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) popupTouchActive = false;
                    if (runtime.vars.erase("__reload_menu") > 0) goto next_menu;
                    continue;
                }
                if (e.type == SDL_EVENT_KEY_DOWN) {
                    if(e.key.repeat&&!UiHoverInput::allowsKeyboardSelection())continue;
                    if (!runtime.waitingBind.empty()) {
                        if (e.key.repeat) continue;
                        if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) {
                            runtime.waitingBind.clear();
                            continue;
                        }
                        if (SDL_Scancode* binding = keyBindingPtr(runtime.waitingBind, ctx)) {
                            if (e.key.scancode > SDL_SCANCODE_UNKNOWN && e.key.scancode < SDL_SCANCODE_COUNT) {
                                *binding = e.key.scancode;
                                if (ctx.saveClientSettings) ctx.saveClientSettings();
                            }
                        }
                        runtime.waitingBind.clear();
                        continue;
                    }
                    if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) {
                        if (e.key.repeat) continue;
                        const std::string before = currentMenu;
                        const auto result = navigateBack();
                        if (result != SlimMenuExit::Continue) return result;
                        if (currentMenu != before) goto next_menu;
                        continue;
                    }
                    if (MenuItem* item = buttonAt(menu, selected); item && audioSliderValue(*item, runtime, ctx)) {
                        const int value = *audioSliderValue(*item, runtime, ctx);
                        int delta = 0;
                        if (e.key.key == SDLK_LEFT) delta = -8;
                        if (e.key.key == SDLK_RIGHT) delta = 8;
                        if (e.key.key == SDLK_HOME) delta = -value;
                        if (e.key.key == SDLK_END) delta = 128 - value;
                        if (e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT || e.key.key == SDLK_HOME || e.key.key == SDLK_END) {
                            if (delta) changeSlider(*item, runtime, ctx,
                                e.key.key == SDLK_HOME ? 0 : e.key.key == SDLK_END ? 128 : delta,
                                e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT);
                            continue;
                        }
                    }
                    const int before = selected;
                    moveFocus(MenuFocus::fromEvent(e));
                    const int page = std::max(1, layout.body.h / 66);
                    if (e.key.key == SDLK_PAGEUP) selected = std::max(0, selected - page);
                    if (e.key.key == SDLK_PAGEDOWN) selected = std::min(count - 1, selected + page);
                    if (e.key.key == SDLK_HOME) selected = 0;
                    if (e.key.key == SDLK_END) selected = count - 1;
                    if (buttonCount(menu) == 0) {
                        if (e.key.key == SDLK_UP) scrollTo(1,runtime.scrollY[1] - 36);
                        if (e.key.key == SDLK_DOWN) scrollTo(1,runtime.scrollY[1] + 36);
                        if (e.key.key == SDLK_PAGEUP) scrollTo(1,runtime.scrollY[1] - layout.body.h);
                        if (e.key.key == SDLK_PAGEDOWN) scrollTo(1,runtime.scrollY[1] + layout.body.h);
                        if (e.key.key == SDLK_HOME) scrollTo(1,0);
                        if (e.key.key == SDLK_END) scrollTo(1,(float)layout.columnLimits[1]);
                    } else if (selected != before || e.key.key == SDLK_HOME || e.key.key == SDLK_END ||
                               e.key.key == SDLK_UP || e.key.key == SDLK_DOWN || e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT ||
                               e.key.key == SDLK_PAGEUP || e.key.key == SDLK_PAGEDOWN) {
                        runtime.scrollY = SlimMenuLayout::reveal(layout, buttonItemIndex(menu, selected), runtime.scrollY);
                    }
                    if (!e.key.repeat && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)) activate = selected;
                }
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !runtime.waitingBind.empty()) {
                    if(e.gbutton.button==SDL_GAMEPAD_BUTTON_EAST||e.gbutton.button==SDL_GAMEPAD_BUTTON_BACK)runtime.waitingBind.clear();
                    continue;
                }
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && runtime.waitingBind.empty()) {
                    const auto button = e.gbutton.button;
                    if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_BACK) {
                        const std::string before = currentMenu;
                        const auto result = navigateBack();
                        if (result != SlimMenuExit::Continue) return result;
                        if (currentMenu != before) goto next_menu;
                        continue;
                    }
                    const bool left = button == SDL_GAMEPAD_BUTTON_DPAD_LEFT;
                    const bool right = button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
                    MenuItem* item = buttonAt(menu, selected);
                    if ((left || right) && item && audioSliderValue(*item, runtime, ctx)) {
                        changeSlider(*item, runtime, ctx, right ? 8 : -8, true);
                    } else {
                        const auto direction=MenuFocus::fromEvent(e);
                        if(exitIndex==0 && MenuFocus::vertical(direction))
                            scrollTo(1,runtime.scrollY[1]+(direction==MenuFocus::Direction::Down?36:-36));
                        else {
                            moveFocus(direction);
                            runtime.scrollY=SlimMenuLayout::reveal(layout,buttonItemIndex(menu,selected),runtime.scrollY);
                        }
                    }
                    if (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START) activate = selected;
                }
                if (e.type == SDL_EVENT_MOUSE_WHEEL) {
                    const float direction = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                    float x=0,y=0;
                    if(pointer(e.wheel.mouse_x,e.wheel.mouse_y,false,x,y)) {
                        const int col=SlimMenuLayout::scrollColumnAt(layout,x,y);
                        if(col>=0)scrollTo(col,runtime.scrollY[col]-e.wheel.y*direction*48.f/layout.scale);
                    }
                }
                float x = 0.0f, y = 0.0f;
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID &&
                    pointer(e.button.x, e.button.y, false, x, y)) {
                    if (overExit(x, y)) {
                        const std::string before = currentMenu;
                        const auto result = navigateBack();
                        if (result != SlimMenuExit::Continue) return result;
                        if (currentMenu != before) goto next_menu;
                        continue;
                    }
                    scrollbarColumn=-1;
                    for(int col:{0,2,1})if(layout.columnLimits[col]>0 && SlimMenuLayout::contains(layout.tracks[col],x,y)){
                        scrollbarColumn=col;break;
                    }
                    if (scrollbarColumn>=0) {
                        const auto thumb=SlimMenuLayout::scrollThumb(layout,scrollbarColumn,runtime.scrollY[scrollbarColumn]);
                        thumbGrab = SlimMenuLayout::contains(thumb, x, y) ? y - thumb.y : thumb.h / 2.0f;
                        draggingScrollbar = true;
                        dragScrollbar(y);
                    } else {
                        activate = hitButton(x, y);
                        if (MenuItem* item = buttonAt(menu, activate); item && audioSliderValue(*item, runtime, ctx)) {
                            selected = draggingSlider = activate;
                            sliderUsesTouch = false;
                            dragVolume(x);
                            activate = -1;
                        }
                    }
                }
                if (e.type == SDL_EVENT_MOUSE_MOTION && draggingScrollbar && pointer(e.motion.x, e.motion.y, false, x, y)) dragScrollbar(y);
                if (e.type == SDL_EVENT_MOUSE_MOTION && draggingSlider >= 0 && !sliderUsesTouch &&
                    pointer(e.motion.x, e.motion.y, false, x, y)) dragVolume(x);
                if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
                    draggingScrollbar = false;
                    if (!sliderUsesTouch) draggingSlider = -1;
                }
                if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                    draggingScrollbar = false;
                    touchActive = false;
                    draggingSlider = -1;
                    exitTouchActive = false;
                    sheetDrag=false;
                }
                // Drag the sheet header down to dismiss; scrolling content uses the normal touch handler.
                if(menu.sheetPercent && e.type==SDL_EVENT_FINGER_DOWN && !sheetDrag && !touchActive && !exitTouchActive &&
                    pointer(e.tfinger.x,e.tfinger.y,true,x,y) && !overExit(x,y) &&
                    SlimMenuLayout::contains({layout.panel.x,layout.panel.y,layout.panel.w,std::min(80,layout.panel.h)},x,y)) {
                    sheetDrag=true;sheetFinger=e.tfinger.fingerID;sheetStartX=x;sheetStartY=y;continue;
                }
                if(sheetDrag && (e.type==SDL_EVENT_FINGER_UP || e.type==SDL_EVENT_FINGER_CANCELED) && e.tfinger.fingerID==sheetFinger) {
                    sheetDrag=false;
                    if(e.type==SDL_EVENT_FINGER_UP && pointer(e.tfinger.x,e.tfinger.y,true,x,y) &&
                       QuickLaunch::swipeDown(x-sheetStartX,y-sheetStartY,28.f/layout.scale)) (void)navigateBack();
                    continue;
                }
                if (e.type == SDL_EVENT_FINGER_DOWN && !touchActive && !exitTouchActive &&
                    pointer(e.tfinger.x, e.tfinger.y, true, x, y) && overExit(x, y)) {
                    exitTouchActive = !menuNetworkBusy(runtime);
                    exitFinger = e.tfinger.fingerID;
                    continue;
                }
                if (exitTouchActive && (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) &&
                    e.tfinger.fingerID == exitFinger) {
                    exitTouchActive = false;
                    if (e.type == SDL_EVENT_FINGER_UP && pointer(e.tfinger.x, e.tfinger.y, true, x, y) && overExit(x, y)) {
                        const std::string before = currentMenu;
                        const auto result = navigateBack();
                        if (result != SlimMenuExit::Continue) return result;
                        if (currentMenu != before) goto next_menu;
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_FINGER_DOWN && !touchActive && pointer(e.tfinger.x, e.tfinger.y, true, x, y) &&
                    (overScrollingContent(x, y) || hitButton(x, y) >= 0)) {
                    touchColumn=SlimMenuLayout::scrollColumnAt(layout,x,y);
                    touchCanScroll=touchColumn>=0;
                    touchActive = true;
                    touchDragged = false;
                    trackedFinger = e.tfinger.fingerID;
                    touchStartX = x; touchStartY = y; touchStartScroll=touchCanScroll?runtime.scrollY[touchColumn]:0.f;
                    const int hit = hitButton(x, y);
                    if (MenuItem* item = buttonAt(menu, hit); item && audioSliderValue(*item, runtime, ctx)) {
                        selected = draggingSlider = hit;
                        sliderUsesTouch = true;
                        dragVolume(x);
                    }
                }
                if (touchActive && e.type == SDL_EVENT_FINGER_MOTION && e.tfinger.fingerID == trackedFinger &&
                    pointer(e.tfinger.x, e.tfinger.y, true, x, y)) {
                    if (std::abs(y - touchStartY) > 8.0f / layout.scale || std::abs(x - touchStartX) > 8.0f / layout.scale) touchDragged = true;
                    if (draggingSlider >= 0 && sliderUsesTouch) dragVolume(x);
                    else if (touchDragged && touchCanScroll) scrollTo(touchColumn,touchStartScroll + touchStartY - y);
                }
                if (touchActive && (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) && e.tfinger.fingerID == trackedFinger) {
                    if (draggingSlider >= 0 && sliderUsesTouch) {
                        if (e.type == SDL_EVENT_FINGER_UP && pointer(e.tfinger.x, e.tfinger.y, true, x, y)) dragVolume(x);
                        draggingSlider = -1;
                    } else if (e.type == SDL_EVENT_FINGER_UP && !touchDragged && pointer(e.tfinger.x, e.tfinger.y, true, x, y)) activate = hitButton(x, y);
                    touchActive = false;
                }
                if (activate >= 0) {
                    selected = activate;
                    if (activate == exitIndex) {
                        const std::string before = currentMenu;
                        const auto result = navigateBack();
                        if (result != SlimMenuExit::Continue) return result;
                        if (currentMenu != before) goto next_menu;
                        continue;
                    }
                    if (MenuItem* item = buttonAt(menu, selected)) {
                        runtime.buttonAnimations.activate(buttonItemIndex(menu, selected));
                        const std::string before = currentMenu;
                        const bool opensEditor = item->command == "create_level" || item->command == "edit_level" ||
                            item->command == "rename_level" || item->command == "resize_level";
                        if (opensEditor) {
                            restoreCommand = item->command;
                            restoreArgument = item->arg;
                            restoreLabel = item->label;
                        }
                        const SlimMenuExit exit = (item->command == "back" || (item->label == "Back" && (item->command == "menu" || item->command == "exit"))) ?
                            navigateBack() : execute(*item, runtime, ctx, currentMenu);
                        if (item->command == "account_login") {
                            selected = varIsTruthy("account_signed_in", runtime, ctx) ? 0 : 2;
                            inputBlockUntilTicks = SDL_GetTicks() + 250;
                        }
                        if (opensEditor) {
                            // Return to the menu and focused action that opened the editor,
                            // regardless of whether it saved or was cancelled.
                            if (item->command == "rename_level" || item->command == "resize_level")
                                restoreArgument = runtime.vars["detail_index"];
                            currentMenu = before;
                            restoreSelection = true;
                            inputBlockUntilTicks = SDL_GetTicks() + 250;
                        }
                        if (exit == SlimMenuExit::StartGame && ctx.session) {
                            ctx.session->menu = currentMenu;
                            ctx.session->vars = runtime.vars;
                            ctx.session->localLevels = runtime.localLevels;
                            ctx.session->localLevelsLoaded = runtime.localLevelsLoaded;
                            ctx.session->selected = selected;
                            ctx.session->scrollY = runtime.scrollY;
                        }
                        if (exit != SlimMenuExit::Continue) return exit;
                        if (runtime.vars.erase("__reload_menu") > 0 || currentMenu != before) {
                            goto next_menu;
                        }
                    }
                }
            }
            if(currentMenu=="settingscontrollerdiagnostics") {
                const bool held=InputSystem::testExitHeld();
                const auto now=SDL_GetTicks();
                if(!held){controllerExitArmed=true;controllerExitStarted=0;}
                else if(controllerExitArmed) {
                    if(!controllerExitStarted)controllerExitStarted=now;
                    if(now-controllerExitStarted>=2000) {
                        const auto result=navigateBack();
                        if(result!=SlimMenuExit::Continue)return result;
                        goto next_menu;
                    }
                }
            }
            // Drain input against the displayed recommendation snapshot first.
            // A timer/catalog change must never remap a row while a finger is
            // held down or an existing click/scroll gesture is still active.
            if(currentMenu=="quicklaunch" && !runtime.sheetClosingAt) {
                const bool interacting=touchActive||sheetDrag||exitTouchActive||draggingScrollbar||draggingSlider>=0||
                    (SDL_GetMouseState(nullptr,nullptr)&SDL_BUTTON_LMASK)!=0;
                const auto now=SDL_GetTicks();
                if(quickCatalogRefreshPending&&!interacting) {
                    // Loading or refreshing the catalog can insert/remove rows.
                    // Restore the existing non-recommendation focus by action.
                    if(const MenuItem* focused=buttonAt(menu,selected)) {
                        restoreCommand=focused->command;
                        restoreArgument=focused->arg;
                        restoreLabel=focused->label;
                        restoreSelection=true;
                    }
                    runtime.quickRotation.restartInterval(now);
                    goto next_menu;
                }
                if(quickOnlineEnabled(ctx)&&runtime.onlineCatalog&&
                    runtime.quickRotation.advanceIfDue(now,runtime.onlineCatalog->levels.size(),interacting))
                    goto next_menu;
            }
            presentMenuFrame(menu, runtime, ctx, selected, &layout);
            FrameRateCaps::wait(frameStartNs,ctx.renderFpsCap ? *ctx.renderFpsCap : 60);
        }
next_menu:
        continue;
    }
    return SlimMenuExit::Quit;
}

