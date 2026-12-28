#include "FrameRateCaps.h"
#include "PartialFrameBudget.h"
#include "SilentLoadingScreen.h"
#include "FeatureExperiments.h"
#include "UnifiedMenuStyle.h"
#include "SlimGameplayStyle.h"
#include "SlimFpsCounter.h"
#include "BossTeleport.h"
#include "BossFightRules.h"
#include "BossCameraOverride.h"
#include "SlimMenuSystem.h"
#include "IosQuickResume.h"
#include "IosAppSleep.h"
#include "MenuScriptTemplate.h"
#include "CoinLauncher.h"
#include "GameApp.h"
#include "ProcessEnvironment.h"
#include "EditionPolicy.h"
#include "NativeMods.h"
#include "GameLog.h"
#include "ScoreSystem.h"
#include <SDL3/SDL.h>
#include "WindowsGamePinning.h"
#include <SDL3_image/SDL_image.h>
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#endif
#include <charconv>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <cctype>
#include <unordered_map>
#include <unordered_set>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <array>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <limits>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <exception>
#include <cstdlib>
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif
#include <vector>
#include <fstream>
#if !defined(_WIN32)
#include <unistd.h>
#endif
#if defined(HAVE_CURL) && HAVE_CURL
#include <curl/curl.h>
#endif
#include "TileMap.h"
#include "WaterEffects.h"
#include "LevelLoader.h"
#include "LevelLoadSafety.h"
#include "LinuxVideoBackend.h"
#include <new>
#include <stdexcept>
#include "ObjectIds.h"
#include "CameraExclusion.h"
#include "CameraBounds.h"
#include "WrappedView.h"
#include "ShellChrakerRenderer.h"
#include "Shield.h"
#include "ShieldRenderer.h"
#include "CharacterRenderer.h"
#include "CharacterAttributes.h"
#include "CharacterHairCollision.h"
#include "CharacterHairInteraction.h"
#include "MovingPlatform.h"
#include "CyclingBlock.h"
#include "Bumper.h"
#include "Player.h"
#include "PlayerController.h"
#include "SimulationTiming.h"
#include "TextRenderer.h"
#include "LevelSelect.h"
#include "AssetPath.h"
#include "NetworkTransport.h"
#include "AndroidRetirement.h"
#include "NetworkTls.h"
#include "TouchPauseButton.h"
#include "TouchControlStyle.h"
#include "LevelManager.h"
#include "GameProgression.h"
#include "Achievements.h"
#include "DeferredAchievementSave.h"
#include "CampaignCoins.h"
#include "AchievementToast.h"
#include "LevelWrap.h"
#include "DebugFreeCamera.h"
#include "ObjectWrapping.h"
#include "LevelParameterObjects.h"
#include "EditorObjectTools.h"
#include "GameplayObjectIndex.h"
#include "FrontendMenu.h"
#include "ModalBackdrop.h"
#include "GameSupport.h"
#include "GraphicsRuntime.h"
#include "TileRendering.h"
#include "GeneratedTerrain.h"
#include "ButtonAnimation.h"
#include "PauseAudioSliders.h"
#include "MenuFocus.h"
#include "DeathAnimation.h"
#include "SignpostRendering.h"
#include "AsyncAssetLoader.h"
#include "ParallaxRenderer.h"
#include "BackgroundCamera.h"
#include "CrashReporter.h"
#include "SecretSave.h"
#include "LocalSaveBackup.h"
#include "UpdateWelcome.h"
#include "GameSandbox.h"
#include "SandboxUpdates.h"
#include "SandboxPointers.h"
#include "AudioSystem.h"
#include "SoundEvents.h"
#include "InputSystem.h"
#include "Platform.h"
#include "UiScale.h"
#include "LevelListPagination.h"
#include "World3PatternBackground.h"
#include "BuildInfo.h"
#include "ExperimentPolicy.h"
#include "UpdateManifest.h"

namespace {
// Bumper and fast-travel triggers sit slightly inside their 32-pixel blocks.
constexpr float kTriggerHitboxInset = 2.0f;
constexpr float kTriggerHitboxSize = 32.0f - 2.0f * kTriggerHitboxInset;

static void setEnvCompat(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    setenv(name, value ? value : "", 1);
#endif
}

static void unsetEnvCompat(const char* name) {
#if defined(_WIN32)
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

#if defined(_WIN32)
static std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (needed <= 0) return std::wstring(text.begin(), text.end());
    std::wstring out((size_t)needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), needed);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

static std::wstring quoteWindowsArg(const std::wstring& value) {
    std::wstring out = L"\"";
    int backslashes = 0;
    for (wchar_t ch : value) {
        if (ch == L'\\') {
            ++backslashes;
            continue;
        }
        if (ch == L'"') {
            out.append((size_t)backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
            continue;
        }
        if (backslashes > 0) {
            out.append((size_t)backslashes, L'\\');
            backslashes = 0;
        }
        out.push_back(ch);
    }
    if (backslashes > 0) out.append((size_t)backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

static bool isDebuggerAttachedToGameProcess() {
    if (IsDebuggerPresent()) return true;
    BOOL debuggerPresent = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &debuggerPresent) && debuggerPresent) {
        return true;
    }
    return false;
}
#elif defined(__ANDROID__)
static bool isDebuggerAttachedToGameProcess() {
    // APK variants can share Release-built native libraries, so NDEBUG does not
    // identify a debug APK. Read the Java build flag once for this process.
    static const bool debugBuild = [] {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) return false;
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return false;
        jclass activityClass = env->GetObjectClass(activity);
        jmethodID method = activityClass
            ? env->GetStaticMethodID(activityClass, "isDebugBuild", "()Z") : nullptr;
        const bool enabled = method && env->CallStaticBooleanMethod(activityClass, method) == JNI_TRUE;
        const bool failed = env->ExceptionCheck();
        if (failed) env->ExceptionClear();
        if (activityClass) env->DeleteLocalRef(activityClass);
        env->DeleteLocalRef(activity);
        return enabled && !failed;
    }();
    return debugBuild;
}
#else
static bool isDebuggerAttachedToGameProcess() {
    return false;
}
#endif

#if defined(HAVE_CURL) && HAVE_CURL
struct CurlRuntime {
    CurlRuntime() {
        const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
        initialized = (rc == CURLE_OK);
        if (!initialized) {
            SDL_Log("NET: curl_global_init failed rc=%d", (int)rc);
        }
    }

    ~CurlRuntime() {
        if (initialized) {
            curl_global_cleanup();
        }
    }

    bool initialized = false;
};
#endif
} // namespace

int RunGameApp(int argc, char** argv) {
    CrashReporter::start();
#if defined(HAVE_CURL) && HAVE_CURL
    [[maybe_unused]] CurlRuntime curlRuntime;
#endif
    NetworkRuntime networkRuntime;
    bool enableGameLog = false;
    bool allowDevTools = false;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (!arg) continue;
        if (std::strcmp(arg, "--enable-game-log") == 0 ||
            std::strcmp(arg, "--enable-gamelog") == 0) {
            enableGameLog = true;
        }
        if (std::strcmp(arg, "--enable-dev-tools") == 0 ||
            std::strcmp(arg, "--enable-devtools") == 0) {
            allowDevTools = true;
        }
    }
    bool saveLogcatToFile = false;
    GraphicsRuntime graphics;
    const std::string earlySaveRoot = GetAppSaveRootPath();
    try {
        const auto path = earlySaveRoot.empty() ? std::filesystem::path(Edition::lite ? "client_settings_lite.json" : "client_settings.json") :
            std::filesystem::u8path(earlySaveRoot) / "client_settings.json";
        std::ifstream settings(path); nlohmann::json document;
        const std::filesystem::path legacy = Edition::lite ? "client_settings_lite.json" : "client_settings.json";
        if (!settings && path != legacy) { settings.clear(); settings.open(legacy); }
        if (settings) {
            settings >> document;
            // GPU selection is needed before SDL initializes any graphics driver.
            if (document.is_object()) {
                const auto display = document.contains("settings") && document["settings"].is_object() ?
                    document["settings"].value("display", nlohmann::json::object()) : nlohmann::json::object();
                if (display.is_object() && display.contains("graphics_device") && display["graphics_device"].is_string())
                    graphics.state.load(display["graphics_device"].get<std::string>());
                if (document.contains("graphics_device") && document["graphics_device"].is_string())
                    graphics.state.load(document["graphics_device"].get<std::string>());
            }
            UiScale::preferences = {
                UiScale::savedPercent(document.value("ui_scale_percent",100),document.contains("ui_layout_version")),
                UiScale::clampEdgePadding(document.value("ui_edge_padding",0)),
                UiScale::clampMenuPadding(document.value("ui_menu_padding",0))};
            if (document.contains("logging") && document["logging"].is_object()) {
                enableGameLog = enableGameLog || document["logging"].value("game_log_enabled", false);
                saveLogcatToFile = document["logging"].value("save_logcat_to_file", false);
            }
        }
    } catch (...) {}
    graphics.prepareBeforeVideo();
    GameLog gameLog(earlySaveRoot, enableGameLog);
    const std::string buildUuid = makeBuildUuid();
    auto reportStartupError = [](const char* title, const std::string& msg, SDL_Window* parent) {
#if PLATFORMER_MOBILE
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "%s: %s", title, msg.c_str());
#else
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, msg.c_str(), parent);
#endif
    };
    SDL_SetHint("SDL_RENDER_SCALE_QUALITY", "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    auto sdlErr = []() -> std::string {
        const char* e = SDL_GetError();
        if (e && *e) return std::string(e);
        return "unknown error";
    };
    std::ofstream startupLog;
    if (enableGameLog) {
        startupLog.open("build/startup.log", std::ios::app);
    }
    auto logStartup = [&](const std::string& line) {
        if (!enableGameLog) return;
        SDL_Log("%s", line.c_str());
        if (startupLog.is_open()) startupLog << line << "\n";
    };
    if (enableGameLog) {
        logStartup("=== startup begin ===");
    }
    auto envOrUnset = [](const char* name) -> std::string {
        const auto value = ProcessEnvironment::get(name);
        return value.empty() ? std::string("<unset>") : value;
    };
    auto configuredAudioDriver = [&]() -> std::string {
        const char* hintDriver = SDL_GetHint(SDL_HINT_AUDIO_DRIVER);
        if (hintDriver && *hintDriver) return std::string(hintDriver);
        const std::string modernEnv = envOrUnset("SDL_AUDIO_DRIVER");
        if (modernEnv != "<unset>") return modernEnv;
        const std::string legacyEnv = envOrUnset("SDL_AUDIODRIVER");
        if (legacyEnv != "<unset>") return legacyEnv;
        return "<unset>";
    };
    auto applyAudioDriverSelection = [&](const char* driver) {
        if (driver && *driver) {
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, driver);
            setEnvCompat("SDL_AUDIO_DRIVER", driver);
            setEnvCompat("SDL_AUDIODRIVER", driver); // Legacy compatibility.
            return;
        }
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
        unsetEnvCompat("SDL_AUDIO_DRIVER");
        unsetEnvCompat("SDL_AUDIODRIVER");
    };
    struct InitAttempt {
        const char* label;
        const char* videoDriver; // nullptr means keep current env
        Uint32 flags;
    };
    auto hasDriver = [](const char* name, int count, auto getDriver) {
        for (int i = 0; i < count; ++i) {
            const char* driver = getDriver(i);
            if (driver && std::strcmp(driver, name) == 0) return true;
        }
        return false;
    };
    auto listDrivers = [](int count, auto getDriver) -> std::string {
        std::string out;
        for (int i = 0; i < count; ++i) {
            const char* driver = getDriver(i);
            if (!driver) continue;
            if (!out.empty()) out += ", ";
            out += driver;
        }
        if (out.empty()) out = "<none>";
        return out;
    };
    auto hasVideoDriver = [&](const char* name) {
        return hasDriver(name, SDL_GetNumVideoDrivers(), SDL_GetVideoDriver);
    };
    auto hasAudioDriver = [&](const char* name) {
        return hasDriver(name, SDL_GetNumAudioDrivers(), SDL_GetAudioDriver);
    };
    auto listVideoDrivers = [&]() {
        return listDrivers(SDL_GetNumVideoDrivers(), SDL_GetVideoDriver);
    };
    auto listAudioDrivers = [&]() {
        return listDrivers(SDL_GetNumAudioDrivers(), SDL_GetAudioDriver);
    };
    std::vector<InitAttempt> attempts;
    const bool hasExplicitAudioEnv = configuredAudioDriver() != "<unset>";
    if (!hasExplicitAudioEnv) {
        const char* preselectedAudio = nullptr;
#if defined(__ANDROID__)
        if (hasAudioDriver("aaudio")) preselectedAudio = "aaudio";
        else if (hasAudioDriver("openslES")) preselectedAudio = "openslES";
#elif PLATFORMER_IOS
        if (hasAudioDriver("coreaudio")) preselectedAudio = "coreaudio";
#elif defined(_WIN32)
        if (hasAudioDriver("wasapi")) preselectedAudio = "wasapi";
        else if (hasAudioDriver("directsound")) preselectedAudio = "directsound";
        else if (hasAudioDriver("xaudio2")) preselectedAudio = "xaudio2";
#else
        if (hasAudioDriver("pulseaudio")) preselectedAudio = "pulseaudio";
        else if (hasAudioDriver("pipewire")) preselectedAudio = "pipewire";
        else if (hasAudioDriver("alsa")) preselectedAudio = "alsa";
        else if (hasAudioDriver("sndio")) preselectedAudio = "sndio";
        else if (hasAudioDriver("dummy")) preselectedAudio = "dummy";
#endif
        if (preselectedAudio) {
            applyAudioDriverSelection(preselectedAudio);
            logStartup(std::string("audio preselect: ") + preselectedAudio);
        }
    }
#if defined(__linux__) && !defined(__ANDROID__)
    const auto modernVideo=envOrUnset("SDL_VIDEO_DRIVER");
    const auto legacyVideo=envOrUnset("SDL_VIDEODRIVER");
    const auto choice=LinuxVideoBackend::plan(
        modernVideo=="<unset>"?"":modernVideo,legacyVideo=="<unset>"?"":legacyVideo,
        envOrUnset("XDG_SESSION_TYPE"),envOrUnset("WAYLAND_DISPLAY")!="<unset>",
        envOrUnset("DISPLAY")!="<unset>",hasVideoDriver("wayland"),hasVideoDriver("x11"));
    for (const auto& driver:choice) {
        const char* name=driver.empty()?nullptr:driver.c_str();
        attempts.push_back({"video only",name,SDL_INIT_VIDEO});
    }
#else
    attempts.push_back({"video only (env defaults)", nullptr, SDL_INIT_VIDEO});
    const bool hasX11 = !envOrUnset("DISPLAY").empty() && envOrUnset("DISPLAY") != "<unset>";
    const bool hasWayland = !envOrUnset("WAYLAND_DISPLAY").empty() && envOrUnset("WAYLAND_DISPLAY") != "<unset>";
    const bool canX11 = hasX11 && hasVideoDriver("x11");
    const bool canWayland = hasWayland && hasVideoDriver("wayland");
    const std::string sessionType = envOrUnset("XDG_SESSION_TYPE");
    const bool preferWayland = canWayland && (sessionType == "wayland" || !canX11);
    auto pushWaylandAttempts = [&attempts]() {
        attempts.push_back({"video only (wayland)", "wayland", SDL_INIT_VIDEO});
    };
    auto pushX11Attempts = [&attempts]() {
        attempts.push_back({"video only (x11)", "x11", SDL_INIT_VIDEO});
    };
    if (preferWayland) {
        if (canWayland) pushWaylandAttempts();
        if (canX11) pushX11Attempts();
    } else {
        if (canX11) pushX11Attempts();
        if (canWayland) pushWaylandAttempts();
    }
    if (hasVideoDriver("offscreen")) {
        attempts.push_back({"video only (offscreen)", "offscreen", SDL_INIT_VIDEO});
    }
    if (hasVideoDriver("dummy")) {
        attempts.push_back({"video only (dummy)", "dummy", SDL_INIT_VIDEO});
    }

#endif
    bool sdlOk = false;
    std::string initTrace;
    const std::string initialVideoEnv = envOrUnset("SDL_VIDEODRIVER");
    const std::string initialModernVideoEnv = envOrUnset("SDL_VIDEO_DRIVER");
    const std::string initialAudioEnv = configuredAudioDriver();
    for (const auto& a : attempts) {
        if (SDL_WasInit(0)) SDL_Quit();
        // Keep OS-native joystick backends and SDL HID support available.
        // Default priority respects explicit user/environment overrides.
        SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI, "1", SDL_HINT_DEFAULT);
        SDL_SetHintWithPriority(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "1", SDL_HINT_DEFAULT);
#if PLATFORMER_IOS
        SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_MFI, "1", SDL_HINT_DEFAULT);
#endif
#if PLATFORMER_MOBILE
        SDL_SetHintWithPriority(SDL_HINT_TV_REMOTE_AS_JOYSTICK, "0", SDL_HINT_DEFAULT);
#endif
#if defined(__linux__) && !defined(__ANDROID__)
        // SDL3 reads SDL_VIDEO_DRIVER, not only SDL2's legacy spelling.
        if (a.videoDriver) {
            SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,a.videoDriver,SDL_HINT_OVERRIDE);
            setEnvCompat("SDL_VIDEO_DRIVER",a.videoDriver);
            setEnvCompat("SDL_VIDEODRIVER",a.videoDriver);
        } else {
            SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
            unsetEnvCompat("SDL_VIDEO_DRIVER");
            unsetEnvCompat("SDL_VIDEODRIVER");
        }
        SDL_Log("Trying Linux video driver: %s",a.videoDriver?a.videoDriver:"auto");
#else
        if (a.videoDriver) setEnvCompat("SDL_VIDEODRIVER", a.videoDriver);
        else if (initialVideoEnv != "<unset>") setEnvCompat("SDL_VIDEODRIVER", initialVideoEnv.c_str());
        else unsetEnvCompat("SDL_VIDEODRIVER");
#endif
        if (initialAudioEnv != "<unset>") applyAudioDriverSelection(initialAudioEnv.c_str());
        else applyAudioDriverSelection(nullptr);
#if PLATFORMER_IOS
        // SDL's default playback session mixes with other apps. Explicit
        // "playback" disables MixWithOthers and interrupts background audio.
        SDL_ResetHint(SDL_HINT_AUDIO_CATEGORY);
#endif
        if (SDL_Init(a.flags)) {
            initTrace += std::string(a.label) + ": ok\n";
            logStartup(std::string("init attempt: ") + a.label + " -> ok");
            sdlOk = true;
            break;
        }
        const std::string err = sdlErr();
        initTrace += std::string(a.label) + ": " + err + "\n";
        logStartup(std::string("init attempt: ") + a.label + " -> " + err);
    }
    if (!sdlOk) {
        std::string msg = "SDL_Init failed.\n";
        msg += initTrace;
        msg += "DISPLAY=" + envOrUnset("DISPLAY") + "\n";
        msg += "WAYLAND_DISPLAY=" + envOrUnset("WAYLAND_DISPLAY") + "\n";
        msg += "XDG_RUNTIME_DIR=" + envOrUnset("XDG_RUNTIME_DIR") + "\n";
        msg += "available_video_drivers=" + listVideoDrivers() + "\n";
        msg += "SDL_VIDEO_DRIVER=" + initialModernVideoEnv + "\n";
        msg += "SDL_VIDEODRIVER=" + initialVideoEnv + "\n";
        msg += "SDL_AUDIO_DRIVER=" + envOrUnset("SDL_AUDIO_DRIVER") + "\n";
        msg += "SDL_AUDIODRIVER=" + envOrUnset("SDL_AUDIODRIVER") + "\n";
        msg += "SDL_HINT_AUDIO_DRIVER=" + configuredAudioDriver();
        logStartup("init failed");
        logStartup(msg);
        reportStartupError("SDL Init Error", msg, nullptr);
        CrashReporter::stop();
        return 1;
    }
    logStartup("SDL_Init completed");
    auto tryAudioInit = [&](const char* label, const char* forcedDriver) -> bool {
        // Only quit the audio subsystem if it was previously initialised.
        // Calling SDL_QuitSubSystem(SDL_INIT_AUDIO) unconditionally before the
        // first SDL_InitSubSystem call can crash on Android's JNI audio bridge.
        if (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        if (forcedDriver && *forcedDriver) applyAudioDriverSelection(forcedDriver);
        else if (initialAudioEnv != "<unset>") applyAudioDriverSelection(initialAudioEnv.c_str());
        else applyAudioDriverSelection(nullptr);
        if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            const char* active = SDL_GetCurrentAudioDriver();
            if (forcedDriver && *forcedDriver && active && std::strcmp(active, forcedDriver) != 0) {
                logStartup(std::string("audio init attempt (") + label + "): mismatch active=" + active + " expected=" + forcedDriver);
                return false;
            }
            logStartup(std::string("audio init attempt (") + label + "): ok");
            return true;
        }
        const std::string err = sdlErr();
        logStartup(std::string("audio init attempt (") + label + ") failed: " + err);
        if ((forcedDriver && *forcedDriver && std::strcmp(forcedDriver, "dummy") != 0) &&
            err.find("Pipewire: Failed to connect hotplug detection context") != std::string::npos) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            applyAudioDriverSelection("dummy");
            if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
                const char* active = SDL_GetCurrentAudioDriver();
                if (active && std::strcmp(active, "dummy") == 0) {
                    logStartup(std::string("audio init fallback (") + label + " -> dummy): ok");
                    return true;
                }
                logStartup(std::string("audio init fallback (") + label + " -> dummy): mismatch active=" +
                           (active ? active : "<none>") + " expected=dummy");
            } else {
                logStartup(std::string("audio init fallback (") + label + " -> dummy) failed: " + sdlErr());
            }
        }
        return false;
    };
    auto isGoodAudioDriver = [](const char* driver) -> bool {
        if (!driver) return false;
#if defined(__ANDROID__)
        return std::strcmp(driver, "dummy") != 0;
#elif PLATFORMER_IOS
        return std::strcmp(driver, "coreaudio") == 0;
#elif defined(_WIN32)
        return std::strcmp(driver, "wasapi") == 0 ||
               std::strcmp(driver, "directsound") == 0 ||
               std::strcmp(driver, "xaudio2") == 0;
#else
        return std::strcmp(driver, "pipewire") == 0 ||
               std::strcmp(driver, "pulseaudio") == 0 ||
               std::strcmp(driver, "alsa") == 0 ||
               std::strcmp(driver, "sndio") == 0;
#endif
    };
    bool audioReady = false;
    if (hasExplicitAudioEnv) {
        audioReady = tryAudioInit("env default", nullptr);
    } else {
#if defined(__ANDROID__)
        if (!audioReady) audioReady = tryAudioInit("env default", nullptr);
        if (!audioReady && hasAudioDriver("aaudio")) audioReady = tryAudioInit("aaudio", "aaudio");
        if (!audioReady && hasAudioDriver("openslES")) audioReady = tryAudioInit("openslES", "openslES");
        if (!audioReady && hasAudioDriver("dummy")) audioReady = tryAudioInit("dummy", "dummy");
#elif PLATFORMER_IOS
        if (hasAudioDriver("coreaudio")) audioReady = tryAudioInit("coreaudio", "coreaudio");
        if (!audioReady) audioReady = tryAudioInit("env default", nullptr);
        if (!audioReady && hasAudioDriver("dummy")) audioReady = tryAudioInit("dummy", "dummy");
#elif defined(_WIN32)
        if (hasAudioDriver("wasapi")) audioReady = tryAudioInit("wasapi", "wasapi");
        if (!audioReady && hasAudioDriver("directsound")) audioReady = tryAudioInit("directsound", "directsound");
        if (!audioReady && hasAudioDriver("xaudio2")) audioReady = tryAudioInit("xaudio2", "xaudio2");
        if (!audioReady) audioReady = tryAudioInit("env default", nullptr);
        if (!audioReady && hasAudioDriver("dummy")) audioReady = tryAudioInit("dummy", "dummy");
#else
        if (hasAudioDriver("pipewire")) audioReady = tryAudioInit("pipewire", "pipewire");
        if (!audioReady && hasAudioDriver("pulseaudio")) audioReady = tryAudioInit("pulseaudio", "pulseaudio");
        if (!audioReady) audioReady = tryAudioInit("env default", nullptr);
        if (!audioReady && hasAudioDriver("alsa")) audioReady = tryAudioInit("alsa", "alsa");
        if (!audioReady && hasAudioDriver("sndio")) audioReady = tryAudioInit("sndio", "sndio");
        if (!audioReady && hasAudioDriver("dummy")) audioReady = tryAudioInit("dummy", "dummy");
#endif
    }
    if (!audioReady) {
        logStartup("audio init failed for all attempted drivers");
    } else {
        const char* active = SDL_GetCurrentAudioDriver();
        if (!isGoodAudioDriver(active)) {
            logStartup(std::string("audio override: active driver '") + (active ? active : "<none>") + "' is not preferred");
            bool overridden = false;
#if defined(__ANDROID__)
            if (hasAudioDriver("aaudio")) overridden = tryAudioInit("override aaudio", "aaudio");
            if (!overridden && hasAudioDriver("openslES")) overridden = tryAudioInit("override openslES", "openslES");
#elif PLATFORMER_IOS
            if (hasAudioDriver("coreaudio")) overridden = tryAudioInit("override coreaudio", "coreaudio");
#elif defined(_WIN32)
            if (hasAudioDriver("wasapi")) overridden = tryAudioInit("override wasapi", "wasapi");
            if (!overridden && hasAudioDriver("directsound")) overridden = tryAudioInit("override directsound", "directsound");
            if (!overridden && hasAudioDriver("xaudio2")) overridden = tryAudioInit("override xaudio2", "xaudio2");
            if (!overridden && hasAudioDriver("dummy")) overridden = tryAudioInit("override dummy", "dummy");
#else
            if (hasAudioDriver("pipewire")) overridden = tryAudioInit("override pipewire", "pipewire");
            if (!overridden && hasAudioDriver("pulseaudio")) overridden = tryAudioInit("override pulseaudio", "pulseaudio");
            if (!overridden && hasAudioDriver("dummy")) overridden = tryAudioInit("override dummy", "dummy");
#endif
            if (!overridden) {
                logStartup("audio override: no preferred driver override succeeded");
                (void)tryAudioInit("restore env default", nullptr);
            } else {
                logStartup(std::string("audio override: switched to ") +
                           (SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "<none>"));
            }
        }
    }
    logStartup(std::string("SDL drivers: video=") +
               (SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "<none>") +
               " audio=" +
               (SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "<none>"));
    logStartup(std::string("audio drivers available: ") + listAudioDrivers());
    logStartup(std::string("active audio driver: ") +
               (SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "<none>"));
    if (!InitTextRenderer()) {
        SDL_Log("Failed to initialize text renderer with assets/Fonts/Main.ttf");
    }
    AudioSystem audio;
    audio.setLoading(PLATFORMER_IOS);
    audio.setLoopingEnabled(true);
    bool audioRecoveryEnabled = true;
    int audioRecoverFailures = 0;
    constexpr int kMaxAudioRecoverFailures = 3;
    const bool audioInitializedAtStartup = audio.initialize();
    if (!audioInitializedAtStartup) {
        const char* startupAudioDriver = SDL_GetCurrentAudioDriver();
        if (!isGoodAudioDriver(startupAudioDriver)) {
            SDL_Log("audio: disabling runtime recovery because no preferred audio backend is active");
            audioRecoveryEnabled = false;
        }
    }
    InputSystem input;
    int kBaseScreenW = 1920;
    int kBaseScreenH = 1080;
    int detectedDisplayW = 0;
    int detectedDisplayH = 0;
    {
        const SDL_DisplayID primaryDisplay = SDL_GetPrimaryDisplay();
        const SDL_DisplayMode* displayMode = nullptr;
        if (primaryDisplay != 0) {
            displayMode = SDL_GetCurrentDisplayMode(primaryDisplay);
            if (!displayMode) displayMode = SDL_GetDesktopDisplayMode(primaryDisplay);
        }
        if (displayMode && displayMode->w > 0 && displayMode->h > 0) {
            detectedDisplayW = displayMode->w;
            detectedDisplayH = displayMode->h;
            float aspect = (float)displayMode->w / (float)displayMode->h;
            // Clamp to practical gameplay targets: 4:3 .. 32:9.
            aspect = std::clamp(aspect, 4.0f / 3.0f, 32.0f / 9.0f);
            kBaseScreenH = 1080;
            kBaseScreenW = std::max(1280, (int)std::lround((float)kBaseScreenH * aspect));
            if ((kBaseScreenW & 1) != 0) ++kBaseScreenW;
            SDL_Log("Adaptive aspect target: %dx%d (display %dx%d)", kBaseScreenW, kBaseScreenH, displayMode->w, displayMode->h);
        }
    }
    // Smaller canvases use a smaller world scale while retaining native targets.
    float kGameplayZoom = 3.0f * UiScale::menuScreenMultiplier(kBaseScreenW, kBaseScreenH);
    int kGameplayViewW = std::max(1, (int)std::lround((float)kBaseScreenW / kGameplayZoom));
    int kGameplayViewH = std::max(1, (int)std::lround((float)kBaseScreenH / kGameplayZoom));

    int startupWindowW = kBaseScreenW;
    int startupWindowH = kBaseScreenH;
    if (detectedDisplayW > 0 && detectedDisplayH > 0) {
        const int maxW = std::max(960, detectedDisplayW - 120);
        const int maxH = std::max(540, detectedDisplayH - 120);
        const float sx = (float)maxW / (float)kBaseScreenW;
        const float sy = (float)maxH / (float)kBaseScreenH;
        const float s = std::min(1.0f, std::min(sx, sy));
        startupWindowW = std::max(960, (int)std::lround((float)kBaseScreenW * s));
        startupWindowH = std::max(540, (int)std::lround((float)kBaseScreenH * s));
    }

    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    FeatureExperiments::beginSession();
    UnifiedMenu::setEnabled(FeatureExperiments::enabledCached(FeatureExperiments::unifiedMenus));
    const bool slimStartup=FeatureExperiments::enabledCached(FeatureExperiments::slimStartup);
    const bool slimLoading=FeatureExperiments::enabledCached(FeatureExperiments::slimLoading);
    const bool slimLevelIntro=FeatureExperiments::enabledCached(FeatureExperiments::slimLevelIntro);
    const bool slimGameplayHud=FeatureExperiments::enabledCached(FeatureExperiments::slimGameplayHud);
    const bool deadlinePartialFrames=FeatureExperiments::enabledCached(FeatureExperiments::deadlinePartialFrames);
    float startupProgress01 = 0.05f;
    bool startupLoadingVisible = true;
    auto renderStartupLoading = [&]() {
        if (!slimStartup || !startupLoadingVisible || !win || !ren) return;
        DrawSilentLoadingScreen(ren,"Preparing game...",true,startupProgress01,Edition::name);
    };
    auto setStartupProgress = [&](float progress01) {
        startupProgress01 = std::clamp(progress01, 0.0f, 1.0f);
        renderStartupLoading();
    };
    auto finishStartupLoading = [&]() {
        startupProgress01 = 1.0f;
        renderStartupLoading();
        startupLoadingVisible = false;
    };

    const SDL_WindowFlags displayFlags = PLATFORMER_IOS ? SDL_WINDOW_HIGH_PIXEL_DENSITY : 0;
#if defined(__linux__) && !defined(__ANDROID__)
    SDL_Log("Linux video backend: %s", SDL_GetCurrentVideoDriver()?SDL_GetCurrentVideoDriver():"unknown");
#endif
    const SDL_ScaleMode canvasScaleMode = PLATFORMER_IOS ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR;
    win = SDL_CreateWindow(Edition::name, startupWindowW, startupWindowH, SDL_WINDOW_RESIZABLE | displayFlags);
    if (!win) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateWindow(resizable) failed: %s", SDL_GetError());
        win = SDL_CreateWindow(Edition::name, startupWindowW, startupWindowH, displayFlags);
    }
    if (!win) {
        reportStartupError("Window Error", std::string("SDL_CreateWindow failed: ") + SDL_GetError(), nullptr);
        ShutdownTextRenderer();
        CrashReporter::stop();
        SDL_Quit();
        return 1;
    }
    input.scanConnected();
    {
        InputSystem::DetectionEvent ev;
        while (input.pollDetectionEvent(ev)) {
            const char* typeStr = (ev.type == InputSystem::DetectionEvent::Type::Connected) ? "connected" : "disconnected";
            SDL_Log("controller %s: id=%d name=\"%s\" connected=%d", typeStr, (int)ev.id, ev.name.c_str(), ev.connectedCount);
        }
        if (input.hasGamepad()) {
            const char* name = input.activeGamepadName();
            SDL_Log("active controller: %s", name ? name : "<unnamed>");
        } else {
            SDL_Log("active controller: <none>");
        }
    }
    DisableGameWindowPinning(win);
#if !PLATFORMER_MOBILE
    if (Edition::lite) {
        if (SDL_Surface* icon = IMG_Load(ResolveAssetPath("assets/icons/lite.png").c_str())) {
            SDL_SetWindowIcon(win, icon);
            SDL_DestroySurface(icon);
        }
    }
#endif
    setStartupProgress(0.18f);
    auto applyFullscreen = [&](bool enabled) -> bool {
        static int restoreX = SDL_WINDOWPOS_CENTERED;
        static int restoreY = SDL_WINDOWPOS_CENTERED;
        static int restoreW = startupWindowW;
        static int restoreH = startupWindowH;
        const bool currentlyFullscreen = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
        if (enabled && !currentlyFullscreen) {
            SDL_GetWindowPosition(win, &restoreX, &restoreY);
            SDL_GetWindowSize(win, &restoreW, &restoreH);
        }
        if (!SDL_SetWindowFullscreen(win, enabled)) {
            SDL_Log("Could not set fullscreen=%d: %s", enabled ? 1 : 0, SDL_GetError());
            return false;
        }
        if (!enabled) {
            if (restoreW <= 0 || restoreH <= 0) {
                restoreW = startupWindowW;
                restoreH = startupWindowH;
            }
            SDL_SetWindowSize(win, restoreW, restoreH);
            // Wayland deliberately leaves global window placement to its compositor.
            const char* driver=SDL_GetCurrentVideoDriver();
            if(!driver || std::strcmp(driver,"wayland")!=0)SDL_SetWindowPosition(win, restoreX, restoreY);
        }
        return true;
    };

    ren = graphics.create(win);
    if (!ren) {
        reportStartupError("Renderer Error", std::string("SDL_CreateRenderer failed: ") + SDL_GetError(), win);
        SDL_DestroyWindow(win);
        ShutdownTextRenderer();
        CrashReporter::stop();
        SDL_Quit();
        return 1;
    }
    SDL_Log("Window and renderer created");
    networkRuntime.setWindow(win, ren);
    const auto networkMenuScript = MenuScript::view(ReadTextFile("assets/menus/networkbusy.menu"));
    networkRuntime.connectingLabel = networkMenuScript.title;
    networkRuntime.cancellingLabel = networkMenuScript.text("cancelling");
    networkRuntime.cancelHint = networkMenuScript.text("cancel_hint");
    setStartupProgress(0.30f);
#if PLATFORMER_IOS
    // SDL's high-density window size is in physical display pixels.
    getWindowSizeInPixelsCompat(win, kBaseScreenW, kBaseScreenH);
    kBaseScreenW = std::max(1, kBaseScreenW);
    kBaseScreenH = std::max(1, kBaseScreenH);
    kGameplayZoom = 3.0f * UiScale::menuScreenMultiplier(kBaseScreenW, kBaseScreenH);
    kGameplayViewW = std::max(1, (int)std::lround(kBaseScreenW / kGameplayZoom));
    kGameplayViewH = std::max(1, (int)std::lround(kBaseScreenH / kGameplayZoom));
#endif
    SDL_Texture* gameTarget = SDL_CreateTexture(
        ren,
        SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET,
        kBaseScreenW, kBaseScreenH
    );
    SDL_Texture* worldTarget = SDL_CreateTexture(
        ren,
        SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET,
        kBaseScreenW, kBaseScreenH
    );
    if (!gameTarget || !worldTarget) {
        reportStartupError("Render Target Error", std::string("SDL_CreateTexture failed: ") + SDL_GetError(), win);
        if (worldTarget) SDL_DestroyTexture(worldTarget);
        if (gameTarget) SDL_DestroyTexture(gameTarget);
        SDL_DestroyRenderer(ren);
        graphics.release();
        SDL_DestroyWindow(win);
        ShutdownTextRenderer();
        CrashReporter::stop();
        SDL_Quit();
        return 1;
    }
    setStartupProgress(0.40f);
    WaterEffects waterEffects;
    SDL_SetTextureScaleMode(worldTarget, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureScaleMode(gameTarget, canvasScaleMode);
    SDL_Window* debugWin = nullptr;
    SDL_Renderer* debugRen = nullptr;
    bool showDetailedDebugger = false;
    std::array<float, 240> frameMsHistory{};
    std::array<float, 240> memRssHistory{};
    int frameMsHistoryHead = 0;

    nlohmann::json texJson;
    {
        const std::string text = ReadTextFile("assets/textures.json");
        if (!text.empty()) {
            try { texJson = nlohmann::json::parse(text); } catch (...) { texJson = nlohmann::json(); }
        }
    }
    auto texPath = [&](const std::string& section, const std::string& key, const std::string& fallback) -> std::string {
        if (texJson.contains(section) && texJson[section].is_object()) {
            const auto& t = texJson[section];
            if (t.contains(key) && t[key].is_string()) return t[key].get<std::string>();
        }
        return fallback;
    };

    SDL_Texture* pauseTex = nullptr;
    std::unordered_map<std::string, Frame> pauseFrames;

    GeneratedTerrain generatedTerrain;
    SDL_Texture* blocksTex = nullptr;
    std::vector<FrameEntry> blocksFrameList;
    std::unordered_map<std::string, Frame> blocksFrameByName;
    std::vector<const Frame*> blocksFrameById;
    const Frame* cycleFrames[8]{};
    const Frame* world3PatternFrames[10]{};

    SDL_Texture* bgTexWorld1 = nullptr;
    SDL_Texture* bgTexWorld2 = nullptr;
    SDL_Texture* bgTexWorld4 = nullptr;
    SDL_Texture* bgTexWorld5 = nullptr;
    SDL_Texture* bgTexWorld6 = nullptr;
    int bgWorldIdForLoad = 0; // which world's bg sheet to load; set before calling loadGameplayAssets()
    std::unordered_map<std::string, Frame> bgFrameByNameWorld1;
    std::unordered_map<std::string, Frame> bgFrameByNameWorld2;
    std::unordered_map<std::string, Frame> bgFrameByNameWorld4;
    std::unordered_map<std::string, Frame> bgFrameByNameWorld5;
    std::unordered_map<std::string, Frame> bgFrameByNameWorld6;
    std::vector<Frame> bgFrameListWorld1;
    std::vector<Frame> bgFrameListWorld2;
    std::vector<Frame> bgFrameListWorld4;
    std::vector<Frame> bgFrameListWorld5;
    std::vector<Frame> bgAnimFramesWorld6;
    AsyncAssetLoader gameplayAssetLoader;
    bool gameplayAssetsLoaded = false;
    bool assetLoadCanceled = false;
    auto assetRequest = [](const std::string& image, const std::string& plist, bool colorKey = false) {
        return AssetRequest{ResolveAssetPath(image), ResolveAssetPath(plist), colorKey};
    };
    auto decodeAsset = [](const AssetRequest& request) {
        PreparedAsset asset;
        asset.surface.reset(IMG_Load(request.imagePath.c_str()));
        if (asset.surface && request.colorKey) {
            SDL_SetColorKey(asset.surface.get(), true, SDL_MapSurfaceRGB(asset.surface.get(), 0x9f, 0x61, 0xff));
        }
        asset.frames = loadPlistFrameList(request.plistPath);
        return asset;
    };
    auto pumpAssetLoading = [&](float progress) -> bool {
        SDL_Event event;
        while (IosAppSleep::pollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(win))) {
                assetLoadCanceled = true;
                SDL_PushEvent(&event);
                return false;
            }
        }
        if (startupLoadingVisible && slimStartup) {
            renderStartupLoading();
            return true;
        }
        if (UnifiedMenu::enabled() || (!startupLoadingVisible && slimLoading)) {
            DrawSilentLoadingScreen(ren,"Loading game assets...",true,progress);
            return true;
        }
        CancelNativeTextOverlay(ren);
        SDL_SetRenderTarget(ren, nullptr);
        SDL_SetRenderViewport(ren, nullptr);
        SDL_SetRenderClipRect(ren, nullptr);
        SDL_SetRenderScale(ren, 1, 1);
        int width = kBaseScreenW, height = kBaseScreenH;
        SDL_GetRenderOutputSize(ren, &width, &height);
        SDL_SetRenderDrawColor(ren, 20, 26, 34, 255);
        SDL_RenderClear(ren);
        const std::string label = "Loading game assets...";
        DrawGameText(ren, (width - MeasureTextWidth(2, label)) / 2, height / 2 - 30, 2, label);
        const SDL_FRect track{width * 0.25f, height * 0.5f + 12, width * 0.5f, 10};
        SDL_SetRenderDrawColor(ren, 45, 65, 84, 255);
        SDL_RenderFillRect(ren, &track);
        const SDL_FRect fill{track.x, track.y, track.w * std::clamp(progress, 0.0f, 1.0f), track.h};
        SDL_SetRenderDrawColor(ren, 110, 200, 245, 255);
        SDL_RenderFillRect(ren, &fill);
        SDL_RenderPresent(ren);
        return true;
    };
    auto startAssetPreparation = [&](AsyncAssetLoader& loader, const std::vector<AssetRequest>& requests) {
        if (loader.pending()) return;
        try { loader.start(requests, decodeAsset); }
        catch (const std::exception& error) { SDL_Log("Could not start asset worker: %s", error.what()); }
    };
    auto awaitAssets = [&](AsyncAssetLoader& loader, const std::vector<AssetRequest>& requests, std::vector<PreparedAsset>& assets) -> bool {
        if (assetLoadCanceled) return false;
        startAssetPreparation(loader, requests);
        if (loader.pending()) {
            while (!loader.ready()) {
                if (!pumpAssetLoading(loader.progress())) { loader.shutdown(); return false; }
                SDL_Delay(4);
            }
            try { assets = loader.take(); return true; }
            catch (const std::exception& error) { SDL_Log("Asset worker failed: %s", error.what()); }
        }
        // Keep the existing missing-asset recovery path available if threads fail.
        for (const auto& request : requests) assets.push_back(decodeAsset(request));
        return true;
    };
    auto uploadAsset = [&](PreparedAsset& asset, const std::string& path, bool colorKey = false) {
        SDL_Texture* texture = asset.surface ? SDL_CreateTextureFromSurface(ren, asset.surface.get()) : nullptr;
        asset.surface.reset();
        if (!texture) texture = colorKey ? loadTextureWithColorKey(ren, path, 0x9f, 0x61, 0xff) : loadTextureSafe(ren, path, nullptr);
        if (texture) {
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        }
        return texture;
    };
    auto gameplayRequests = [&]() {
        return std::vector<AssetRequest>{
            assetRequest(texPath("textures", "pause", "assets/Sheets/DF_Pause-uhd.png"), texPath("plists", "pause", "assets/Sheets/DF_Pause-uhd.plist")),
            assetRequest(texPath("textures", "blocks", "assets/Sheets/DF_Blocks-uhd.png"), texPath("plists", "blocks", "assets/Sheets/DF_Blocks-uhd.plist"), true),
            assetRequest("assets/Sheets/Introcard-uhd.png", "assets/Sheets/Introcard-uhd.plist"),
            assetRequest("assets/Sheets/end_sign-uhd.png", "assets/Sheets/end_sign-uhd.plist"),
            assetRequest("assets/Sheets/DF_Bosses-uhd.png", "assets/Sheets/DF_Bosses-uhd.plist"),
            assetRequest("assets/Sheets/DF_Enitys-uhd.png", "assets/Sheets/DF_Enitys-uhd.plist"),
            assetRequest(texPath("textures", "player", "assets/Sheets/DF_Player1-uhd.png"), texPath("plists", "player", "assets/Sheets/DF_Player1-uhd.plist"))};
    };
    auto loadBgSheet = [&](const std::string& texPathPrimary,
                           const std::string& plistPrimary,
                           SDL_Texture*& outTex,
                           std::unordered_map<std::string, Frame>& outFrames,
                           std::vector<Frame>* outAnimFrames = nullptr) {
        const std::string resolvedTexPath = ResolveAssetPath(texPathPrimary);
        std::string loadErr;
        AsyncAssetLoader loader;
        std::vector<PreparedAsset> prepared;
        if (!awaitAssets(loader, {assetRequest(texPathPrimary, plistPrimary)}, prepared) || prepared.empty()) return;
        outTex = uploadAsset(prepared[0], texPathPrimary);
        auto bgFrameList = std::move(prepared[0].frames);
        if (!outTex || bgFrameList.empty()) {
            SDL_Log("Background sheet load incomplete: texture='%s' resolved='%s' loaded=%d plist='%s' frames=%d sdl_error='%s'",
                    texPathPrimary.c_str(),
                    resolvedTexPath.c_str(),
                    outTex ? 1 : 0,
                    plistPrimary.c_str(),
                    (int)bgFrameList.size(),
                    loadErr.c_str());
        }
        outFrames.clear();
        outFrames.reserve(bgFrameList.size());
        for (const auto& e : bgFrameList) outFrames[e.name] = e.frame;
        if (outAnimFrames) {
            outAnimFrames->clear();
            outAnimFrames->reserve(bgFrameList.size());
            for (const auto& e : bgFrameList) outAnimFrames->push_back(e.frame);
        }
    };
    // Background sheets are loaded lazily via syncWorldBackground() once the level world is known.
    SDL_Texture* introCardTex = nullptr;
    std::unordered_map<std::string, Frame> introCardFrames;
    SDL_Texture* endSignTex = nullptr;
    std::unordered_map<std::string, Frame> endSignFrames;
    const Frame* defaultEndSignFrame = nullptr;
    SDL_Texture* bossesTex = nullptr;
    std::unordered_map<std::string, Frame> bossesFrames;
    const Frame* bossNormalFrame = nullptr;
    const Frame* bossHurtFrame = nullptr;
    const Frame* bossFinalNormalFrame = nullptr;
    SDL_Texture* entitiesTex = nullptr;
    std::vector<FrameEntry> entitiesFrameList;
    std::unordered_map<std::string, Frame> entitiesFrameByName;
    std::unordered_map<std::string, std::string> entityFrameKeyByObjectId;
    entityFrameKeyByObjectId["31"] = "Spring";
    entityFrameKeyByObjectId["46"] = "Bumper";
    entityFrameKeyByObjectId[std::to_string(ObjectIds::Shield)] = "Shied_icon";
    entityFrameKeyByObjectId[std::to_string(ObjectIds::MovingPlatform)] = "moving_block";
    std::unordered_set<int> knownObjectIds{
        31, 46, 57, 58, 59, 60, 61, 62, 63, 64, 65, 67, 69, 70, 96, ObjectIds::Pickup, ObjectIds::Goal, ObjectIds::ShellChraker, ObjectIds::Shield
    };
    {
        const std::string text = ReadTextFile("object_type_map.json");
        if (!text.empty()) {
            try {
                const nlohmann::json j = nlohmann::json::parse(text);
                if (j.is_object()) {
                    for (auto it = j.begin(); it != j.end(); ++it) {
                        try {
                            int id = std::stoi(it.key());
                            if (id > 0) knownObjectIds.insert(id);
                        } catch (...) {}
                    }
                }
            } catch (...) {}
        }
    }
    const Frame* defaultEntityFrame = nullptr;
    setStartupProgress(0.60f);

    std::unordered_map<int, std::string> tileFrameById;
    {
        const std::string text = ReadTextFile("assets/tile_defs.json");
        if (!text.empty()) {
            nlohmann::json j;
            try { j = nlohmann::json::parse(text); } catch (...) { j = nlohmann::json(); }
            auto readSection = [&](const char* key) {
                if (!j.contains(key) || !j[key].is_object()) return;
                for (auto it = j[key].begin(); it != j[key].end(); ++it) {
                    if (!it.value().is_object()) continue;
                    if (!it.value().contains("frame") || !it.value()["frame"].is_string()) continue;
                    int id = 0;
                    try { id = std::stoi(it.key()); } catch (...) { continue; }
                    tileFrameById[id] = it.value()["frame"].get<std::string>();
                }
            };
            readSection("bg");
            readSection("fg");
        }
    }

    SDL_Texture* playerTex = nullptr;
    std::vector<FrameEntry> playerFrameList;
    std::unordered_map<std::string, Frame> playerFramesByName;
    const Frame* fallbackPlayerFrame = nullptr;
    setStartupProgress(0.76f);
    audio.loadGlobalAssets();
    std::unordered_map<int, std::string> worldNamesById;
    struct IntroTextStyle {
        int x = 150;
        int y = 332;
        int scale = 4;
    };
    IntroTextStyle introWorldNameStyle;
    IntroTextStyle introAreaIdStyle{545, 322, 8};
    {
        const std::string worldNameText = ReadTextFile("assets/world_names.json");
        if (!worldNameText.empty()) {
            try {
                const nlohmann::json j = nlohmann::json::parse(worldNameText);
                auto parseIntMap = [](const nlohmann::json& obj, std::unordered_map<int, std::string>& out) {
                    if (!obj.is_object()) return;
                    for (auto it = obj.begin(); it != obj.end(); ++it) {
                        if (!it.value().is_string()) continue;
                        try {
                            out[std::stoi(it.key())] = it.value().get<std::string>();
                        } catch (...) {}
                    }
                };
                auto parseStyle = [](const nlohmann::json& obj, IntroTextStyle& style) {
                    if (!obj.is_object()) return;
                    if (obj.contains("x") && obj["x"].is_number_integer()) style.x = obj["x"].get<int>();
                    if (obj.contains("y") && obj["y"].is_number_integer()) style.y = obj["y"].get<int>();
                    if (obj.contains("scale") && obj["scale"].is_number_integer()) style.scale = std::max(1, obj["scale"].get<int>());
                };
                if (j.is_object()) {
                    if (j.contains("world_names")) parseIntMap(j["world_names"], worldNamesById);
                    if (worldNamesById.empty()) parseIntMap(j, worldNamesById);
                    if (j.contains("intro_layout") && j["intro_layout"].is_object()) {
                        const auto& layout = j["intro_layout"];
                        if (layout.contains("world_name")) parseStyle(layout["world_name"], introWorldNameStyle);
                        if (layout.contains("area_id")) parseStyle(layout["area_id"], introAreaIdStyle);
                    }
                }
            } catch (...) {}
        }
    }

    auto normalizeFrameName = [](std::string s) {
        const size_t dot = s.find_last_of('.');
        if (dot != std::string::npos) {
            std::string ext = s.substr(dot);
            for (char& ch : ext) ch = (char)std::tolower((unsigned char)ch);
            if (ext == ".png" || ext == ".bmp" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") {
                s = s.substr(0, dot);
            }
        }
        for (char& ch : s) ch = (char)std::tolower((unsigned char)ch);
        return s;
    };
    auto getPlayerFrame = [&](const std::string& name) -> const Frame* {
        auto it = playerFramesByName.find(name);
        if (it != playerFramesByName.end()) return &it->second;
        auto itPng = playerFramesByName.find(name + ".png");
        if (itPng != playerFramesByName.end()) return &itPng->second;

        const std::string want = normalizeFrameName(name);
        for (const auto& kv : playerFramesByName) {
            if (normalizeFrameName(kv.first) == want) return &kv.second;
        }
        if (!fallbackPlayerFrame && !playerFramesByName.empty()) {
            fallbackPlayerFrame = &playerFramesByName.begin()->second;
        }
        return fallbackPlayerFrame;
    };

    struct AnimConfig {
        float fps = 20.0f;
        std::vector<std::string> idle;
        std::vector<std::string> walk;
        std::vector<std::string> jump;
        std::vector<std::string> fall;
        std::vector<std::string> crouch;
        std::vector<std::string> skid;
        std::vector<std::string> hurt;
        std::vector<std::string> death;
    };

    auto loadAnimConfig = [&](const std::string& path) -> AnimConfig {
        AnimConfig cfg;
        const std::string text = ReadTextFile(path);
        if (text.empty()) return cfg;
        nlohmann::json j;
        try {
            j = nlohmann::json::parse(text);
        } catch (...) {
            return cfg;
        }
        if (j.contains("fps") && j["fps"].is_number()) cfg.fps = (float)j["fps"].get<double>();
        auto readList = [&](const char* key, std::vector<std::string>& out) {
            if (!j.contains(key) || !j[key].is_array()) return;
            out.clear();
            for (const auto& v : j[key]) {
                if (v.is_string()) out.push_back(v.get<std::string>());
            }
        };
        readList("idle", cfg.idle);
        readList("walk", cfg.walk);
        readList("jump", cfg.jump);
        readList("fall", cfg.fall);
        readList("crouch", cfg.crouch);
        readList("skid", cfg.skid);
        readList("hurt", cfg.hurt);
        readList("death", cfg.death);
        return cfg;
    };

    AnimConfig animCfg = loadAnimConfig("assets/player_anim.json");
    auto framesFromNames = [&](const std::vector<std::string>& names) {
        std::vector<const Frame*> out;
        out.reserve(names.size());
        for (const auto& n : names) out.push_back(getPlayerFrame(n));
        return out;
    };
    std::vector<const Frame*> animIdleFrames = framesFromNames(animCfg.idle);
    std::vector<const Frame*> animWalkFrames = framesFromNames(animCfg.walk);
    std::vector<const Frame*> animJumpFrames = framesFromNames(animCfg.jump);
    std::vector<const Frame*> animFallFrames = framesFromNames(animCfg.fall);
    std::vector<const Frame*> animCrouchFrames = framesFromNames(animCfg.crouch);
    std::vector<const Frame*> animSkidFrames = framesFromNames(animCfg.skid);
    std::vector<const Frame*> animHurtFrames = framesFromNames(animCfg.hurt);
    std::vector<const Frame*> animDeathFrames = framesFromNames(animCfg.death);
    std::string levelServerUrl;
    std::string levelServerAuthToken;
    std::string levelServerAccountUsername;
    std::string accountManagerUrl = "http://critique-unsmooth.tun.ply.gg:49642/";
    std::string updateManifestUrl;
    const std::string appVersion = PLATFORMER_CLIENT_VERSION;
    const std::string appVersionId = PLATFORMER_CLIENT_VERSION_ID;
    MovementConfig movementCfg{};
    float bossGravity = 0.0f;
    std::array<float, 3> parallaxLayerScales{{0.80f, 0.80f, 0.80f}};
    {
        const std::string text = ReadTextFile("assets/config.json");
        if (!text.empty()) {
            nlohmann::json cfg;
            try { cfg = nlohmann::json::parse(text); } catch (...) { cfg = nlohmann::json(); }
            auto jsonValueToString = [](const nlohmann::json& value) -> std::string {
                if (value.is_string()) return value.get<std::string>();
                if (value.is_number_integer()) return std::to_string(value.get<long long>());
                if (value.is_number_unsigned()) return std::to_string(value.get<unsigned long long>());
                if (value.is_number_float()) {
                    std::ostringstream oss;
                    oss << value.get<double>();
                    return oss.str();
                }
                return std::string();
            };
            if (cfg.contains("level_server_url") && cfg["level_server_url"].is_string()) {
                levelServerUrl = cfg["level_server_url"].get<std::string>();
            } else if (cfg.contains("level_api_url") && cfg["level_api_url"].is_string()) {
                levelServerUrl = cfg["level_api_url"].get<std::string>();
            }
            if (cfg.contains("level_server_auth_token") && cfg["level_server_auth_token"].is_string()) {
                levelServerAuthToken = cfg["level_server_auth_token"].get<std::string>();
            } else if (cfg.contains("level_api_auth_token") && cfg["level_api_auth_token"].is_string()) {
                levelServerAuthToken = cfg["level_api_auth_token"].get<std::string>();
            }
            if (cfg.contains("level_server_account_username") && cfg["level_server_account_username"].is_string()) {
                levelServerAccountUsername = cfg["level_server_account_username"].get<std::string>();
            } else if (cfg.contains("level_api_account_username") && cfg["level_api_account_username"].is_string()) {
                levelServerAccountUsername = cfg["level_api_account_username"].get<std::string>();
            }
            if (cfg.contains("account_manager_url") && cfg["account_manager_url"].is_string()) {
                accountManagerUrl = cfg["account_manager_url"].get<std::string>();
            }
            updateManifestUrl = AppUpdate::manifestUrl(cfg);
            if (cfg.contains("movement") && cfg["movement"].is_object()) {
                const auto& m = cfg["movement"];
                auto readMove = [&](const char* key, float& out) {
                    if (m.contains(key) && m[key].is_number()) out = (float)m[key].get<double>();
                };
                readMove("accel_in_water", movementCfg.accelInWater);
                readMove("accel_ground", movementCfg.accelGround);
                readMove("max_speed_in_water", movementCfg.maxSpeedInWater);
                readMove("max_speed_ground", movementCfg.maxSpeedGround);
                readMove("friction_in_water", movementCfg.frictionInWater);
                readMove("friction_ground", movementCfg.frictionGround);
                readMove("gravity_in_water", movementCfg.gravityInWater);
                readMove("gravity_ground", movementCfg.gravityGround);
                readMove("jump_speed", movementCfg.jumpSpeed);
                readMove("jump_hold_gravity", movementCfg.jumpHoldGravity);
                readMove("jump_hold_max", movementCfg.jumpHoldMax);
                readMove("jump_cut_speed", movementCfg.jumpCutSpeed);
                readMove("swim_up_speed", movementCfg.swimUpSpeed);
                readMove("swim_rise", movementCfg.swimRise);
                readMove("max_rise_speed", movementCfg.maxRiseSpeed);
                readMove("max_fall_speed", movementCfg.maxFallSpeed);
                readMove("max_fall_speed_in_water", movementCfg.maxFallSpeedInWater);
                readMove("boss_gravity", bossGravity);
            }
            if (cfg.contains("background") && cfg["background"].is_object()) {
                const auto& bg = cfg["background"];
                if (bg.contains("parallax_layer_scales") && bg["parallax_layer_scales"].is_array()) {
                    const auto& a = bg["parallax_layer_scales"];
                    for (int i = 0; i < 3 && i < (int)a.size(); ++i) {
                        if (a[i].is_number()) {
                            parallaxLayerScales[i] = std::clamp((float)a[i].get<double>(), 0.1f, 4.0f);
                        }
                    }
                }
            }
        }
    }
    setStartupProgress(0.90f);
    if (enableGameLog) {
        const std::string text = ReadTextFile("assets/log_settings.json");
        if (!text.empty()) {
            nlohmann::json logCfg;
            try { logCfg = nlohmann::json::parse(text); } catch (...) { logCfg = nlohmann::json(); }
            auto parsePriority = [](const nlohmann::json& v, SDL_LogPriority fallback) -> SDL_LogPriority {
                if (v.is_number_integer()) {
                    int p = v.get<int>();
                    if (p >= SDL_LOG_PRIORITY_VERBOSE && p <= SDL_LOG_PRIORITY_CRITICAL) {
                        return (SDL_LogPriority)p;
                    }
                    return fallback;
                }
                if (!v.is_string()) return fallback;
                std::string s = v.get<std::string>();
                for (char& ch : s) ch = (char)std::tolower((unsigned char)ch);
                if (s == "verbose") return SDL_LOG_PRIORITY_VERBOSE;
                if (s == "debug") return SDL_LOG_PRIORITY_DEBUG;
                if (s == "info") return SDL_LOG_PRIORITY_INFO;
                if (s == "warn" || s == "warning") return SDL_LOG_PRIORITY_WARN;
                if (s == "error") return SDL_LOG_PRIORITY_ERROR;
                if (s == "critical" || s == "fatal") return SDL_LOG_PRIORITY_CRITICAL;
                return fallback;
            };
            auto categoryFromName = [](const std::string& name) -> int {
                if (name == "application" || name == "app") return SDL_LOG_CATEGORY_APPLICATION;
                if (name == "error") return SDL_LOG_CATEGORY_ERROR;
                if (name == "assert") return SDL_LOG_CATEGORY_ASSERT;
                if (name == "system") return SDL_LOG_CATEGORY_SYSTEM;
                if (name == "audio") return SDL_LOG_CATEGORY_AUDIO;
                if (name == "video") return SDL_LOG_CATEGORY_VIDEO;
                if (name == "render") return SDL_LOG_CATEGORY_RENDER;
                if (name == "input") return SDL_LOG_CATEGORY_INPUT;
                if (name == "test") return SDL_LOG_CATEGORY_TEST;
                return SDL_LOG_CATEGORY_CUSTOM;
            };

            SDL_LogPriority defaultPriority = SDL_LOG_PRIORITY_INFO;
            if (logCfg.contains("global_priority")) {
                defaultPriority = parsePriority(logCfg["global_priority"], defaultPriority);
            }
            SDL_LogSetAllPriority(defaultPriority);

            if (logCfg.contains("categories") && logCfg["categories"].is_object()) {
                for (auto it = logCfg["categories"].begin(); it != logCfg["categories"].end(); ++it) {
                    std::string key = it.key();
                    for (char& ch : key) ch = (char)std::tolower((unsigned char)ch);
                    int category = categoryFromName(key);
                    SDL_LogSetPriority(category, parsePriority(it.value(), defaultPriority));
                }
            }
        }
    }

    auto createFallbackTexture = [&](Uint8 r, Uint8 g, Uint8 b, Uint8 a = 255) -> SDL_Texture* {
        SDL_Surface* s = SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_RGBA8888);
        if (!s) return nullptr;
        SDL_FillSurfaceRect(s, nullptr, SDL_MapSurfaceRGBA(s, r, g, b, a));
        SDL_Texture* t = SDL_CreateTextureFromSurface(ren, s);
        SDL_DestroySurface(s);
        if (t) {
            SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        }
        return t;
    };
    auto ensureTextureAndFrames = [&](const char* label,
                                      SDL_Texture*& tex,
                                      std::vector<FrameEntry>& frameList,
                                      std::unordered_map<std::string, Frame>* frameMap = nullptr) {
        if (!tex) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Asset fallback: missing %s texture, using placeholder", label);
            tex = createFallbackTexture(255, 0, 255, 255);
        }
        if (frameList.empty()) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Asset fallback: missing %s plist/frames, using full-texture frame", label);
            float twf = 0.0f, thf = 0.0f;
            if (tex) SDL_GetTextureSize(tex, &twf, &thf);
            int tw = std::max(1, (int)std::lround(twf));
            int th = std::max(1, (int)std::lround(thf));
            Frame f{};
            f.rect = SDL_Rect{0, 0, tw, th};
            f.rotated = false;
            frameList.push_back(FrameEntry{"fallback", f});
            if (frameMap) {
                frameMap->clear();
                (*frameMap)["fallback"] = f;
            }
        }
    };
    auto destroyTextureRef = [&](SDL_Texture*& tex) {
        if (tex) SDL_DestroyTexture(tex);
        tex = nullptr;
    };
    auto recreateCurrentRenderTargets = [&]() -> bool {
        SDL_Texture* newGameTarget = SDL_CreateTexture(
            ren,
            SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,
            kBaseScreenW, kBaseScreenH
        );
        SDL_Texture* newWorldTarget = SDL_CreateTexture(
            ren,
            SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,
            kBaseScreenW, kBaseScreenH
        );
        if (!newGameTarget || !newWorldTarget) {
            if (newWorldTarget) SDL_DestroyTexture(newWorldTarget);
            if (newGameTarget) SDL_DestroyTexture(newGameTarget);
            return false;
        }
        SDL_SetTextureScaleMode(newWorldTarget, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(newGameTarget, canvasScaleMode);
        destroyTextureRef(worldTarget);
        destroyTextureRef(gameTarget);
        worldTarget = newWorldTarget;
        gameTarget = newGameTarget;
        return true;
    };
    auto refreshGameplayAssetLookups = [&]() {
        blocksFrameByName.clear();
        blocksFrameByName.reserve(blocksFrameList.size());
        for (const auto& e : blocksFrameList) blocksFrameByName[e.name] = e.frame;
        // Use assign() so this works whether blocksFrameById was freed (size==0) or not.
        blocksFrameById.assign(65536, nullptr);
        for (const auto& e : blocksFrameList) {
            bool numeric = !e.name.empty();
            for (char ch : e.name) {
                if (!std::isdigit((unsigned char)ch)) {
                    numeric = false;
                    break;
                }
            }
            if (!numeric) continue;
            int id = 0;
            try { id = std::stoi(e.name); } catch (...) { continue; }
            if (id < 0 || id >= (int)blocksFrameById.size()) continue;
            blocksFrameById[id] = &e.frame;
        }
        for (int i = 0; i < 8; ++i) {
            cycleFrames[i] = nullptr;
            const std::string key = std::string("c") + std::to_string(i + 1);
            auto it = blocksFrameByName.find(key);
            if (it != blocksFrameByName.end()) cycleFrames[i] = &it->second;
        }
        for (int i = 0; i < 10; ++i) {
            world3PatternFrames[i] = nullptr;
            const std::string key = std::string("3.") + std::to_string(i + 1);
            auto it = blocksFrameByName.find(key);
            if (it != blocksFrameByName.end()) world3PatternFrames[i] = &it->second;
            else {
                auto itPng = blocksFrameByName.find(key + ".png");
                if (itPng != blocksFrameByName.end()) world3PatternFrames[i] = &itPng->second;
                else {
                    const std::string fallbackKey = std::string("c") + std::to_string(i + 1);
                    auto itFallback = blocksFrameByName.find(fallbackKey);
                    if (itFallback != blocksFrameByName.end()) world3PatternFrames[i] = &itFallback->second;
                    else {
                        auto itFallbackPng = blocksFrameByName.find(fallbackKey + ".png");
                        if (itFallbackPng != blocksFrameByName.end()) world3PatternFrames[i] = &itFallbackPng->second;
                    }
                }
            }
        }

        defaultEndSignFrame = nullptr;
        {
            auto it = endSignFrames.find("SignPost9");
            if (it == endSignFrames.end()) it = endSignFrames.find("SignPost9.png");
            if (it != endSignFrames.end()) defaultEndSignFrame = &it->second;
        }

        bossNormalFrame = nullptr;
        bossHurtFrame = nullptr;
        bossFinalNormalFrame = nullptr;
        {
            auto it = bossesFrames.find("Normal-1");
            if (it == bossesFrames.end()) it = bossesFrames.find("Normal-1.png");
            if (it != bossesFrames.end()) bossNormalFrame = &it->second;
            it = bossesFrames.find("Hurt-1");
            if (it == bossesFrames.end()) it = bossesFrames.find("Hurt-1.png");
            if (it != bossesFrames.end()) bossHurtFrame = &it->second;
            it = bossesFrames.find("Final-Normal");
            if (it == bossesFrames.end()) it = bossesFrames.find("Final-Normal.png");
            if (it != bossesFrames.end()) bossFinalNormalFrame = &it->second;
        }

        entitiesFrameByName.clear();
        entitiesFrameByName.reserve(entitiesFrameList.size());
        for (const auto& e : entitiesFrameList) entitiesFrameByName[e.name] = e.frame;
        defaultEntityFrame = !entitiesFrameList.empty() ? &entitiesFrameList[0].frame : nullptr;

        playerFramesByName.clear();
        playerFramesByName.reserve(playerFrameList.size());
        for (const auto& e : playerFrameList) playerFramesByName[e.name] = e.frame;
        if (playerFrameList.empty() && playerTex) {
            float twf = 0.0f, thf = 0.0f;
            SDL_GetTextureSize(playerTex, &twf, &thf);
            Frame f{};
            f.rect = SDL_Rect{0, 0, std::max(1, (int)std::lround(twf)), std::max(1, (int)std::lround(thf))};
            f.rotated = false;
            playerFrameList.push_back(FrameEntry{"fallback", f});
            playerFramesByName["fallback"] = f;
        }
        fallbackPlayerFrame = !playerFrameList.empty() ? &playerFrameList[0].frame : nullptr;

        if (pauseFrames.empty() && pauseTex) {
            float twf = 0.0f, thf = 0.0f;
            SDL_GetTextureSize(pauseTex, &twf, &thf);
            Frame f{};
            f.rect = SDL_Rect{0, 0, std::max(1, (int)std::lround(twf)), std::max(1, (int)std::lround(thf))};
            f.rotated = false;
            pauseFrames["fallback"] = f;
        }

        ensureTextureAndFrames("blocks", blocksTex, blocksFrameList, &blocksFrameByName);
        ensureTextureAndFrames("player", playerTex, playerFrameList, &playerFramesByName);
        // ensureTextureAndFrames may have pushed a fallback entry into playerFrameList
        // when playerTex was null; update fallbackPlayerFrame to reflect that.
        if (!fallbackPlayerFrame && !playerFrameList.empty()) {
            fallbackPlayerFrame = &playerFrameList[0].frame;
        }
        if (!pauseTex) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Asset fallback: missing pause texture, using placeholder");
            pauseTex = createFallbackTexture(32, 32, 32, 255);
        }
        if (pauseFrames.empty()) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Asset fallback: missing pause plist/frames, using full-texture frame");
            float twf = 0.0f, thf = 0.0f;
            if (pauseTex) SDL_GetTextureSize(pauseTex, &twf, &thf);
            Frame f{};
            f.rect = SDL_Rect{0, 0, std::max(1, (int)std::lround(twf)), std::max(1, (int)std::lround(thf))};
            f.rotated = false;
            pauseFrames["fallback"] = f;
        }
    };
    auto unloadGameplayAssets = [&]() {
        generatedTerrain.reset();
        gameplayAssetsLoaded = false;
        gameplayAssetLoader.shutdown();
        waterEffects.reset();
        destroyTextureRef(playerTex);
        destroyTextureRef(bgTexWorld1);
        destroyTextureRef(bgTexWorld2);
        destroyTextureRef(bgTexWorld4);
        destroyTextureRef(bgTexWorld5);
        destroyTextureRef(bgTexWorld6);
        destroyTextureRef(introCardTex);
        destroyTextureRef(blocksTex);
        destroyTextureRef(entitiesTex);
        destroyTextureRef(bossesTex);
        destroyTextureRef(endSignTex);
        destroyTextureRef(pauseTex);
        destroyTextureRef(worldTarget);
        destroyTextureRef(gameTarget);
        // Release all heap allocations so suspend uses no RAM for assets.
        // Using "= {}" instead of .clear() to actually free the underlying buffers.
        pauseFrames        = {};
        blocksFrameList    = {};
        blocksFrameByName  = {};
        blocksFrameById    = {};   // 65536-slot vector (~512 KB) fully freed
        endSignFrames      = {};
        introCardFrames    = {};
        bossesFrames       = {};
        entitiesFrameList  = {};
        entitiesFrameByName= {};
        playerFrameList    = {};
        playerFramesByName = {};
        bgFrameByNameWorld1= {};
        bgFrameByNameWorld2= {};
        bgFrameByNameWorld4= {};
        bgFrameByNameWorld5= {};
        bgFrameByNameWorld6= {};
        bgFrameListWorld1  = {};
        bgFrameListWorld2  = {};
        bgFrameListWorld4  = {};
        bgFrameListWorld5  = {};
        bgAnimFramesWorld6 = {};
        defaultEndSignFrame = nullptr;
        bossNormalFrame = nullptr;
        bossHurtFrame = nullptr;
        bossFinalNormalFrame = nullptr;
        defaultEntityFrame = nullptr;
        fallbackPlayerFrame = nullptr;
        for (int i = 0; i < 8; ++i) cycleFrames[i] = nullptr;
        for (int i = 0; i < 10; ++i) world3PatternFrames[i] = nullptr;
        ClearTextRendererCache();
        audio.haltAllChannels();
        audio.haltMusic();
        audio.unloadLevelMusic();
        audio.unloadGlobalAssets();
    };
    auto loadGameplayAssets = [&]() -> bool {
        if (gameplayAssetsLoaded) return true;
        if (!gameTarget || !worldTarget) {
            if (!recreateCurrentRenderTargets()) return false;
        }
        const auto requests = gameplayRequests();
        std::vector<PreparedAsset> prepared;
        if (!awaitAssets(gameplayAssetLoader, requests, prepared) || prepared.size() != requests.size()) return false;
        SDL_Texture** textures[]{&pauseTex, &blocksTex, &introCardTex, &endSignTex, &bossesTex, &entitiesTex, &playerTex};
        for (size_t i = 0; i < prepared.size(); ++i) {
            if (!pumpAssetLoading((float)i / prepared.size())) return false;
            *textures[i] = uploadAsset(prepared[i], requests[i].imagePath, requests[i].colorKey);
        }
        auto frameMap = [](const std::vector<FrameEntry>& frames) {
            std::unordered_map<std::string, Frame> map;
            for (const auto& frame : frames) map[frame.name] = frame.frame;
            return map;
        };
        pauseFrames = frameMap(prepared[0].frames);
        blocksFrameList = std::move(prepared[1].frames);
        introCardFrames = frameMap(prepared[2].frames);
        endSignFrames = frameMap(prepared[3].frames);
        bossesFrames = frameMap(prepared[4].frames);
        entitiesFrameList = std::move(prepared[5].frames);
        playerFrameList = std::move(prepared[6].frames);
        // Only reload the background for the active world (bgWorldIdForLoad set by caller).
        if (bgWorldIdForLoad == 1) loadBgSheet(texPath("textures", "background_world1", "assets/Sheets/DF_Back_1-uhd.png"), texPath("plists", "background_world1", "assets/Sheets/DF_Back_1-uhd.plist"), bgTexWorld1, bgFrameByNameWorld1, &bgFrameListWorld1);
        if (bgWorldIdForLoad == 2) loadBgSheet(texPath("textures", "background_world2", "assets/Sheets/DF_Back_2-uhd.png"), texPath("plists", "background_world2", "assets/Sheets/DF_Back_2-uhd.plist"), bgTexWorld2, bgFrameByNameWorld2, &bgFrameListWorld2);
        if (bgWorldIdForLoad == 4) loadBgSheet(texPath("textures", "background_world4", "assets/Sheets/DF_Back_4-uhd.png"), texPath("plists", "background_world4", "assets/Sheets/DF_Back_4-uhd.plist"), bgTexWorld4, bgFrameByNameWorld4, &bgFrameListWorld4);
        if (bgWorldIdForLoad == 5) loadBgSheet(texPath("textures", "background_world5", "assets/Sheets/DF_Back_5-uhd.png"), texPath("plists", "background_world5", "assets/Sheets/DF_Back_5-uhd.plist"), bgTexWorld5, bgFrameByNameWorld5, &bgFrameListWorld5);
        if (bgWorldIdForLoad == 6) loadBgSheet(texPath("textures", "background_world6", "assets/Sheets/DF_Back_6-uhd.png"), texPath("plists", "background_world6", "assets/Sheets/DF_Back_6-uhd.plist"), bgTexWorld6, bgFrameByNameWorld6, &bgAnimFramesWorld6);


        audio.loadGlobalAssets();
        while (!audio.gameplayAssetsReady()) {
            if (!pumpAssetLoading(1.0f)) return false;
            SDL_Delay(4);
        }
        audio.finishGameplayAssetLoading();
        refreshGameplayAssetLookups();
        animIdleFrames = framesFromNames(animCfg.idle);
        animWalkFrames = framesFromNames(animCfg.walk);
        animJumpFrames = framesFromNames(animCfg.jump);
        animFallFrames = framesFromNames(animCfg.fall);
        animCrouchFrames = framesFromNames(animCfg.crouch);
        animSkidFrames = framesFromNames(animCfg.skid);
        animHurtFrames = framesFromNames(animCfg.hurt);
        animDeathFrames = framesFromNames(animCfg.death);
        gameplayAssetsLoaded = true;
        return !assetLoadCanceled;
    };
    if (!gameTarget) {
        reportStartupError("Render Target Error", "Failed to create game render target.", win);
        if (playerTex) SDL_DestroyTexture(playerTex);
        if (bgTexWorld1) SDL_DestroyTexture(bgTexWorld1);
        if (bgTexWorld2) SDL_DestroyTexture(bgTexWorld2);
        if (bgTexWorld4) SDL_DestroyTexture(bgTexWorld4);
        if (bgTexWorld5) SDL_DestroyTexture(bgTexWorld5);
        if (bgTexWorld6) SDL_DestroyTexture(bgTexWorld6);
        if (introCardTex) SDL_DestroyTexture(introCardTex);
        generatedTerrain.reset();
    if (blocksTex) SDL_DestroyTexture(blocksTex);
        if (entitiesTex) SDL_DestroyTexture(entitiesTex);
        if (bossesTex) SDL_DestroyTexture(bossesTex);
        if (endSignTex) SDL_DestroyTexture(endSignTex);
        if (pauseTex) SDL_DestroyTexture(pauseTex);
        if (worldTarget) SDL_DestroyTexture(worldTarget);
        SDL_DestroyRenderer(ren);
        graphics.release();
        SDL_DestroyWindow(win);
        audio.shutdown();
        ShutdownTextRenderer();
        SDL_Quit();
        return 1;
    }

    bool fullscreen = PLATFORMER_MOBILE;
    bool vsyncEnabled = false;
    bool clampCamX = true;
    bool defaultShowFpsCounter = false;
    FpsCounter::Mode fpsCounterMode = FpsCounter::defaultMode;
    bool defaultShowDetailedDebugger = false;
    bool defaultShowHitboxes = false;
    bool defaultShowPlayerHitbox = false;
    bool defaultShowDebugView = false;
    bool defaultHideUnknownObjectTypes = false;
    bool debugModeEnabled = false;
    bool powerManagementEnabled = true;
    bool lowPowerModeEnabled = false;
    bool showExperimentalFeatures = false;
    CharacterCreator::Appearance characterAppearance;
    bool levelSelectEnabled = true;
    int gameplayFpsCap=0, renderFpsCap=60;
    bool menuMusicEnabled = true;
    bool muteAllAudio = false;
    bool showOptionalSidebar = true;
    bool nativeTextResolutionEnabled = true;
    bool waterEffectsEnabled = true;
    GraphicsEffects::simplified=false;
    bool androidPauseButtonEnabled = TouchPauseButton::defaultAndroidEnabled;
    KeyboardBindings keybinds{};
    int uiScalePercent = UiScale::kDefaultPercent;
    int uiEdgePadding = 0;
    int uiMenuPadding = 0;
    int levelListPageSize = LevelListPagination::kDefault;
    std::array<bool, 55> extraSettings{};
    extraSettings[44] = true; // PRIVACY+ -> SEND ANONYMOUS METRICS
    const std::string defaultTelemetryWebhook = "https://discord.com/api/webhooks/1471610164829356085/at2iXFzt7euIGzvIaN8iQEgNS6m1RfKUShwq6RPyIUUefIO7Id-uWxdB9Mo4wP1WKVWj";
    std::string telemetryWebhookUrl = defaultTelemetryWebhook;
    if (const auto envHook = ProcessEnvironment::get("DF_DISCORD_WEBHOOK"); !envHook.empty()) {
        telemetryWebhookUrl = envHook;
    }
    float fastTravelChangeDelay = 0.0f;
    int musicVolume = 96; // 0..128
    int sfxVolume = 96;   // 0..128
    auto iosBackgroundAudio = IosBackgroundAudio::Mode::Mix;
    AudioQuality::Settings audioQuality;
    const std::string localClientSettingsPath = Edition::lite ? "client_settings_lite.json" : "client_settings.json";
    const std::string appSaveRootPath = GetAppSaveRootPath();
    bool restartRequested = false;
    bool updateRequested = false;
    NativeMods::Loader nativeMods(appSaveRootPath);

    constexpr const char* kSavedGameSelectionToken = "__DF_SAVEGAME_CONTINUE__";
    constexpr int kSaveSlotCount = 3;
    int activeSaveSlotIndex = 0;
    const std::filesystem::path saveGameRootPath = std::filesystem::path(GameSaveSlotPath(0)).parent_path();
    const std::filesystem::path replayDirPath = std::filesystem::path(appSaveRootPath) / "replays";
    std::string clientSettingsPath = localClientSettingsPath;
    if (!appSaveRootPath.empty()) {
        clientSettingsPath = (std::filesystem::path(appSaveRootPath) / "client_settings.json").string();
    }
    auto saveGamePathForSlot = [&](int slotIndex) -> std::filesystem::path {
        const int slot = std::clamp(slotIndex, 0, kSaveSlotCount - 1);
        return saveGameRootPath / ("save_slot_" + std::to_string(slot + 1) + ".json");
    };
    Achievements achievements;
    SecretData::Store secretSave(appSaveRootPath, Edition::storageName);
    bool secretSaveErrorShown = false;
    std::string privateServer, privateToken;
    auto reportSecretSaveError = [&]() {
        if (secretSaveErrorShown) return;
        secretSaveErrorShown = true;
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Private save unavailable; existing data preserved");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Private save unavailable",
            "The encrypted savedata_secret or its device key could not be read or written. Existing files have been preserved. "
            "Achievements and account changes cannot be saved until this is resolved.", nullptr);
    };
    bool serverSwapNoticeShown = false;
    UpdateWelcome::State welcome3State = UpdateWelcome::State::Unknown;
    // Inspect existing user data before creating settings or a new protected save.
    // The bundled settings template is not proof of a prior installation.
    bool priorInstall = false;
    for (const auto& path : {std::filesystem::path(clientSettingsPath), std::filesystem::path(localClientSettingsPath)}) {
        try {
            if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path))) continue;
            const auto prior = nlohmann::json::parse(ReadTextFile(path.string()));
            if (!prior.is_object()) continue;
            if (prior.contains("build_uuid") && prior["build_uuid"].is_string() &&
                !prior["build_uuid"].get_ref<const std::string&>().empty()) priorInstall = true;
            if (prior.contains("welcome_3_state") && prior["welcome_3_state"].is_string()) {
                const auto state = UpdateWelcome::decode(prior["welcome_3_state"].get_ref<const std::string&>());
                if (welcome3State == UpdateWelcome::State::Unknown) welcome3State = state;
            }
        } catch (...) {}
    }
    const auto existingUserFile = [](const std::filesystem::path& path) {
        std::error_code ec;
        return std::filesystem::is_regular_file(std::filesystem::symlink_status(path, ec));
    };
    for (int i = 0; i < kSaveSlotCount; ++i)
        priorInstall = priorInstall || existingUserFile(GameSaveSlotPath(i));
    priorInstall = priorInstall || existingUserFile(std::filesystem::path(appSaveRootPath) / "savedata_secret") ||
        existingUserFile(std::filesystem::path(appSaveRootPath) / "progression.json") ||
        existingUserFile(saveGameRootPath / "hardmode_run.json");
    welcome3State = UpdateWelcome::initial(PLATFORMER_CLIENT_VERSION, welcome3State, priorInstall);
    bool showWelcome3 = UpdateWelcome::shouldShow(PLATFORMER_CLIENT_VERSION, welcome3State);
    std::string logcatStatus;
    auto applyLoggingSettings = [&]() {
        gameLog.setEnabled(enableGameLog);
#ifdef __ANDROID__
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        bool ok = false;
        if (env && activity) {
            const auto cls = env->GetObjectClass(activity);
            const auto method = env->GetMethodID(cls, "setLogcatSaving", "(ZLjava/lang/String;)Z");
            const auto path = (std::filesystem::u8path(appSaveRootPath) / "logs/logcat.txt").u8string();
            auto value = env->NewStringUTF(path.c_str());
            if (method) ok = env->CallBooleanMethod(activity, method, saveLogcatToFile, value);
            if (env->ExceptionCheck()) { env->ExceptionClear(); ok = false; }
            env->DeleteLocalRef(value); env->DeleteLocalRef(cls); env->DeleteLocalRef(activity);
        }
        logcatStatus = !saveLogcatToFile ? "OFF" : (ok ? "Saving to logs/logcat.txt" : "Could not start logcat capture");
#else
        logcatStatus = "Android only";
#endif
    };
    applyLoggingSettings();
    bool privateDataInitialized = false, privateLoadPending = false;
    const auto loadingLabel = MenuScript::view(ReadTextFile("assets/menus/pause.menu")).text("loading");
    auto loadPrivateData = [&]() {
        nlohmann::json privateData;
        const auto privateResult = secretSave.load(privateData);
        privateDataInitialized = privateResult == SecretData::Store::Result::Loaded || privateResult == SecretData::Store::Result::Missing;
        privateLoadPending = PLATFORMER_IOS && privateResult == SecretData::Store::Result::Unavailable;
        if (privateResult == SecretData::Store::Result::Loaded) {
            achievements.load(privateData["achievements"]);
            const auto& account = privateData["account"];
            privateServer = account["server_url"].get<std::string>();
            privateToken = account["auth_token"].get<std::string>();
            levelServerAuthToken.clear(); levelServerAccountUsername.clear();
            if (privateServer == levelServerUrl) {
                levelServerAuthToken = privateToken;
                levelServerAccountUsername = account["username"].get<std::string>();
            }
        } else if (privateResult == SecretData::Store::Result::Error ||
                   (!PLATFORMER_IOS && privateResult == SecretData::Store::Result::Unavailable)) {
            // Never fall back to unauthenticated legacy values if a private save exists.
            achievements = Achievements{};
            levelServerAuthToken.clear(); levelServerAccountUsername.clear();
            reportSecretSaveError();
        }
        if (privateResult == SecretData::Store::Result::Unavailable) {
            levelServerAuthToken.clear(); levelServerAccountUsername.clear();
        }
        SetLevelServerAuthToken(levelServerAuthToken);
        SetLevelServerAccountUsername(levelServerAccountUsername);
        return privateResult;
    };
    DeferredAchievementSave pendingAchievementSave;
    auto savePrivateData = [&]() -> bool {
        if (!privateDataInitialized) return false;
        if (!privateServer.empty() && privateServer != levelServerUrl && privateToken == levelServerAuthToken) {
            levelServerAuthToken.clear(); levelServerAccountUsername.clear();
            SetLevelServerAuthToken(""); SetLevelServerAccountUsername("");
        }
        const nlohmann::json secret = {{"version", 1}, {"achievements", achievements.save()},
            {"account", {{"server_url", levelServerUrl}, {"username", levelServerAccountUsername}, {"auth_token", levelServerAuthToken}}}};
        if (!secretSave.save(secret)) {
            pendingAchievementSave.failed(SDL_GetTicks());
            if (!PLATFORMER_IOS || (!IosAppSleep::sleeping && !audio.isLoading())) reportSecretSaveError();
            return false;
        }
        privateServer = levelServerUrl; privateToken = levelServerAuthToken;
        pendingAchievementSave.saved();
        return true;
    };
    auto flushPendingAchievements = [&](bool force) {
        if (pendingAchievementSave.pending() && (force || pendingAchievementSave.due(SDL_GetTicks())))
            (void)savePrivateData();
    };
    auto saveClientSettings = [&]() {
        if (!savePrivateData()) return;
        nlohmann::json j;
        j["logging"] = {{"game_log_enabled", enableGameLog}, {"save_logcat_to_file", saveLogcatToFile}};
        j["custom_character"] = CharacterCreator::save(characterAppearance);
        j["build_uuid"] = buildUuid;
        if (welcome3State != UpdateWelcome::State::Unknown) j["welcome_3_state"] = UpdateWelcome::encode(welcome3State);
        const bool savedFullscreen = PLATFORMER_MOBILE ? true : fullscreen;
        nlohmann::json settings;
        settings["ui"] = {
            {"show_optional_sidebar", showOptionalSidebar},
            {"edge_padding", uiEdgePadding},
            {"menu_padding", uiMenuPadding},
            {"native_text_resolution", nativeTextResolutionEnabled}
        };
        settings["display"] = {
            {"fullscreen", savedFullscreen},
            {"graphics_device", graphics.state.saved},
            {"show_fps_counter", defaultShowFpsCounter},
            {"fps_counter_mode", FpsCounter::encode(fpsCounterMode)},
            {"water_effects_enabled", waterEffectsEnabled},
            {"simplified_graphics", GraphicsEffects::simplified},
            {"vsync", vsyncEnabled},
            {"gameplay_fps_cap",gameplayFpsCap},{"render_fps_cap",renderFpsCap},
            {"ui_scale_percent", uiScalePercent},
            {"level_list_page_size", levelListPageSize}
        };
        settings["camera"] = {
            {"clamp_cam_x", clampCamX}
        };
        settings["debug"] = {
            {"show_fps_counter", defaultShowFpsCounter},
            {"show_detailed_debugger", defaultShowDetailedDebugger},
            {"show_hitboxes", defaultShowHitboxes},
            {"show_player_hitbox", defaultShowPlayerHitbox},
            {"show_debug_view", defaultShowDebugView},
            {"hide_unknown_object_types", defaultHideUnknownObjectTypes}
        };
        settings["audio"] = {
            {"menu_music_enabled", menuMusicEnabled},
            {"mute_all_audio", muteAllAudio},
            {"music_volume", musicVolume},
            {"sfx_volume", sfxVolume},
            {"ios_background_audio", IosBackgroundAudio::setting(iosBackgroundAudio)},
            {"quality", {{"sample_rate", audioQuality.rate}, {"pcm_depth", audioQuality.depth},
                         {"channels", audioQuality.channels}, {"buffer_frames", audioQuality.buffer},
                         {"max_voices", audioQuality.voices}}}
        };
        settings["controls"] = {
            {"move_left", (int)keybinds.moveLeft},
            {"move_right", (int)keybinds.moveRight},
            {"move_down", (int)keybinds.moveDown},
            {"slide", (int)keybinds.moveDown},
            {"jump", (int)keybinds.jump},
            {"pause", (int)keybinds.pause},
            {"android_pause_button_enabled", androidPauseButtonEnabled},
            {"controllers_enabled", InputSystem::enabled()},
            {"fix_jump_cancellation", movementCfg.fixJumpCancellation}
        };
        settings["gameplay"] = {
            {"power_management", powerManagementEnabled},
            {"low_power_mode", lowPowerModeEnabled},
            {"show_experimental_features", ExperimentPolicy::enabled(PLATFORMER_CLIENT_VERSION, showExperimentalFeatures)},
            {"level_select_enabled", levelSelectEnabled},
            {"debug_mode_enabled", debugModeEnabled},
            {"fast_travel_delay", fastTravelChangeDelay},
            {"active_save_slot_index", activeSaveSlotIndex}
        };
        settings["telemetry"] = {
            {"telemetry_webhook_url", telemetryWebhookUrl}
        };
        settings["network"] = {
            {"server_migration_notice_shown", serverSwapNoticeShown},
            {"level_server_url", levelServerUrl}
        };
        {
            nlohmann::json extra = nlohmann::json::array();
            for (bool v : extraSettings) extra.push_back(v);
            settings["extra_settings"] = std::move(extra);
        }
        j["settings"] = std::move(settings);

        // Legacy flat keys kept for backward compatibility.
        j["fullscreen"] = savedFullscreen;
        j["vsync"] = vsyncEnabled;
        j["gameplay_fps_cap"]=gameplayFpsCap; j["render_fps_cap"]=renderFpsCap;
        j["show_optional_sidebar"] = showOptionalSidebar;
        j["native_text_resolution"] = nativeTextResolutionEnabled;
        j["water_effects_enabled"] = waterEffectsEnabled;
        j["simplified_graphics"] = GraphicsEffects::simplified;
        j["clamp_cam_x"] = clampCamX;
        j["show_fps_counter"] = defaultShowFpsCounter;
        j["fps_counter_mode"] = FpsCounter::encode(fpsCounterMode);
        j["show_detailed_debugger"] = defaultShowDetailedDebugger;
        j["show_hitboxes"] = defaultShowHitboxes;
        j["show_player_hitbox"] = defaultShowPlayerHitbox;
        j["show_debug_view"] = defaultShowDebugView;
        j["hide_unknown_object_types"] = defaultHideUnknownObjectTypes;
        j["power_management"] = powerManagementEnabled;
        j["low_power_mode"] = lowPowerModeEnabled;
        j["show_experimental_features"] = ExperimentPolicy::enabled(PLATFORMER_CLIENT_VERSION, showExperimentalFeatures);
        j["level_select_enabled"] = levelSelectEnabled;
        j["debug_mode_enabled"] = debugModeEnabled;
        j["menu_music_enabled"] = menuMusicEnabled;
        j["mute_all_audio"] = muteAllAudio;
        j["key_move_left"] = (int)keybinds.moveLeft;
        j["key_move_right"] = (int)keybinds.moveRight;
        j["key_move_down"] = (int)keybinds.moveDown;
        j["key_slide"] = (int)keybinds.moveDown;
        j["key_jump"] = (int)keybinds.jump;
        j["key_pause"] = (int)keybinds.pause;
        j["android_pause_button_enabled"] = androidPauseButtonEnabled;
        j["graphics_device"] = graphics.state.saved;
        j["controllers_enabled"] = InputSystem::enabled();
        j["fix_jump_cancellation"] = movementCfg.fixJumpCancellation;
        j["ui_layout_version"] = 1;
        j["ui_scale_percent"] = uiScalePercent;
        j["ui_menu_padding"] = uiMenuPadding;
        j["ui_edge_padding"] = uiEdgePadding;
        j["level_list_page_size"] = levelListPageSize;
        j["extra_settings"] = j["settings"]["extra_settings"];
        j["telemetry_webhook_url"] = telemetryWebhookUrl;
        j["level_server_url"] = levelServerUrl;
        j["fast_travel_delay"] = fastTravelChangeDelay;
        j["active_save_slot_index"] = activeSaveSlotIndex;
        j["music_volume"] = musicVolume;
        j["sfx_volume"] = sfxVolume;
        auto tryWriteSettings = [&](const std::string& path) -> bool {
            try {
                std::filesystem::path p(path);
                if (p.has_parent_path()) {
                    std::error_code ec;
                    std::filesystem::create_directories(p.parent_path(), ec);
                }
                const std::filesystem::path tmp = p.string() + ".tmp";
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (!out.is_open()) return false;
                out << j.dump(2);
                out.flush();
                if (!out.good()) return false;
                out.close();
                std::error_code ec;
                std::filesystem::rename(tmp, p, ec);
                if (ec) {
                    // Replace existing target if rename can't overwrite.
                    std::filesystem::remove(p, ec);
                    ec.clear();
                    std::filesystem::rename(tmp, p, ec);
                    if (ec) return false;
                }
                return true;
            } catch (...) {
                return false;
            }
        };
        if (!tryWriteSettings(clientSettingsPath)) {
            if (!tryWriteSettings(localClientSettingsPath)) reportSecretSaveError();
        }
        // Remove legacy private values from the edition's old local config as
        // well, even when a newer primary config supplied the current settings.
        if (localClientSettingsPath != clientSettingsPath) {
            try {
                const std::string oldText = ReadTextFile(localClientSettingsPath);
                if (!oldText.empty() && std::filesystem::is_regular_file(std::filesystem::symlink_status(localClientSettingsPath))) {
                    auto old = nlohmann::json::parse(oldText);
                    auto scrubbed = old; SecretData::scrubLegacy(scrubbed);
                    if (scrubbed != old) {
                        // Only this existing file is writable beside the executable.
                        // The encrypted save is durable before plaintext cleanup.
                        std::ofstream legacy(localClientSettingsPath, std::ios::binary | std::ios::trunc);
                        if (legacy) { legacy << scrubbed.dump(2); legacy.flush(); }
                        if (!legacy.good()) reportSecretSaveError();
                    }
                }
            } catch (...) { reportSecretSaveError(); }
        }
    };
    IosAppSleep::Hook appSleep([&](bool asleep) {
        if (asleep) saveClientSettings();
        else if (PLATFORMER_IOS) {
            audio.setLoading(true);
            DrawSilentLoadingScreen(ren, loadingLabel, slimLoading);
        }
        audio.setSleeping(asleep);
    });
    IosAppSleep::ReadyHook loadingComplete([&]() {
        if (PLATFORMER_IOS && !privateLoadPending) audio.setLoading(false);
    });
    {
        auto applyClientSettingsJson = [&](const nlohmann::json& j) {
            if (j.contains("achievements")) achievements.load(j["achievements"]);
            if (j.contains("custom_character")) characterAppearance = CharacterCreator::load(j["custom_character"]);
            auto parseScancode = [](const nlohmann::json& v, SDL_Scancode fallback) -> SDL_Scancode {
                if (!v.is_number_integer()) return fallback;
                const int raw = v.get<int>();
                if (raw <= (int)SDL_SCANCODE_UNKNOWN || raw >= (int)SDL_SCANCODE_COUNT) return fallback;
                return (SDL_Scancode)raw;
            };
            const bool hasStructured = j.contains("settings") && j["settings"].is_object();
            if (j.contains("show_optional_sidebar") && j["show_optional_sidebar"].is_boolean()) {
                showOptionalSidebar = j["show_optional_sidebar"].get<bool>();
            }
            if (hasStructured) {
                const auto& s = j["settings"];
                if (s.contains("display") && s["display"].is_object()) {
                    const auto& d = s["display"];
                    if(d.contains("gameplay_fps_cap") && d["gameplay_fps_cap"].is_number_integer()) gameplayFpsCap=FrameRateCaps::sanitize(d["gameplay_fps_cap"].get<int>());
                    if(d.contains("render_fps_cap") && d["render_fps_cap"].is_number_integer()) renderFpsCap=FrameRateCaps::sanitize(d["render_fps_cap"].get<int>());
                    if (d.contains("fullscreen") && d["fullscreen"].is_boolean()) fullscreen = d["fullscreen"].get<bool>();
                    if (d.contains("vsync") && d["vsync"].is_boolean()) vsyncEnabled = d["vsync"].get<bool>();
                    if (d.contains("water_effects_enabled") && d["water_effects_enabled"].is_boolean())
                        waterEffectsEnabled = d["water_effects_enabled"].get<bool>();
                    if (d.contains("simplified_graphics") && d["simplified_graphics"].is_boolean())
                        GraphicsEffects::simplified=d["simplified_graphics"].get<bool>();
                    if (d.contains("level_list_page_size") && d["level_list_page_size"].is_number_integer())
                        levelListPageSize = LevelListPagination::clamp(d["level_list_page_size"].get<int>());
                    if (d.contains("ui_scale_percent") && d["ui_scale_percent"].is_number_integer()) {
                        uiScalePercent = UiScale::savedPercent(d["ui_scale_percent"].get<int>(), j.contains("ui_layout_version"));
                    }
                }
                if (s.contains("ui") && s["ui"].is_object()) {
                    const auto& ui = s["ui"];
                    if (ui.contains("show_optional_sidebar") && ui["show_optional_sidebar"].is_boolean()) {
                        showOptionalSidebar = ui["show_optional_sidebar"].get<bool>();
                    }
                    if (ui.contains("edge_padding") && ui["edge_padding"].is_number_integer()) {
                        uiEdgePadding = UiScale::clampEdgePadding(ui["edge_padding"].get<int>());
                    }
                    if (ui.contains("menu_padding") && ui["menu_padding"].is_number_integer())
                        uiMenuPadding = UiScale::clampMenuPadding(ui["menu_padding"].get<int>());
                    if (ui.contains("native_text_resolution") && ui["native_text_resolution"].is_boolean()) {
                        nativeTextResolutionEnabled = ui["native_text_resolution"].get<bool>();
                    }
                }
                if (s.contains("camera") && s["camera"].is_object()) {
                    const auto& c = s["camera"];
                    if (c.contains("clamp_cam_x") && c["clamp_cam_x"].is_boolean()) clampCamX = c["clamp_cam_x"].get<bool>();
                }
                if (s.contains("debug") && s["debug"].is_object()) {
                    const auto& d = s["debug"];
                    if (d.contains("show_fps_counter") && d["show_fps_counter"].is_boolean()) defaultShowFpsCounter = d["show_fps_counter"].get<bool>();
                    if (d.contains("show_detailed_debugger") && d["show_detailed_debugger"].is_boolean()) defaultShowDetailedDebugger = d["show_detailed_debugger"].get<bool>();
                    if (d.contains("show_hitboxes") && d["show_hitboxes"].is_boolean()) defaultShowHitboxes = d["show_hitboxes"].get<bool>();
                    if (d.contains("show_player_hitbox") && d["show_player_hitbox"].is_boolean()) defaultShowPlayerHitbox = d["show_player_hitbox"].get<bool>();
                    if (d.contains("show_debug_view") && d["show_debug_view"].is_boolean()) defaultShowDebugView = d["show_debug_view"].get<bool>();
                    if (d.contains("hide_unknown_object_types") && d["hide_unknown_object_types"].is_boolean()) defaultHideUnknownObjectTypes = d["hide_unknown_object_types"].get<bool>();
                }
                // The FPS counter is a normal display option. Older settings
                // stored its visibility under debug; the display entry takes precedence.
                if (s.contains("display") && s["display"].is_object()) {
                    const auto& d = s["display"];
                    if (d.contains("show_fps_counter") && d["show_fps_counter"].is_boolean()) defaultShowFpsCounter = d["show_fps_counter"].get<bool>();
                    if (d.contains("fps_counter_mode") && d["fps_counter_mode"].is_string()) fpsCounterMode = FpsCounter::decode(d["fps_counter_mode"].get<std::string>());
                }
                if (s.contains("audio") && s["audio"].is_object()) {
                    const auto& a = s["audio"];
                    if (a.contains("menu_music_enabled") && a["menu_music_enabled"].is_boolean()) menuMusicEnabled = a["menu_music_enabled"].get<bool>();
                    if (a.contains("mute_all_audio") && a["mute_all_audio"].is_boolean()) muteAllAudio = a["mute_all_audio"].get<bool>();
                    if (a.contains("music_volume") && a["music_volume"].is_number_integer()) musicVolume = std::clamp(a["music_volume"].get<int>(), 0, 128);
                    if (a.contains("sfx_volume") && a["sfx_volume"].is_number_integer()) sfxVolume = std::clamp(a["sfx_volume"].get<int>(), 0, 128);
                    if (a.contains("quality") && a["quality"].is_object()) {
                        const auto& q = a["quality"];
                        auto readPreset = [&](const char* key, int fallback) {
                            const auto it = q.find(key);
                            return it != q.end() && it->is_number_integer() && *it >= 0 && *it <= 100000
                                ? it->get<int>() : fallback;
                        };
                        audioQuality = AudioQuality::validated({
                            readPreset("sample_rate", audioQuality.rate), readPreset("pcm_depth", audioQuality.depth),
                            readPreset("channels", audioQuality.channels), readPreset("buffer_frames", audioQuality.buffer),
                            readPreset("max_voices", audioQuality.voices)});
                    }
                    if (a.contains("ios_background_audio") && a["ios_background_audio"].is_string())
                        iosBackgroundAudio = IosBackgroundAudio::parse(a["ios_background_audio"].get<std::string>());
                }
                if (s.contains("controls") && s["controls"].is_object()) {
                    const auto& c = s["controls"];
                    if (c.contains("move_left")) keybinds.moveLeft = parseScancode(c["move_left"], keybinds.moveLeft);
                    if (c.contains("move_right")) keybinds.moveRight = parseScancode(c["move_right"], keybinds.moveRight);
                    if (c.contains("move_down")) keybinds.moveDown = parseScancode(c["move_down"], keybinds.moveDown);
                    if (c.contains("jump")) keybinds.jump = parseScancode(c["jump"], keybinds.jump);
                    if (c.contains("pause")) keybinds.pause = parseScancode(c["pause"], keybinds.pause);
                    if (c.contains("android_pause_button_enabled") && c["android_pause_button_enabled"].is_boolean())
                        androidPauseButtonEnabled = c["android_pause_button_enabled"].get<bool>();
                    if (c.contains("controllers_enabled") && c["controllers_enabled"].is_boolean())
                        InputSystem::setEnabled(c["controllers_enabled"].get<bool>());
                    if (c.contains("fix_jump_cancellation") && c["fix_jump_cancellation"].is_boolean())
                        movementCfg.fixJumpCancellation = c["fix_jump_cancellation"].get<bool>();
                    if (c.contains("slide")) keybinds.moveDown = parseScancode(c["slide"], keybinds.moveDown);
                    else MigrateLegacySlideBindings(keybinds);
                }
                if (s.contains("gameplay") && s["gameplay"].is_object()) {
                    const auto& g = s["gameplay"];
                    if (g.contains("power_management") && g["power_management"].is_boolean()) powerManagementEnabled = g["power_management"].get<bool>();
                    if (g.contains("low_power_mode") && g["low_power_mode"].is_boolean()) lowPowerModeEnabled = g["low_power_mode"].get<bool>();
                    if (g.contains("show_experimental_features") && g["show_experimental_features"].is_boolean()) {
                        showExperimentalFeatures = ExperimentPolicy::enabled(PLATFORMER_CLIENT_VERSION, g["show_experimental_features"].get<bool>());
                    }
                    if (g.contains("level_select_enabled") && g["level_select_enabled"].is_boolean()) {
                        levelSelectEnabled = g["level_select_enabled"].get<bool>();
                    }
                    if (g.contains("debug_mode_enabled") && g["debug_mode_enabled"].is_boolean()) debugModeEnabled = g["debug_mode_enabled"].get<bool>();
                    if (g.contains("fast_travel_delay") && g["fast_travel_delay"].is_number()) {
                        // Deprecated: delay removed in favor of immediate smooth transitions.
                        fastTravelChangeDelay = 0.0f;
                    }
                    if (g.contains("active_save_slot_index") && g["active_save_slot_index"].is_number_integer()) {
                        activeSaveSlotIndex = std::clamp(g["active_save_slot_index"].get<int>(), 0, kSaveSlotCount - 1);
                    }
                }
                if (s.contains("telemetry") && s["telemetry"].is_object()) {
                    const auto& t = s["telemetry"];
                    if (t.contains("telemetry_webhook_url") && t["telemetry_webhook_url"].is_string()) {
                        telemetryWebhookUrl = t["telemetry_webhook_url"].get<std::string>();
                    }
                }
                auto applyNonEmptyNetworkString = [](const nlohmann::json& obj, const char* key, std::string& out) {
                    if (!obj.contains(key) || !obj[key].is_string()) return;
                    const std::string value = obj[key].get<std::string>();
                    if (!value.empty()) out = value;
                };
                if (s.contains("network") && s["network"].is_object()) {
                    const auto& n = s["network"];
                    if (n.contains("server_migration_notice_shown") && n["server_migration_notice_shown"].is_boolean()) {
                        serverSwapNoticeShown = n["server_migration_notice_shown"].get<bool>();
                    }
                    applyNonEmptyNetworkString(n, "level_server_url", levelServerUrl);
                    if (levelServerUrl.empty()) applyNonEmptyNetworkString(n, "level_api_url", levelServerUrl);
                    applyNonEmptyNetworkString(n, "level_server_auth_token", levelServerAuthToken);
                    if (levelServerAuthToken.empty()) applyNonEmptyNetworkString(n, "level_api_auth_token", levelServerAuthToken);
                    applyNonEmptyNetworkString(n, "level_server_account_username", levelServerAccountUsername);
                    if (levelServerAccountUsername.empty()) applyNonEmptyNetworkString(n, "level_api_account_username", levelServerAccountUsername);
                }
                if (s.contains("extra_settings") && s["extra_settings"].is_array()) {
                    const auto& a = s["extra_settings"];
                    for (size_t i = 0; i < extraSettings.size() && i < a.size(); ++i) {
                        if (a[i].is_boolean()) extraSettings[i] = a[i].get<bool>();
                    }
                }
                return;
            }

            // Legacy flat format fallback.
            if (j.contains("fullscreen") && j["fullscreen"].is_boolean()) fullscreen = j["fullscreen"].get<bool>();
            if (j.contains("vsync") && j["vsync"].is_boolean()) vsyncEnabled = j["vsync"].get<bool>();
            if (j.contains("clamp_cam_x") && j["clamp_cam_x"].is_boolean()) clampCamX = j["clamp_cam_x"].get<bool>();
            if (j.contains("show_fps_counter") && j["show_fps_counter"].is_boolean()) defaultShowFpsCounter = j["show_fps_counter"].get<bool>();
            if (j.contains("fps_counter_mode") && j["fps_counter_mode"].is_string()) fpsCounterMode = FpsCounter::decode(j["fps_counter_mode"].get<std::string>());
            if (j.contains("show_detailed_debugger") && j["show_detailed_debugger"].is_boolean()) defaultShowDetailedDebugger = j["show_detailed_debugger"].get<bool>();
            if (j.contains("show_hitboxes") && j["show_hitboxes"].is_boolean()) defaultShowHitboxes = j["show_hitboxes"].get<bool>();
            if (j.contains("show_player_hitbox") && j["show_player_hitbox"].is_boolean()) defaultShowPlayerHitbox = j["show_player_hitbox"].get<bool>();
            if (j.contains("show_debug_view") && j["show_debug_view"].is_boolean()) defaultShowDebugView = j["show_debug_view"].get<bool>();
            if (j.contains("hide_unknown_object_types") && j["hide_unknown_object_types"].is_boolean()) defaultHideUnknownObjectTypes = j["hide_unknown_object_types"].get<bool>();
            if (j.contains("power_management") && j["power_management"].is_boolean()) powerManagementEnabled = j["power_management"].get<bool>();
            if (j.contains("low_power_mode") && j["low_power_mode"].is_boolean()) lowPowerModeEnabled = j["low_power_mode"].get<bool>();
            if (j.contains("show_experimental_features") && j["show_experimental_features"].is_boolean()) {
                showExperimentalFeatures = ExperimentPolicy::enabled(PLATFORMER_CLIENT_VERSION, j["show_experimental_features"].get<bool>());
            }
            if (j.contains("level_select_enabled") && j["level_select_enabled"].is_boolean()) {
                levelSelectEnabled = j["level_select_enabled"].get<bool>();
            }
            if (j.contains("debug_mode_enabled") && j["debug_mode_enabled"].is_boolean()) debugModeEnabled = j["debug_mode_enabled"].get<bool>();
            if (j.contains("menu_music_enabled") && j["menu_music_enabled"].is_boolean()) menuMusicEnabled = j["menu_music_enabled"].get<bool>();
            if (j.contains("mute_all_audio") && j["mute_all_audio"].is_boolean()) muteAllAudio = j["mute_all_audio"].get<bool>();
            if (j.contains("active_save_slot_index") && j["active_save_slot_index"].is_number_integer()) {
                activeSaveSlotIndex = std::clamp(j["active_save_slot_index"].get<int>(), 0, kSaveSlotCount - 1);
            }
            if (j.contains("key_move_left")) keybinds.moveLeft = parseScancode(j["key_move_left"], keybinds.moveLeft);
            if (j.contains("key_move_right")) keybinds.moveRight = parseScancode(j["key_move_right"], keybinds.moveRight);
            if (j.contains("key_move_down")) keybinds.moveDown = parseScancode(j["key_move_down"], keybinds.moveDown);
            if (j.contains("key_jump")) keybinds.jump = parseScancode(j["key_jump"], keybinds.jump);
            if (j.contains("key_pause")) keybinds.pause = parseScancode(j["key_pause"], keybinds.pause);
            if (j.contains("android_pause_button_enabled") && j["android_pause_button_enabled"].is_boolean())
                androidPauseButtonEnabled = j["android_pause_button_enabled"].get<bool>();
            if (j.contains("controllers_enabled") && j["controllers_enabled"].is_boolean())
                InputSystem::setEnabled(j["controllers_enabled"].get<bool>());
            if (j.contains("fix_jump_cancellation") && j["fix_jump_cancellation"].is_boolean())
                movementCfg.fixJumpCancellation = j["fix_jump_cancellation"].get<bool>();
            if (j.contains("key_slide")) keybinds.moveDown = parseScancode(j["key_slide"], keybinds.moveDown);
            else if (j.contains("key_move_down") || j.contains("key_jump")) MigrateLegacySlideBindings(keybinds);
            if (j.contains("ui_scale_percent") && j["ui_scale_percent"].is_number_integer()) {
                uiScalePercent = UiScale::savedPercent(j["ui_scale_percent"].get<int>(), j.contains("ui_layout_version"));
            }
            if (j.contains("level_list_page_size") && j["level_list_page_size"].is_number_integer())
                levelListPageSize = LevelListPagination::clamp(j["level_list_page_size"].get<int>());
            if (j.contains("ui_menu_padding") && j["ui_menu_padding"].is_number_integer())
                uiMenuPadding = UiScale::clampMenuPadding(j["ui_menu_padding"].get<int>());
            if (j.contains("ui_edge_padding") && j["ui_edge_padding"].is_number_integer()) {
                uiEdgePadding = UiScale::clampEdgePadding(j["ui_edge_padding"].get<int>());
            }
            if (j.contains("native_text_resolution") && j["native_text_resolution"].is_boolean()) {
                nativeTextResolutionEnabled = j["native_text_resolution"].get<bool>();
            }
            if(j.contains("gameplay_fps_cap") && j["gameplay_fps_cap"].is_number_integer()) gameplayFpsCap=FrameRateCaps::sanitize(j["gameplay_fps_cap"].get<int>());
            if(j.contains("render_fps_cap") && j["render_fps_cap"].is_number_integer()) renderFpsCap=FrameRateCaps::sanitize(j["render_fps_cap"].get<int>());
            if(j.contains("simplified_graphics")&&j["simplified_graphics"].is_boolean())GraphicsEffects::simplified=j["simplified_graphics"].get<bool>();
            if (j.contains("water_effects_enabled") && j["water_effects_enabled"].is_boolean()) {
                waterEffectsEnabled = j["water_effects_enabled"].get<bool>();
            }
            if (j.contains("extra_settings") && j["extra_settings"].is_array()) {
                const auto& a = j["extra_settings"];
                for (size_t i = 0; i < extraSettings.size() && i < a.size(); ++i) {
                    if (a[i].is_boolean()) extraSettings[i] = a[i].get<bool>();
                }
            }
            if (j.contains("telemetry_webhook_url") && j["telemetry_webhook_url"].is_string()) {
                telemetryWebhookUrl = j["telemetry_webhook_url"].get<std::string>();
            }
            auto applyNonEmptyLegacyNetworkString = [](const nlohmann::json& obj, const char* key, std::string& out) {
                if (!obj.contains(key) || !obj[key].is_string()) return;
                const std::string value = obj[key].get<std::string>();
                if (!value.empty()) out = value;
            };
            applyNonEmptyLegacyNetworkString(j, "level_server_url", levelServerUrl);
            if (levelServerUrl.empty()) applyNonEmptyLegacyNetworkString(j, "level_api_url", levelServerUrl);
            applyNonEmptyLegacyNetworkString(j, "level_server_auth_token", levelServerAuthToken);
            if (levelServerAuthToken.empty()) applyNonEmptyLegacyNetworkString(j, "level_api_auth_token", levelServerAuthToken);
            applyNonEmptyLegacyNetworkString(j, "level_server_account_username", levelServerAccountUsername);
            if (levelServerAccountUsername.empty()) applyNonEmptyLegacyNetworkString(j, "level_api_account_username", levelServerAccountUsername);
            if (j.contains("fast_travel_delay") && j["fast_travel_delay"].is_number()) {
                // Deprecated: delay removed in favor of immediate smooth transitions.
                fastTravelChangeDelay = 0.0f;
            }
            if (j.contains("music_volume") && j["music_volume"].is_number_integer()) musicVolume = std::clamp(j["music_volume"].get<int>(), 0, 128);
            if (j.contains("sfx_volume") && j["sfx_volume"].is_number_integer()) sfxVolume = std::clamp(j["sfx_volume"].get<int>(), 0, 128);
        };

        std::string text = ReadTextFile(clientSettingsPath);
        if (text.empty() && clientSettingsPath != localClientSettingsPath) {
            text = ReadTextFile(localClientSettingsPath);
        }
        if (!text.empty()) {
            nlohmann::json j;
            try { j = nlohmann::json::parse(text); } catch (...) { j = nlohmann::json(); }
            applyClientSettingsJson(j);
        } else {
            const std::string placeholderPath = "assets/client_settings.json";
            const std::string placeholderText = ReadTextFile(placeholderPath);
            bool usedPlaceholder = false;
            if (!placeholderText.empty()) {
                nlohmann::json j;
                try { j = nlohmann::json::parse(placeholderText); } catch (...) { j = nlohmann::json(); }
                if (!j.is_null()) {
                    applyClientSettingsJson(j);
                    usedPlaceholder = true;
                }
            }
            if (usedPlaceholder) {
                SDL_Log("Initialized client settings from placeholder: %s", placeholderPath.c_str());
            }
        }
        (void)loadPrivateData();
        saveClientSettings();
    }
#if PLATFORMER_MOBILE
    fullscreen = true;
#endif
    if (levelServerUrl.find("firebasedatabase.app") != std::string::npos ||
        levelServerUrl.find("firebaseio.com") != std::string::npos ||
        levelServerUrl.find("benno111.github.io/Dorfplatformer-API") != std::string::npos) {
        try {
            const auto cfg = nlohmann::json::parse(ReadTextFile("assets/config.json"));
            levelServerUrl = cfg.value("level_server_url", std::string());
        } catch (...) { levelServerUrl.clear(); }
        levelServerAuthToken.clear();
        levelServerAccountUsername.clear();
        saveClientSettings();
    }
    // The compiled release identity, not editable client settings, controls experiments.
    if (!ExperimentPolicy::versionAllows(PLATFORMER_CLIENT_VERSION)) showExperimentalFeatures = false;
    if (Edition::lite) {
        levelSelectEnabled = false;
        showExperimentalFeatures = false;
        characterAppearance = CharacterCreator::Appearance{};
        levelServerUrl.clear();
        levelServerAuthToken.clear();
        levelServerAccountUsername.clear();
    }
    // The account manager is hosted by the selected game server.
    accountManagerUrl = levelServerUrl;
    SetLevelServerUrl(levelServerUrl);
    SetLevelServerAuthToken(levelServerAuthToken);
    SetLevelServerAccountUsername(levelServerAccountUsername);
    UiScale::preferences = {uiScalePercent,uiEdgePadding,uiMenuPadding};
    SetNativeTextResolutionEnabled(nativeTextResolutionEnabled);
    if (!levelServerUrl.empty()) {
        SDL_Log("Level server: %s", levelServerUrl.c_str());
    }
    if (!levelServerAuthToken.empty()) {
        SDL_Log("Level server auth token configured");
    }
    if (!levelServerAccountUsername.empty()) {
        SDL_Log("Level server account configured");
    }
    if (!GameSandbox::sealRuntime()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Limited process protection",
            "Local IPC restrictions could not be enabled. Native mods are disabled.", nullptr);
    }
    if (GameSandbox::nativeModsAllowed() && !AndroidRetirement::active()) nativeMods.start();
    bool debuggerAttachedDebugOverride = false;
    bool effectiveDevToolsEnabled = allowDevTools;
    auto refreshDebuggerDebugOverride = [&]() {
        debuggerAttachedDebugOverride = isDebuggerAttachedToGameProcess();
        effectiveDevToolsEnabled = debuggerAttachedDebugOverride;
    };
    auto effectiveDebugModeEnabled = [&]() -> bool {
        return debuggerAttachedDebugOverride;
    };
    auto effectiveDebugToolsEnabled = [&]() -> bool {
        refreshDebuggerDebugOverride();
        return effectiveDevToolsEnabled && effectiveDebugModeEnabled();
    };
    refreshDebuggerDebugOverride();
    if (debuggerAttachedDebugOverride) {
        const char* debuggerNotice =
            "A debugger is attached, so deeper in-game debug tools are enabled for this run.\n\n"
            "Useful controls include F5 for the detailed debugger, F4 to change debugger tabs, "
            "F8/F12 for hitbox and debug overlays, and F2/F1 for replay recording/playback.\n\n"
            "Save data warning: saves made while the debugger is attached record debug mode metadata. "
            "Use a separate save slot or back up your saves before testing destructive states, crashes, "
            "or level transitions. Let saves finish, then exit the game cleanly before detaching the debugger "
            "or terminating the process.";
        if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,
                "Debugger attached",
                debuggerNotice,
                win)) {
            SDL_Log("Could not show debugger startup notice: %s", SDL_GetError());
        }
    }
    if (!effectiveDebugToolsEnabled()) {
        defaultShowDetailedDebugger = false;
        defaultShowHitboxes = false;
        defaultShowPlayerHitbox = false;
        defaultShowDebugView = false;
        defaultHideUnknownObjectTypes = true;
    }
    auto applyRenderVsync = [&]() {
#if SDL_VERSION_ATLEAST(2, 0, 18)
        if (SDL_RenderSetVSync(ren, vsyncEnabled ? 1 : 0) != 0) {
            SDL_Log("Could not set renderer VSync=%d: %s", vsyncEnabled ? 1 : 0, SDL_GetError());
        }
#else
        SDL_Log("Renderer VSync toggle unsupported on this SDL version.");
#endif
    };
    if (fullscreen) {
        if (!applyFullscreen(true)) fullscreen = false;
    }
    applyRenderVsync();
    SDL_Log("Build UUID: %s", buildUuid.c_str());
    auto applyAudioVolumes = [&]() {
        audio.applyVolumes(muteAllAudio, musicVolume, sfxVolume);
        audio.setBackgroundAudioMode(iosBackgroundAudio);
    };
    applyAudioVolumes();
    // Existing installs start with their previous defaults; replay stored quality after settings load.
    if (audioQuality != audio.quality()) {
        if (audio.reloadQuality(audioQuality) != AudioQuality::ReloadResult::Applied) {
            audioQuality = audio.quality();
            saveClientSettings();
        }
    }
    auto applyMenuMusicToggle = [&]() {
        audio.applyMenuMusicToggle(menuMusicEnabled);
    };
    auto telemetryEnabled = [&]() -> bool {
        return !Edition::lite && (extraSettings.size() > 44 ? extraSettings[44] : false);
    };
    auto sendDiscordTelemetry = [&](const std::string& event, const nlohmann::json& details) {
        try {
        if (AndroidRetirement::active() || !telemetryEnabled()) return;
        if (telemetryWebhookUrl.empty()) return;
#if defined(HAVE_CURL) && HAVE_CURL
        nlohmann::json embed;
        embed["title"] = "DF-New Telemetry";
        embed["description"] = event;
        embed["fields"] = nlohmann::json::array();
        for (auto it = details.begin(); it != details.end(); ++it) {
            nlohmann::json field;
            field["name"] = it.key();
            field["value"] = it->is_string() ? it->get<std::string>() : it->dump();
            field["inline"] = true;
            embed["fields"].push_back(std::move(field));
        }
        nlohmann::json payload;
        payload["username"] = "DF-New Telemetry";
        payload["embeds"] = nlohmann::json::array({embed});
        const std::string body = payload.dump();
        // Own the payload and URL; no game state or SDL renderer on the worker.
        (void)SubmitNetworkOperation([url = telemetryWebhookUrl, body] {
            if(AndroidRetirement::active())return;
            CURL* curl = curl_easy_init();
            if (!curl) return;
            struct curl_slist* headers = nullptr;
            headers = curl_slist_append(headers, "Content-Type: application/json");
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 3L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
                +[](char*, size_t size, size_t count, void*) -> size_t { return size * count; });
            ConfigureNetworkTls(curl);
            const CURLcode rc = curl_easy_perform(curl);
            long code = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
            if (rc != CURLE_OK || code < 200 || code >= 300) {
                SoundEvents::emit(SoundEvents::Event::Error);
                SDL_Log("telemetry: webhook failed code=%ld curl=%d", code, (int)rc);
            }
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
        });
#else
        (void)event;
        (void)details;
#endif
        } catch (const std::exception& e) {
            SDL_Log("telemetry: exception: %s", e.what());
        } catch (...) {
            SDL_Log("telemetry: unknown exception");
        }
    };
    sendDiscordTelemetry("startup", {
        {"build_uuid", buildUuid},
        {"version", appVersion},
        {"platform", SDL_GetPlatform() ? SDL_GetPlatform() : "unknown"},
        {"video_driver", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "unknown"},
        {"audio_driver", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "unknown"}
    });
    finishStartupLoading();
    LevelManager levelManager;
    const auto campaignCoinCatalog = CampaignCoins::catalog();
    Uint64 nextAudioRecoverTick = 0;
    auto recoverAudioIfNeeded = [&](bool inLevel) {
        if (!audioRecoveryEnabled) return;
        if (audio.isReady()) return;
        const Uint64 nowTick = SDL_GetTicks();
        if (nowTick < nextAudioRecoverTick) return;
        nextAudioRecoverTick = nowTick + 1500;
        SDL_Log("audio.recover: restarting audio backend (inLevel=%d)", inLevel ? 1 : 0);
        audio.shutdown();
        if (!audio.initialize()) {
            ++audioRecoverFailures;
            SDL_Log("audio.recover: initialize failed");
            if (audioRecoverFailures >= kMaxAudioRecoverFailures) {
                audioRecoveryEnabled = false;
                SDL_Log("audio.recover: disabled after %d consecutive failures", audioRecoverFailures);
            }
            return;
        }
        audioRecoverFailures = 0;
        audio.loadGlobalAssets();
        applyAudioVolumes();
        if (inLevel) {
            audio.loadLevelMusic(levelManager.musicPath());
        } else {
            applyMenuMusicToggle();
        }
        SDL_Log("audio.recover: restart ok");
    };
    bool running = true;
    int currentLevelThemeOverride = 0;
    // Loads only the active world's background sheet and unloads all others.
    // Must be called whenever the active world changes (level selection or level transition).
    auto syncWorldBackground = [&]() {
        const int w = currentLevelThemeOverride > 0 ? currentLevelThemeOverride : levelManager.worldId();
        bgWorldIdForLoad = w;
        if (w != 1) { destroyTextureRef(bgTexWorld1); bgFrameByNameWorld1 = {}; bgFrameListWorld1 = {}; }
        if (w != 2) { destroyTextureRef(bgTexWorld2); bgFrameByNameWorld2 = {}; bgFrameListWorld2 = {}; }
        if (w != 4) { destroyTextureRef(bgTexWorld4); bgFrameByNameWorld4 = {}; bgFrameListWorld4 = {}; }
        if (w != 5) { destroyTextureRef(bgTexWorld5); bgFrameByNameWorld5 = {}; bgFrameListWorld5 = {}; }
        if (w != 6) { destroyTextureRef(bgTexWorld6); bgFrameByNameWorld6 = {}; bgAnimFramesWorld6 = {}; }
        if      (w == 1 && !bgTexWorld1) loadBgSheet(texPath("textures", "background_world1", "assets/Sheets/DF_Back_1-uhd.png"), texPath("plists", "background_world1", "assets/Sheets/DF_Back_1-uhd.plist"), bgTexWorld1, bgFrameByNameWorld1, &bgFrameListWorld1);
        else if (w == 2 && !bgTexWorld2) loadBgSheet(texPath("textures", "background_world2", "assets/Sheets/DF_Back_2-uhd.png"), texPath("plists", "background_world2", "assets/Sheets/DF_Back_2-uhd.plist"), bgTexWorld2, bgFrameByNameWorld2, &bgFrameListWorld2);
        else if (w == 4 && !bgTexWorld4) loadBgSheet(texPath("textures", "background_world4", "assets/Sheets/DF_Back_4-uhd.png"), texPath("plists", "background_world4", "assets/Sheets/DF_Back_4-uhd.plist"), bgTexWorld4, bgFrameByNameWorld4, &bgFrameListWorld4);
        else if (w == 5 && !bgTexWorld5) loadBgSheet(texPath("textures", "background_world5", "assets/Sheets/DF_Back_5-uhd.png"), texPath("plists", "background_world5", "assets/Sheets/DF_Back_5-uhd.plist"), bgTexWorld5, bgFrameByNameWorld5, &bgFrameListWorld5);
        else if (w == 6 && !bgTexWorld6) loadBgSheet(texPath("textures", "background_world6", "assets/Sheets/DF_Back_6-uhd.png"), texPath("plists", "background_world6", "assets/Sheets/DF_Back_6-uhd.plist"), bgTexWorld6, bgFrameByNameWorld6, &bgAnimFramesWorld6);
    };
    std::string currentFancyLevelName = "LEVEL";
    std::string currentAreaIdText = "1";
    auto buildFancyLevelName = [&]() -> std::string {
        const int worldId = levelManager.worldId();
        if (worldId <= 0) {
            return "LEVEL";
        }
        auto worldIt = worldNamesById.find(worldId);
        std::string worldName = (worldIt != worldNamesById.end()) ? worldIt->second : (std::string("WORLD ") + std::to_string(worldId));
        return worldName;
    };
    auto buildAreaIdText = [&]() -> std::string {
        const int areaId = levelManager.levelPartId();
        return std::to_string(std::max(1, areaId));
    };
    auto playSceneIntroCard = [&]() {
        if (!introCardTex) return;
        auto bgIt = introCardFrames.find("background");
        auto leftIt = introCardFrames.find("leftbar");
        auto topIt = introCardFrames.find("topsecion");
        if (bgIt == introCardFrames.end() || leftIt == introCardFrames.end() || topIt == introCardFrames.end()) return;

        const Frame& bgFrame = bgIt->second;
        const Frame& leftFrame = leftIt->second;
        const Frame& topFrame = topIt->second;
        if(slimLevelIntro) CancelNativeTextOverlay(ren);
        const Uint64 introStartNs = SDL_GetTicksNS();
        const double introDurationSec = SlimGameplay::introSeconds;
        auto lerp = [](double a, double b, double t) {
            return a + (b - a) * t;
        };
        auto stage = SlimGameplay::stage;

        while (running) {
            SDL_Event ev;
            while (IosAppSleep::pollEvent(&ev)) {
                if (ev.type == SDL_EVENT_QUIT) {
                    running = false;
                    return;
                }
                if (ev.type == SDL_EVENT_GAMEPAD_ADDED || ev.type == SDL_EVENT_GAMEPAD_REMOVED) {
                    InputSystem::DetectionEvent det;
                    while (input.pollDetectionEvent(det)) {
                        const char* typeStr = (det.type == InputSystem::DetectionEvent::Type::Connected) ? "connected" : "disconnected";
                        SDL_Log("controller %s: id=%d name=\"%s\" connected=%d", typeStr, (int)det.id, det.name.c_str(), det.connectedCount);
                    }
                }
            }

            const double elapsedSec = (double)(SDL_GetTicksNS() - introStartNs) / 1000000000.0;
            const double t = std::clamp(elapsedSec / introDurationSec, 0.0, 1.0);
            const double leftIn = stage(t, 0.00, 0.60);
            const double topIn = stage(t, 0.08, 0.60);
            const double bgIn = stage(t, 0.16, 0.68);
            const int fadeAlpha = (int)std::lround(255.0 * (1.0 - stage(t, 0.0, 0.42)));

            SDL_SetRenderTarget(ren, gameTarget);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);

            if(slimLevelIntro) {
                const int artW=std::max(1,bgFrame.rotated?bgFrame.rect.h:bgFrame.rect.w);
                const int artH=std::max(1,bgFrame.rotated?bgFrame.rect.w:bgFrame.rect.h);
                const int width=int(std::lround(double(artW)*kBaseScreenH/artH));
                renderFrame(ren,introCardTex,bgFrame,SDL_Rect{std::max(0,kBaseScreenW-width),0,width,kBaseScreenH});
                SlimGameplay::intro(ren,kBaseScreenW,kBaseScreenH,UiScale::preferences,t,
                    currentFancyLevelName,currentAreaIdText);
            } else {
                auto frameW = [](const Frame& f) { return f.rotated ? f.rect.h : f.rect.w; };
                auto frameH = [](const Frame& f) { return f.rotated ? f.rect.w : f.rect.h; };
                const int bgSrcW = std::max(1, frameW(bgFrame));
                const int bgSrcH = std::max(1, frameH(bgFrame));
                const int leftSrcW = std::max(1, frameW(leftFrame));
                const int leftSrcH = std::max(1, frameH(leftFrame));
                const int topSrcW = std::max(1, frameW(topFrame));
                const int topSrcH = std::max(1, frameH(topFrame));

                const int bgH = kBaseScreenH;
                const int bgW = (int)std::lround((double)bgSrcW * ((double)bgH / (double)bgSrcH));
                const int leftH = kBaseScreenH;
                const int leftW = (int)std::lround((double)leftSrcW * ((double)leftH / (double)leftSrcH));
                const int topW = kBaseScreenW;
                const int topH = (int)std::lround((double)topSrcH * ((double)topW / (double)topSrcW));
                const int bgTargetX = std::max(0, kBaseScreenW - bgW);

                SDL_Rect bgDst{
                    (int)std::lround(lerp((double)kBaseScreenW, (double)bgTargetX, bgIn)),
                    0,
                    bgW,
                    bgH
                };
                SDL_Rect leftDst{
                    (int)std::lround(lerp(-(double)leftW, 0.0, leftIn)),
                    0,
                    leftW,
                    leftH
                };
                SDL_Rect topDst{
                    0,
                    (int)std::lround(lerp(-(double)topH, 0.0, topIn)),
                    topW,
                    topH
                };

                renderFrame(ren, introCardTex, bgFrame, bgDst);
                renderFrame(ren, introCardTex, leftFrame, leftDst);
                renderFrame(ren, introCardTex, topFrame, topDst);
                if (SlimGameplay::introTextVisible(t)) {
                    std::string title = currentFancyLevelName;
                    int titleScale = introWorldNameStyle.scale;
                    const int titleMaxWidth = std::max(40, 2 * std::min(introWorldNameStyle.x, kBaseScreenW - introWorldNameStyle.x) - 24);
                    while (titleScale > 1 && MeasureTextWidth(titleScale, title) > titleMaxWidth) --titleScale;
                    if (MeasureTextWidth(titleScale, title) > titleMaxWidth) {
                        while (!title.empty() && MeasureTextWidth(titleScale, title + "...") > titleMaxWidth) {
                            size_t lastChar = title.size() - 1;
                            while (lastChar > 0 && (static_cast<unsigned char>(title[lastChar]) & 0xc0) == 0x80) --lastChar;
                            title.erase(lastChar);
                        }
                        title += "...";
                    }
                    const int worldW = MeasureTextWidth(titleScale, title);
                    const int worldX = introWorldNameStyle.x - worldW / 2;
                    const int areaW = MeasureTextWidth(introAreaIdStyle.scale, currentAreaIdText);
                    const int areaX = introAreaIdStyle.x - areaW / 2;
                    DrawGameText(ren, worldX, introWorldNameStyle.y, titleScale, title);
                    DrawTextColored(ren, areaX, introAreaIdStyle.y, introAreaIdStyle.scale, currentAreaIdText, SDL_Color{50, 210, 70, 255});
                }
            } // Original intro artwork
            if (fadeAlpha > 0) {
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, (Uint8)std::clamp(fadeAlpha, 0, 255));
                SDL_FRect fadeRect{0.0f, 0.0f, (float)kBaseScreenW, (float)kBaseScreenH};
                SDL_RenderFillRect(ren, &fadeRect);
            }

            SDL_SetRenderTarget(ren, nullptr);
            int ww = 0, wh = 0;
            getWindowSizeInPixelsCompat(win, ww, wh);
            SDL_Rect presentRect = computePresentRect(ww, wh, kBaseScreenW, kBaseScreenH, 1.0f);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, gameTarget, nullptr, &presentRect);
            SDL_RenderPresent(ren);

            if (t >= 1.0) break;
            SDL_Delay(1);
        }
    };
    Uint64 lastAchievementDraw = SDL_GetTicksNS();
    auto processAchievementToast = [&](int canvasW, int canvasH, bool paint) {
        flushPendingAchievements(false);
        // Draw last in game coordinates so the toast scales with the screen.
        const Uint64 now = SDL_GetTicksNS();
        achievements.tick(static_cast<float>(now - lastAchievementDraw) / 1000000000.0f);
        lastAchievementDraw = now;
        if (paint) {
            if (const auto* title = achievements.toast())
                AchievementToast::draw(ren, canvasW, canvasH, *title);
        }
    };
    auto drawAchievementToast = [&](int canvasW, int canvasH) {
        processAchievementToast(canvasW, canvasH, true);
    };
    uint64_t modLevelGeneration = 0;
    FrontendMenuContext frontendCtx{};
    frontendCtx.mods = &nativeMods;
    frontendCtx.restartGame = [&]() { saveClientSettings(); restartRequested = true; running = false; };
    frontendCtx.gameLogEnabled = &enableGameLog;
    frontendCtx.saveLogcatToFile = &saveLogcatToFile;
    frontendCtx.applyLoggingSettings = applyLoggingSettings;
    frontendCtx.getLogLines = [&]() { return gameLog.lines(); };
    frontendCtx.getLogPath = [&]() { return gameLog.path(); };
    frontendCtx.getLogcatStatus = [&]() { return logcatStatus; };
    frontendCtx.drawNotifications = drawAchievementToast;
    frontendCtx.achievements = &achievements;
    frontendCtx.campaignCoinCatalog = &campaignCoinCatalog;
    MigrateLegacyGameProgression(activeSaveSlotIndex);
    if (!UpgradeGameSaveSlots())
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SAVE: one or more slots could not be upgraded; original files retained");
    GameProgression progression = LoadGameProgression(activeSaveSlotIndex);
    const auto localBackupPath = std::filesystem::path(appSaveRootPath) / "backups" / "game.dfbackup";
    frontendCtx.localBackupPath = localBackupPath.u8string();
    frontendCtx.localBackup = [&](bool restore, const std::string& password) -> std::string {
        if (!privateDataInitialized) return "Protected save unavailable. Unlock the device and retry.";
        const LocalSaveBackup::Slots slots{GameSaveSlotPath(0), GameSaveSlotPath(1), GameSaveSlotPath(2)};
        LocalSaveBackup::Json archive, current;
        if (!restore) {
            if (!savePrivateData() || secretSave.load(current) != SecretData::Store::Result::Loaded)
                return "Could not authenticate protected save; backup cancelled.";
            if (!LocalSaveBackup::capture(slots, current, Edition::storageName, archive) ||
                !LocalSaveBackup::write(localBackupPath, archive, password))
                return "Backup failed. Previous backup preserved.";
            return "Encrypted backup saved to backups/game.dfbackup.";
        }
        if (!LocalSaveBackup::read(localBackupPath, password, archive))
            return "Could not decrypt backup. Check password and file.";
        if (!LocalSaveBackup::valid(archive, Edition::storageName))
            return "Invalid backup or wrong game edition.";
        if (secretSave.load(current) != SecretData::Store::Result::Loaded)
            return "Current protected save unavailable; no slots changed.";
        std::string error;
        if (!LocalSaveBackup::restore(slots, secretSave, current, archive, Edition::storageName, error)) return error;
        (void)loadPrivateData();
        pendingAchievementSave.saved();
        const bool upgraded = UpgradeGameSaveSlots();
        progression = LoadGameProgression(activeSaveSlotIndex);
        IosQuickResume::Store(appSaveRootPath, Edition::storageName).clear();
        if (!upgraded) return "Backup restored; some legacy slots could not be converted. Their original files were retained.";
        return "Backup restored. All three slots and protected achievements restored.";
    };
    frontendCtx.progression = &progression;
    frontendCtx.win = win;
    frontendCtx.ren = ren;
    frontendCtx.gameTarget = gameTarget;
    frontendCtx.gameTargetRef = &gameTarget;
    frontendCtx.baseScreenW = kBaseScreenW;
    frontendCtx.baseScreenH = kBaseScreenH;
    frontendCtx.buildUuid = buildUuid;
    frontendCtx.buildTimestamp = PLATFORMER_BUILD_TIMESTAMP;
    frontendCtx.buildTimezone = PLATFORMER_BUILD_TIMEZONE;
    frontendCtx.versionString = appVersion;
    frontendCtx.versionIdString = appVersionId;
    frontendCtx.updateManifestUrl = updateManifestUrl;
    frontendCtx.running = &running;
    frontendCtx.fullscreen = &fullscreen;
    frontendCtx.vsyncEnabled = &vsyncEnabled;
    frontendCtx.gameplayFpsCap=&gameplayFpsCap;frontendCtx.renderFpsCap=&renderFpsCap;
    frontendCtx.clampCamX = &clampCamX;
    frontendCtx.defaultShowFpsCounter = &defaultShowFpsCounter;
    frontendCtx.fpsCounterMode = &fpsCounterMode;
    frontendCtx.defaultShowDetailedDebugger = &defaultShowDetailedDebugger;
    frontendCtx.defaultShowHitboxes = &defaultShowHitboxes;
    frontendCtx.defaultShowPlayerHitbox = &defaultShowPlayerHitbox;
    frontendCtx.defaultShowDebugView = &defaultShowDebugView;
    frontendCtx.defaultHideUnknownObjectTypes = &defaultHideUnknownObjectTypes;
    frontendCtx.powerManagementEnabled = &powerManagementEnabled;
    frontendCtx.lowPowerModeEnabled = &lowPowerModeEnabled;
    frontendCtx.showExperimentalFeatures = &showExperimentalFeatures;
    frontendCtx.characterAppearance = &characterAppearance;
    frontendCtx.levelSelectEnabled = &levelSelectEnabled;
    frontendCtx.menuMusicEnabled = &menuMusicEnabled;
    frontendCtx.muteAllAudio = &muteAllAudio;
    frontendCtx.nativeTextResolutionEnabled = &nativeTextResolutionEnabled;
    frontendCtx.waterEffectsEnabled = &waterEffectsEnabled;
    frontendCtx.androidPauseButtonEnabled = &androidPauseButtonEnabled;
    frontendCtx.fixJumpCancellation = &movementCfg.fixJumpCancellation;
    frontendCtx.graphics = &graphics.state;
    frontendCtx.keyMoveLeft = &keybinds.moveLeft;
    frontendCtx.keyMoveRight = &keybinds.moveRight;
    frontendCtx.keyMoveDown = &keybinds.moveDown;
    frontendCtx.keyJump = &keybinds.jump;
    frontendCtx.keyPause = &keybinds.pause;
    frontendCtx.musicVolume = &musicVolume;
    frontendCtx.sfxVolume = &sfxVolume;
    frontendCtx.iosBackgroundAudio = &iosBackgroundAudio;
    frontendCtx.audioQuality = &audioQuality;
    frontendCtx.applyAudioQuality = [&](AudioQuality::Settings requested) -> std::string {
        const auto result = audio.reloadQuality(requested);
        if (result == AudioQuality::ReloadResult::Applied) {
            audioQuality = audio.quality();
            audioRecoverFailures = 0;
            audioRecoveryEnabled = true;
            saveClientSettings();
            return "Audio settings applied. " + audio.qualityOutputDescription() + ".";
        }
        if (result == AudioQuality::ReloadResult::Restored)
            return "Audio reload failed. Previous settings restored.";
        return "Audio unavailable. Previous settings retained; try again.";
    };
    frontendCtx.uiScalePercent = &uiScalePercent;
    frontendCtx.uiEdgePadding = &uiEdgePadding;
    frontendCtx.uiMenuPadding = &uiMenuPadding;
    frontendCtx.levelListPageSize = &levelListPageSize;
    frontendCtx.levelServerUrl = &levelServerUrl;
    frontendCtx.levelServerAuthToken = &levelServerAuthToken;
    frontendCtx.levelServerAccountUsername = &levelServerAccountUsername;
    frontendCtx.accountManagerUrl = &accountManagerUrl;
    frontendCtx.activeSaveSlotIndex = &activeSaveSlotIndex;
    frontendCtx.extraSettings = extraSettings.data();
    frontendCtx.extraSettingsCount = (int)extraSettings.size();
    frontendCtx.debuggerAttached = &debuggerAttachedDebugOverride;
    std::string frontendSelectedLevelPath;
    std::string frontendSelectedLevelName;
    frontendCtx.selectedLevelPath = &frontendSelectedLevelPath;
    frontendCtx.selectedLevelName = &frontendSelectedLevelName;
    frontendCtx.applyAudioVolumes = applyAudioVolumes;
    frontendCtx.applyMenuMusicToggle = applyMenuMusicToggle;
    frontendCtx.saveClientSettings = saveClientSettings;
    frontendCtx.showWelcome3 = &showWelcome3;
    frontendCtx.dismissWelcome3 = [&]() {
        showWelcome3 = false;
        welcome3State = UpdateWelcome::State::Done;
        saveClientSettings();
    };
#if !defined(_WIN32)
    if(!Edition::lite)SandboxUpdates::configureFile(std::filesystem::u8path(ResolveAssetPath("assets/config.json")), ReadUpdateManifest);
#endif
    if(!Edition::lite) {
    auto sandboxUpdateStatus = []() {
        DFSandboxUpdateStatus status{}; status.struct_size = sizeof(status);
        if (!SandboxPointers::api().update_status(&status)) {
            status.state = DF_UPDATE_ERROR;
            SDL_strlcpy(status.detail, "Sandbox updater is unavailable.", sizeof(status.detail));
        }
        return status;
    };
    frontendCtx.getUpdateChannel = []() -> std::string {
        if(SandboxPointers::api().update_action(DF_UPDATE_IS_NIGHTLY))return "nightly";
        if(SandboxPointers::api().update_action(DF_UPDATE_IS_PRERELEASE))return "prerelease";
        return "stable";
    };
    frontendCtx.selectUpdateChannel = [](const std::string& channel) {
        const auto action = channel=="stable" ? DF_UPDATE_SELECT_STABLE :
            channel=="prerelease" ? DF_UPDATE_SELECT_PRERELEASE :
            channel=="nightly" ? DF_UPDATE_SELECT_NIGHTLY : 0u;
        return action && SandboxPointers::api().update_action(action)!=0;
    };
    frontendCtx.getUpdaterStatusText = [sandboxUpdateStatus]() -> std::string {
        switch (sandboxUpdateStatus().state) {
            case DF_UPDATE_READY: return "READY";
            case DF_UPDATE_CHECKING: return "CHECKING";
            case DF_UPDATE_CURRENT: return "UP TO DATE";
            case DF_UPDATE_AVAILABLE: return "UPDATE FOUND - PRESS ENTER";
            case DF_UPDATE_NOT_CONFIGURED: return "NOT CONFIGURED";
            default: return "ERROR";
        }
    };
    frontendCtx.getUpdaterStatusDetail = [sandboxUpdateStatus]() { return std::string(sandboxUpdateStatus().detail); };
    frontendCtx.getUpdaterLatestVersionText = [sandboxUpdateStatus]() {
        const auto status = sandboxUpdateStatus();
        std::string latest = status.latest_game;
        if (status.latest_sandbox[0]) latest += " | Sandbox " + std::string(status.latest_sandbox);
        return latest;
    };
    frontendCtx.getUpdaterNotesText = [sandboxUpdateStatus]() { return std::string(sandboxUpdateStatus().notes); };
    frontendCtx.getUpdaterProgress01 = []() { return 0.0f; };
    frontendCtx.pollUpdaterAutoRelaunch = [sandboxUpdateStatus]() { (void)sandboxUpdateStatus(); };
    frontendCtx.launchUpdater = [&, sandboxUpdateStatus]() -> bool {
        const auto status = sandboxUpdateStatus();
        if (status.state != DF_UPDATE_AVAILABLE) return SandboxPointers::api().update_action(DF_UPDATE_CHECK) != 0;
#if PLATFORMER_MOBILE
        return SDL_OpenURL(SandboxUpdates::downloadUrl().c_str());
#else
        saveClientSettings();
        updateRequested = true; restartRequested = true; running = false;
        return true; // The healthy broker re-checks and performs the handoff.
#endif
    };
    }
    auto applyDynamicResolutionFromWindow = [&](bool force) -> bool {
        int winW = 0, winH = 0;
        getWindowSizeInPixelsCompat(win, winW, winH);
        if (winW <= 0 || winH <= 0) return true;

        float aspect = (float)winW / (float)winH;
        aspect = std::clamp(aspect, 4.0f / 3.0f, 32.0f / 9.0f);
        const int newBaseH = PLATFORMER_IOS ? winH : 1080;
        int newBaseW = PLATFORMER_IOS ? winW : std::max(1280, (int)std::lround((float)newBaseH * aspect));
        if (!PLATFORMER_IOS && (newBaseW & 1) != 0) ++newBaseW;
        const float newGameplayZoom = 3.0f * UiScale::menuScreenMultiplier(newBaseW, newBaseH);
        const int newGameplayW = std::max(1, (int)std::lround((float)newBaseW / newGameplayZoom));
        const int newGameplayH = std::max(1, (int)std::lround((float)newBaseH / newGameplayZoom));

        if (!force &&
            newBaseW == kBaseScreenW && newBaseH == kBaseScreenH &&
            newGameplayW == kGameplayViewW && newGameplayH == kGameplayViewH) {
            return true;
        }

        SDL_Texture* newGameTarget = SDL_CreateTexture(
            ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, newBaseW, newBaseH);
        SDL_Texture* newWorldTarget = SDL_CreateTexture(
            ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, newBaseW, newBaseH);
        if (!newGameTarget || !newWorldTarget) {
            if (newWorldTarget) SDL_DestroyTexture(newWorldTarget);
            if (newGameTarget) SDL_DestroyTexture(newGameTarget);
            SDL_Log("Dynamic resolution update failed: %s", SDL_GetError());
            return false;
        }
        SDL_SetTextureScaleMode(newWorldTarget, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(newGameTarget, canvasScaleMode);
        SDL_DestroyTexture(worldTarget);
        SDL_DestroyTexture(gameTarget);
        worldTarget = newWorldTarget;
        gameTarget = newGameTarget;
        kBaseScreenW = newBaseW;
        kBaseScreenH = newBaseH;
        kGameplayZoom = newGameplayZoom;
        kGameplayViewW = newGameplayW;
        kGameplayViewH = newGameplayH;
        frontendCtx.gameTarget = gameTarget;
        frontendCtx.baseScreenW = kBaseScreenW;
        frontendCtx.baseScreenH = kBaseScreenH;
        SDL_Log("Dynamic resolution updated: base=%dx%d gameplay=%dx%d window=%dx%d",
            kBaseScreenW, kBaseScreenH, kGameplayViewW, kGameplayViewH, winW, winH);
        return true;
    };
    frontendCtx.updateDynamicResolution = [&]() { (void)applyDynamicResolutionFromWindow(false); };
    applyDynamicResolutionFromWindow(true);
    // Enforce persisted startup audio state immediately.
    applyMenuMusicToggle();
    // Show the migration notice at first startup, then persist its dismissal.
    if (!Edition::lite && !serverSwapNoticeShown) {
        if (SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Game server changed",
                "We have moved to a new game server.\n\n"
                "Old server accounts do not transfer. Open Account Manager from "
                "Settings > Account to create a new account, then sign in there.\n\n"
                "Your local saves and levels are unchanged. Shared levels from the "
                "old server become available after the server operator imports them.", win)) {
            serverSwapNoticeShown = true;
            saveClientSettings();
        } else {
            SDL_Log("Could not show server migration notice: %s", SDL_GetError());
        }
    }
    // Never write defaults over a private save that is still protected after
    // unlock. Retry reads on the main thread behind a silent loading frame.
    for (int attempt = 0; privateLoadPending && running && attempt < 50; ++attempt) {
        SDL_Event event{};
        while (IosAppSleep::pollEvent(&event))
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_TERMINATING) running = false;
        if (!running) break;
        DrawSilentLoadingScreen(ren, loadingLabel, slimLoading);
        (void)loadPrivateData();
        if (privateLoadPending) SDL_Delay(100);
    }
    if (privateLoadPending && running) {
        privateLoadPending = false;
        reportSecretSaveError();
    }
    std::function<bool()> saveGameToDisk;
    IosQuickResume::Store quickResume(appSaveRootPath, Edition::storageName);
    auto pendingQuickResume = PLATFORMER_IOS && privateDataInitialized ? quickResume.load() : std::optional<nlohmann::json>{};
    // An iOS restored gameplay session normally skips the frontend entirely.
    if (running && showWelcome3 && pendingQuickResume) (void)runFrontendMenu(frontendCtx, false, true);
    while (running) {
        // Never retain a previous level's stack-capturing save callback.
        saveGameToDisk = {};
        if (pendingQuickResume) {
            const auto path = pendingQuickResume->at("snapshot").at("level_path").get<std::string>();
            bool compatible = false;
            try {
                LevelLoadSafety::ScopedReadLimit boundedLevelRead;
                const auto source = ReadTextFile(path);
                compatible = !source.empty() && IosQuickResume::revision(source) == pendingQuickResume->at("level_revision");
            } catch (...) {}
            if (!compatible) {
                quickResume.clear(); pendingQuickResume.reset();
            } else activeSaveSlotIndex = pendingQuickResume->at("slot").get<int>();
        }
        const bool restoringQuickResume = pendingQuickResume.has_value();
        nlohmann::json quickSnapshot = restoringQuickResume ? pendingQuickResume->at("snapshot") : nlohmann::json();
        pendingQuickResume.reset();
        if (assetLoadCanceled) break;
        if (!gameplayAssetsLoaded) startAssetPreparation(gameplayAssetLoader, gameplayRequests());
        recoverAudioIfNeeded(false);
        progression = LoadGameProgression(activeSaveSlotIndex);
        std::string selectedLevelPath;
        std::string customLevelName;
        frontendSelectedLevelPath.clear();
        frontendSelectedLevelName.clear();
        refreshDebuggerDebugOverride();
        FrontendAction action = FrontendAction::StartGame;
        if (restoringQuickResume) {
            frontendSelectedLevelPath = quickSnapshot.at("level_path").get<std::string>();
            frontendSelectedLevelName = quickSnapshot.value("custom_level_name", std::string());
        } else action = runFrontendMenu(frontendCtx);
        saveClientSettings();
        if (!running || action == FrontendAction::Quit) break;

        selectedLevelPath = frontendSelectedLevelPath;
        customLevelName = frontendSelectedLevelName;
        if (selectedLevelPath.empty()) selectedLevelPath = "assets/levels/level_001.txt";
        if (PLATFORMER_IOS) audio.setLoading(true);
        if (PLATFORMER_IOS || slimLoading) DrawSilentLoadingScreen(ren, loadingLabel, slimLoading);
        if (!loadGameplayAssets()) {
            if (!assetLoadCanceled) reportStartupError("Asset Loading Error", "Could not prepare gameplay assets.", win);
            break;
        }
        applyAudioVolumes();
        bool loadSavedGame = restoringQuickResume;
        nlohmann::json savedGameRoot = std::move(quickSnapshot);
        if (Edition::lite && (selectedLevelPath == kStartHardmodeToken ||
            selectedLevelPath == kContinueHardmodeToken || HardmodePracticeLevel(selectedLevelPath) > 0 ||
            HardmodeLevelFromPath(selectedLevelPath) > 0)) continue;
        const int practiceLevel = restoringQuickResume && savedGameRoot.value("hardmode_practice", false) ?
            HardmodeLevelFromPath(savedGameRoot.value("level_path", std::string())) : HardmodePracticeLevel(selectedLevelPath);
        const bool hardmodePractice = practiceLevel > 0;
        if (hardmodePractice) selectedLevelPath = HardmodeLevelPath(practiceLevel);
        const bool continueHardmode = selectedLevelPath == kContinueHardmodeToken;
        if (selectedLevelPath == kStartHardmodeToken) selectedLevelPath = HardmodeLevelPath(1);
        if (selectedLevelPath == kSavedGameSelectionToken || continueHardmode) {
            loadSavedGame = true;
            savedGameRoot = LoadGameSnapshot(activeSaveSlotIndex, continueHardmode);
            if (savedGameRoot.contains("resume_world") && savedGameRoot.value("resume_world", 0) > 0) {
                const int level = savedGameRoot.value("resume_level", 1) - 1;
                savedGameRoot["level_path"] = levelManager.levelPathForSavedArea(
                    savedGameRoot.value("resume_world", 1), level / 4 + 1, LoadGameButtonStates(activeSaveSlotIndex));
            }
            if (!savedGameRoot.is_object() || !savedGameRoot.contains("level_path")) {
                SDL_Log("SAVE: no playable snapshot in slot %d", activeSaveSlotIndex + 1);
                continue;
            }
        }
        if (loadSavedGame && !savedGameRoot.is_object()) continue;
        const std::string entryPath = loadSavedGame ? savedGameRoot.value("level_path", std::string()) : selectedLevelPath;
        if (Edition::lite && !IsCampaignLevelPath(entryPath)) continue;
        const bool hardmodeRun = !hardmodePractice && HardmodeLevelFromPath(entryPath) > 0;
        if (continueHardmode && !hardmodeRun) continue;
        if (hardmodeRun && loadSavedGame && savedGameRoot.value("hardmode_failed", false)) {
            loadSavedGame = false;
            selectedLevelPath = HardmodeResumePath(entryPath, true);
        }
        bool allowNextLevelProgression = hardmodeRun || IsCampaignLevelPath(entryPath);
        const bool livesSystemEnabled = allowNextLevelProgression && !hardmodeRun;
        if ((hardmodeRun || hardmodePractice) && !loadSavedGame) levelManager.clearButtonAreasForDebug();
        audio.haltMusic();
        if (!loadSavedGame) {
            levelManager.setLevelPath(selectedLevelPath);
            syncWorldBackground();
        }

        TileMap map;
        std::vector<ObjectInstance> objects;
        std::vector<int> objectIds;
        GameplayObjectIndex objectIndex;
        std::vector<int> removedObjects;
        std::vector<SDL_FRect> blockObstacles, platformSolids, splashPlatforms;
        std::vector<SDL_FPoint> platformDeltas;
        std::vector<bool> platformCarried;
        std::vector<CameraExclusion::Rect> cameraExclusions;
        std::vector<SDL_FPoint> bossCameraCenters;
        CameraExclusion::Controller exclusionCamera;
        std::vector<ShellChraker::State> shellChrakerStates;
        std::vector<MovingPlatform::State> movingPlatformStates;
        CyclingBlock::State cyclingBlocks;
        struct SpikeImpact {
            float x = 0, y = 0;
            float remaining = 0, duration = 0.28f;
            bool fatal = false;
        } spikeImpact;
        LevelMeta meta;
        std::vector<bool> parameterContacts;
        Player player;
        CharacterCreator::PartPhysics characterParts;
        CharacterCreator::HairMouseInteraction hairMouse;
        bool wrapTriggerXActive = false;
        bool wrapTriggerYActive = false;
        auto resetLevelWrapTriggerState = [&]() {
            wrapTriggerXActive = meta.wrapX && !LevelHasWrapTrigger(objectIds, 62);
            wrapTriggerYActive = meta.wrapY && !LevelHasWrapTrigger(objectIds, 63);
        };
        int livesCount = 5;
        int scoreCount = 0;
        ScoreSystem::CompletionTally completionTally;
        bool levelCompleteActive = false;
        bool levelCompleteCounting = false;
        std::string levelCompleteNextPath;
        int levelCompleteAudioChannel = -1;
        int levelCompleteAreaId = 0;
        int levelCompleteSnapshotSeconds = 0;
        float levelCompleteUiLerp = 0.0f;
        struct WaterParticle {
            float x = 0.0f;
            float y = 0.0f;
            float vx = 0.0f;
            float vy = 0.0f;
            float life = 0.0f;
            float maxLife = 1.0f;
            float size = 2.0f;
            bool splash = false;
        };
        std::vector<WaterParticle> waterParticles;
        using BumperImpact = Bumper::Impact;
        struct BumperSpark {
            float x, y, vx, vy, life, maxLife;
        };
        constexpr float bumperImpactDuration = Bumper::kImpactDuration;
        std::unordered_map<int, BumperImpact> bumperImpacts;
        std::vector<BumperSpark> bumperSparks;
        auto triggerBumperImpact = [&](int index, float x, float y, float direction) {
            if (!bumperImpacts[index].trigger()) return;
            constexpr size_t maxSparks = 192;
            constexpr int burstSize = 16;
            if (bumperSparks.size() + burstSize > maxSparks) {
                bumperSparks.erase(bumperSparks.begin(),
                    bumperSparks.begin() + (bumperSparks.size() + burstSize - maxSparks));
            }
            for (int i = 0; i < burstSize; ++i) {
                const float angle = (float)i * 6.2831853f / burstSize;
                const float speed = 65.0f + (i % 4) * 24.0f;
                const float life = 0.24f + (i % 5) * 0.045f;
                bumperSparks.push_back({x + std::cos(angle) * 11.0f,
                    y + direction * 12.0f + std::sin(angle) * 4.0f,
                    std::cos(angle) * speed,
                    std::sin(angle) * speed * 0.55f + direction * 95.0f, life, life});
            }
            audio.playBumperSfx();
        };
        WaterVisuals::InteractionState playerWaterState;
        std::vector<WaterVisuals::InteractionState> objectWaterStates;
        auto parseObjectId = [&](const std::string& idText) -> int {
            int value = -1;
            const char* begin = idText.c_str();
            const char* end = begin + idText.size();
            auto [ptr, ec] = std::from_chars(begin, end, value);
            if (ec != std::errc() || ptr != end) return -1;
            return value;
        };
        auto refreshObjectIdCache = [&]() {
            movingPlatformStates.resize(objects.size());
            shellChrakerStates.assign(objects.size(), ShellChraker::State{});
            objectWaterStates.assign(objects.size(), WaterVisuals::InteractionState{});
            objectIds.clear();
            cameraExclusions.clear();
            bossCameraCenters.clear();
            objectIds.reserve(objects.size());
            for (const auto& obj : objects) {
                const int id = parseObjectId(obj.id);
                objectIds.push_back(id);
                if (id == ObjectIds::BossCameraOverride) bossCameraCenters.push_back({obj.x, obj.y});
                if (id == ObjectIds::CameraExclusion || id == ObjectIds::DiagonalCameraExclusion)
                    cameraExclusions.push_back({obj.x - map.tileSize * 0.5f, obj.y - map.tileSize * 0.5f,
                        static_cast<float>(map.tileSize), static_cast<float>(map.tileSize),
                        id == ObjectIds::DiagonalCameraExclusion ? std::clamp(obj.parameterValue.value_or(0), 0, 3) + 1 : 0});
            }
            objectIndex.rebuild(objects, objectIds);
        };
        using EndSignPhase = SignpostRendering::Phase;
        struct EndSignRuntimeState {
            bool present = false;
            bool triggered = false;
            int objectIndex = -1;
            float objectX = 0.0f;
            float objectY = 0.0f;
            EndSignPhase phase = EndSignPhase::Idle;
            float frameTimer = 0.0f;
            int signFrame = 9;
            int signLoopCount = 0;
            int playerFrame = 1;
            int playerLoopCount = 0;
            SignpostRendering::VisualFrame previousVisualFrame;
            bool lockPlayerRight = false;
        };
        EndSignRuntimeState endSignState;
        std::vector<ObjectInstance> endSignTemplates;
        struct BossRuntimeState {
            bool active = false;
            int world = 0;
            int sourceWorld = 0;
            float activationCooldown = 0.0f;
            int health = 0;
            int maxHealth = 0;
            float x = 0.0f;
            float y = 0.0f;
            float vx = 0.0f;
            float vy = 0.0f;
            float hurtFlash = 0.0f;
            int phase = 0; // world3: replay/fight stages; main final boss: 0 pending entry, 1 flying
            std::vector<SDL_FPoint> replayPath;
            size_t replayIndex = 0;
            float replayFrameAcc = 0.0f;
            float rainbowTimer = 0.0f; // world4: teleport/invuln flash window
            float secretShotTimer = 0.0f; // level59: fireball cadence
            float secretTouchDamageCooldown = 0.0f; // level59: boss damage debounce on touch
            float bossPlayerContactCooldown = 0.0f; // debounce for player-contact boss damage (stomp/bounce)
        };
        struct SecretFireball {
            float x = 0.0f;
            float y = 0.0f;
            float vx = 0.0f;
            float vy = 0.0f;
            float timer = 0.0f;
            int phase = 0; // 0 = launch up, 1 = scatter + fall
        };
        struct SecretExplosion {
            float x = 0.0f;
            float y = 0.0f;
            float radius = 36.0f;
            float life = 0.24f;
            bool hitPlayer = false;
            bool hitBoss = false;
        };
        BossRuntimeState bossState;
        std::vector<SecretFireball> secretFireballs;
        std::vector<SecretExplosion> secretExplosions;
        auto bossRectHitsSolid = [&](float cx, float cy, float w, float h) -> bool {
            return RectHitsBossSolid(map, cx - w * 0.5f, cy - h * 0.5f, (int)std::lround(w), (int)std::lround(h));
        };
        auto ejectBossFromSolid = [&](float& bx, float& by, float bossW, float bossH) -> bool {
            if (!bossRectHitsSolid(bx, by, bossW, bossH)) return true;

            const float step = std::max(4.0f, (float)map.tileSize * 0.5f);
            const int maxRings = 16;
            const float ringOffsets[8][2] = {
                { 1.0f,  0.0f},
                {-1.0f,  0.0f},
                { 0.0f,  1.0f},
                { 0.0f, -1.0f},
                { 1.0f,  1.0f},
                {-1.0f,  1.0f},
                { 1.0f, -1.0f},
                {-1.0f, -1.0f},
            };
            for (int ring = 1; ring <= maxRings; ++ring) {
                const float dist = step * (float)ring;
                for (const auto& o : ringOffsets) {
                    float tx = bx + o[0] * dist;
                    float ty = by + o[1] * dist;
                    if (!bossRectHitsSolid(tx, ty, bossW, bossH)) {
                        bx = tx;
                        by = ty;
                        return true;
                    }
                }
            }

            return false;
        };
        auto loadedLevelId = [&]() -> int {
            return meta.levelId > 0 ? meta.levelId : parseLevelIdFromLevelPath(levelManager.levelPath());
        };
        auto levelWrapXEnabled = [&]() -> bool {
            return wrapTriggerXActive;
        };
        auto levelWrapYEnabled = [&]() -> bool {
            return wrapTriggerYActive;
        };
        auto activeThemeWorldId = [&]() -> int {
            return currentLevelThemeOverride > 0 ? currentLevelThemeOverride : levelManager.worldId();
        };
        auto resetBossStateForLoadedLevel = [&]() {
            bossState = BossRuntimeState{};
            secretFireballs.clear();
            secretExplosions.clear();
            const int world = levelManager.worldId();
            const int bossProfileWorld = (world == 2 || world == 6) ? 1 : std::max(1, world);
            const int levelId = loadedLevelId();
            bossState.active = false;
            bossState.world = bossProfileWorld;
            bossState.sourceWorld = std::max(1, world);
            bossState.activationCooldown = 3.0f;
            bossState.maxHealth = 4;
            bossState.health = 4;

            auto loadBossReplayPathPositions = [&](const std::string& replayFile) -> std::vector<SDL_FPoint> {
                std::vector<SDL_FPoint> out;
                std::vector<std::string> candidates;
                candidates.push_back((replayDirPath / replayFile).string());
                candidates.push_back((replayDirPath / std::filesystem::path(replayFile).filename()).string());
                candidates.push_back(replayFile);
                for (const auto& p : candidates) {
                    const std::string text = ReadTextFile(p);
                    if (text.empty()) continue;
                    std::istringstream in(text);
                    std::string line;
                    while (std::getline(in, line)) {
                        if (line.empty()) continue;
                        nlohmann::json j;
                        try { j = nlohmann::json::parse(line); } catch (...) { continue; }
                        if (!j.is_object()) continue;
                        if (j.value("type", std::string()) != "frame") continue;
                        if (!j.contains("player") || !j["player"].is_object()) continue;
                        const auto& pstate = j["player"];
                        SDL_FPoint pt{};
                        pt.x = pstate.value("x", 0.0f) + pstate.value("w", 32) * 0.5f;
                        pt.y = pstate.value("y", 0.0f) + pstate.value("h", 32) * 0.5f;
                        out.push_back(pt);
                    }
                    if (!out.empty()) {
                        SDL_Log("boss.w3: loaded replay positions=%d from %s", (int)out.size(), p.c_str());
                        break;
                    }
                }
                if (out.empty()) {
                    SDL_Log("boss.w3: replay load failed for %s", replayFile.c_str());
                }
                return out;
            };

            const float mapW = (float)(map.w * map.tileSize);
            const float mapH = (float)(map.h * map.tileSize);
            if (levelId == 59) {
                bossState.active = true;
                bossState.activationCooldown = 0.0f;
                bossState.maxHealth = 32;
                bossState.health = 32;
                bossState.x = mapW * 0.5f;
                bossState.y = mapH * 0.5f;
                bossState.vx = 0.0f;
                bossState.vy = 0.0f;
                bossState.secretShotTimer = 0.60f;
                audio.loadLevelMusic("assets/Audio/Music/Boss.mp3");
            }
            if (bossProfileWorld == 1) {
                bossState.x = std::clamp(mapW * 0.72f, 96.0f, std::max(96.0f, mapW - 96.0f));
                bossState.y = std::clamp(mapH * 0.38f, 96.0f, std::max(96.0f, mapH - 96.0f));
                bossState.vx = 280.0f;
                bossState.vy = 220.0f;
            } else if (bossProfileWorld == 2) {
                bossState.x = std::clamp(mapW * 0.60f, 96.0f, std::max(96.0f, mapW - 96.0f));
                bossState.y = std::clamp(mapH * 0.42f, 96.0f, std::max(96.0f, mapH - 96.0f));
                bossState.vx = -260.0f;
                bossState.vy = 240.0f;
            } else if (bossState.sourceWorld == 4) {
                bossState.x = 1315.0f + kGameplayViewW * 0.5f;
                bossState.y = 202.0f + kGameplayViewH * 0.5f;
                bossState.vx = -250.0f;
                bossState.vy = 240.0f;
            } else if (bossProfileWorld == 5) {
                const float bossCamCenterX = 5728.0f + kGameplayViewW * 0.5f;
                const float bossCamCenterY = 2832.0f + kGameplayViewH * 0.5f;
                bossState.x = bossCamCenterX + kGameplayViewW * 0.25f;
                bossState.y = bossCamCenterY;
                bossState.vx = -250.0f;
                bossState.vy = 220.0f;
            } else {
                const float phase = (float)(bossProfileWorld % 6) / 6.0f;
                bossState.x = std::clamp(mapW * (0.32f + phase * 0.36f), 96.0f, std::max(96.0f, mapW - 96.0f));
                bossState.y = std::clamp(mapH * (0.30f + (1.0f - phase) * 0.28f), 96.0f, std::max(96.0f, mapH - 96.0f));
                bossState.vx = ((bossProfileWorld % 2) == 0) ? -250.0f : 250.0f;
                bossState.vy = 220.0f + (float)((bossProfileWorld % 3) * 20);
            }
            if (BossFightRules::mainFinalBoss(bossState.sourceWorld, levelId == 59)) {
                // Pick the first random X only when the actual boss camera is available.
                bossState.phase = 0;
                bossState.vx = 0.0f;
                bossState.vy = -BossFightRules::finalSpeed;
            }
            if (levelId == 59) {
                bossState.x = mapW * 0.5f;
                bossState.y = mapH * 0.5f;
                bossState.vx = 0.0f;
                bossState.vy = 0.0f;
            }
            if (bossState.sourceWorld == 3) {
                bossState.maxHealth = 8;
                bossState.health = 8;
                bossState.phase = 0;
                bossState.replayPath = loadBossReplayPathPositions("assets/boss3.replay");
                bossState.replayIndex = 0;
                bossState.replayFrameAcc = 0.0f;
                if (!bossState.replayPath.empty()) {
                    bossState.x = bossState.replayPath[0].x;
                    bossState.y = bossState.replayPath[0].y;
                }
                bossState.vx = 280.0f;
                bossState.vy = 220.0f;
                bossState.active = false;
            }
            if (bossState.sourceWorld == 4) {
                bossState.rainbowTimer = 0.0f;
            }
            if (BossFightRules::harmlessContact(bossState.sourceWorld, levelId == 59)) {
                bossState.maxHealth = bossState.health = BossFightRules::world5Health;
            }
            if (!BossFightRules::mainFinalBoss(bossState.sourceWorld, levelId == 59)) {
                const float spawnBossSize = bossState.sourceWorld == 7 ? 56.0f : 28.0f;
                (void)ejectBossFromSolid(bossState.x, bossState.y, spawnBossSize, spawnBossSize);
            }
        };
        struct DemoRuntimeState {
            bool enabled = false;
            float dir = 1.0f;
            float jumpCooldown = 0.0f;
            float jumpHoldTimer = 0.0f;
            float stuckTime = 0.0f;
            float lastX = 0.0f;
            float repathTimer = 0.0f;
            size_t waypointIndex = 0;
            std::vector<SDL_Point> pathTiles;
            bool startTileSet = false;
            SDL_Point startTile{0, 0};
        };
        DemoRuntimeState demoState;
        float levelReloadTitleTimer = 0.0f;
        float levelTimerSeconds = 0.0f;
        float playerInvincibleTimer = 0.0f;
        constexpr float kPlayerInvincibleDuration = 5.00f;
        constexpr float kPlayerSpawnInvincibleDuration = 1.25f;
        float levelLoadDeathGraceTimer = 0.0f;
        constexpr float kLevelLoadDeathGraceDuration = 1.0f;
        constexpr int kPlayerSpawnLockFrames = 6;
        int playerSpawnLockFrames = 0;
        float playerSpawnLockX = 0.0f;
        float playerSpawnLockY = 0.0f;
        float cameraSmoothingSuppressTimer = 0.0f;
        float cameraLookAheadX = 0.0f; // current look-ahead offset in world pixels (X)
        bool cameraDisabledBySignpost = false;
        bool cameraDisabledBySignpostLocked = false;
        float cameraDisabledBySignpostX = 0.0f;
        float cameraDisabledBySignpostY = 0.0f;
        bool bossEndCameraFreezeEligible = false;
        BackgroundCamera backgroundCamera;
        DebugFreeCamera debugFreeCamera;
        float previousCameraX = 0.0f;
        float previousCameraY = 0.0f;
        bool levelCompleteCameraLocked = false;
        float levelCompleteCameraX = 0.0f;
        float levelCompleteCameraY = 0.0f;
        bool endSignCameraLocked = false;
        float endSignCameraX = 0.0f;
        float minCamXOverride = -1.0f;
        bool checkpointActive = false;
        std::string checkpointLevelPath;
        int checkpointTileX = -1;
        int checkpointTileY = -1;
        auto clearCheckpoint = [&]() {
            checkpointActive = false;
            checkpointLevelPath.clear();
            checkpointTileX = -1;
            checkpointTileY = -1;
        };
        auto normalizeLevelPath = [](std::string path) {
            std::replace(path.begin(), path.end(), '\\', '/');
            std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) {
                return (char)std::tolower(c);
            });
            return path;
        };
        auto normalizeCheckpointTiles = [&](TileMap& levelMap) {
            for (int i = 0; i < (int)levelMap.tileIds.size(); ++i) {
                if ((int)levelMap.tileIds[i] == 50) {
                    levelManager.setTileAt(levelMap, i, 49);
                }
            }
        };
        enum FastTravelDir {
            FT_UP = 0,
            FT_DOWN = 1,
            FT_LEFT = 2,
            FT_RIGHT = 3,
            FT_EXIT = 4
        };
        int fastTravelActiveDir = -1;
        bool fastTravelOverlapWasActive = false;
        float fastTravelBlendVx = 0.0f;
        float fastTravelBlendVy = 0.0f;
        auto logFastTravelFlags = [&](const char* reason) {
            SDL_Log("fastTravel (%s): activeDir=%d", reason, fastTravelActiveDir);
        };
        auto fastTravelDirForObjectId = [&](int objId) -> int {
            if (objId == 57) return FT_UP;
            if (objId == 58) return FT_DOWN;
            if (objId == 59) return FT_LEFT;
            if (objId == 60) return FT_RIGHT;
            if (objId == 61) return FT_EXIT;
            return -1;
        };
        auto setFastTravelActiveDir = [&](int dir, const char* reason) {
            if (dir == fastTravelActiveDir) return;
            fastTravelActiveDir = dir;
            if (dir >= 0) player.slideTime = 0.0f;
            if (!(reason && std::strcmp(reason, "noop") == 0)) {
                logFastTravelFlags(reason);
            }
        };
        float timeTravelTriggerCooldown = 0.0f;
        int currentLevelId = loadedLevelId();
        enum PlayerAnim {
            ANIM_IDLE,
            ANIM_WALK,
            ANIM_JUMP,
            ANIM_FALL,
            ANIM_SLIDE,
            ANIM_SKID,
            ANIM_HURT,
            ANIM_DEATH
        };
        auto updatePlayerAnimState = [&](float moveInput, bool /*downHeld*/, float stepDt) {
            int newAnim = ANIM_IDLE;
            const float vxAbs = std::abs(player.vx);
            if (player.freeMove) {
                newAnim = ANIM_IDLE;
            } else if (player.slideTime > 0.0f) {
                newAnim = ANIM_SLIDE;
            } else if (!player.onGround) {
                newAnim = (player.vy < 0.0f) ? ANIM_JUMP : ANIM_FALL;
            } else if (vxAbs > 8.0f) {
                const bool opposing = (player.vx > 20.0f && moveInput < -0.1f) || (player.vx < -20.0f && moveInput > 0.1f);
                newAnim = opposing ? ANIM_SKID : ANIM_WALK;
            }
            if ((player.onGround || player.freeMove) && player.slideTime <= 0.0f) {
                if (moveInput < -0.1f) player.facing = -1;
                if (moveInput > 0.1f) player.facing = 1;
            }
            if (newAnim != player.anim) {
                player.anim = newAnim;
                player.animTime = 0.0f;
            } else {
                const float animStepDt = std::clamp(stepDt, 0.0f, 0.05f);
                player.animTime += animStepDt;
            }
        };

        auto refreshEndSignState = [&]() {
            endSignState = EndSignRuntimeState{};
            float nearestAheadDist = 1e30f;
            int fallbackSignIndex = -1;
            for (int i : objectIndex.signs) {
                if (fallbackSignIndex < 0) fallbackSignIndex = i;
                const float dx = objects[i].x - player.x;
                if (dx >= 0.0f && dx < nearestAheadDist) {
                    nearestAheadDist = dx;
                    endSignState.objectIndex = i;
                }
            }
            if (endSignState.objectIndex < 0) endSignState.objectIndex = fallbackSignIndex;
            if (endSignState.objectIndex >= 0 && endSignState.objectIndex < (int)objects.size()) {
                endSignState.present = true;
                endSignState.objectX = objects[endSignState.objectIndex].x;
                endSignState.objectY = objects[endSignState.objectIndex].y;
            }
        };

        auto refreshLevelTitle = [&]() {
            std::string path = levelManager.levelPath();
            std::replace(path.begin(), path.end(), '\\', '/');
            const bool campaign = path.rfind("assets/levels/", 0) == 0 || path.find("/assets/levels/") != std::string::npos;
            if (hardmodeRun || hardmodePractice) {
                currentFancyLevelName = std::string(hardmodePractice ? "PRACTICE " : "HARDMODE ") + std::to_string(HardmodeLevelFromPath(path));
            } else if (campaign) {
                currentFancyLevelName = buildFancyLevelName();
            } else {
                if (customLevelName.empty()) {
                    std::filesystem::path namePath(path.substr(0, path.find_first_of("?#")));
                    customLevelName = namePath.filename() == "data.json"
                        ? namePath.parent_path().filename().string() : namePath.stem().string();
                    std::replace(customLevelName.begin(), customLevelName.end(), '_', ' ');
                }
                currentFancyLevelName = customLevelName.empty() ? "CUSTOM LEVEL" : customLevelName;
            }
            currentAreaIdText = buildAreaIdText();
        };
        bool levelRunning=true, returnToSelect=false, levelLoadFailed=false;
        auto failLevelLoad = [&](LevelLoadError error) -> bool {
            levelLoadFailed=true; levelRunning=false; returnToSelect=true;
            audio.haltMusic();
            audio.setLoading(false);
            if (PLATFORMER_IOS) quickResume.clear();
            AudioSystem::pumpEventSfx();
            const char* title=error==LevelLoadError::MemoryError?"Level memory error":"Level loading error";
            const char* message=levelLoadErrorMessage(error);
            SDL_LogError(SDL_LOG_CATEGORY_ERROR,"%s: %s",title,message);
            if(!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,title,message,win)) {
                // A native dialog is not available on every compositor/mobile backend.
                try {
                    DrawSilentLoadingScreen(ren,message,true);
                    const auto until=SDL_GetTicks()+2500;
                    while(running && SDL_GetTicks()<until) {
                        SDL_Event event;
                        while(IosAppSleep::pollEvent(&event)) {
                            if(event.type==SDL_EVENT_QUIT) running=false;
                            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_FINGER_DOWN ||
                               event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                                return false;
                        }
                        SDL_Delay(16);
                    }
                } catch (...) { /* Preserve the return-to-menu path under memory pressure. */ }
            }
            return false;
        };
        auto reloadLevel = [&](bool showIntroCard = true, bool preserveButtons = false) -> bool {
            if(levelLoadFailed)return false;
            try {
            if (!levelManager.reloadLevel(map, objects, meta, player, preserveButtons))
                return failLevelLoad(lastLevelLoadError());
            exclusionCamera.reset();
            debugFreeCamera = {};
            hairMouse.release(characterParts);
            characterParts = CharacterCreator::PartPhysics{};
            spikeImpact.remaining = 0;
            movingPlatformStates.clear();
            cyclingBlocks = {};
            waterEffects.reset();
            waterParticles.clear();
            bumperImpacts.clear();
            bumperSparks.clear();
            playerWaterState = {};
            if(!generatedTerrain.ready() && !generatedTerrain.regenerate(ren,levelManager.levelPath()))
                SDL_Log("Generated terrain unavailable; using packed terrain atlas");
            ++modLevelGeneration;
            parameterContacts.clear();
            if (hardmodeRun) {
                const int reached = HardmodeLevelFromPath(levelManager.levelPath());
                if (reached > progression.hardmodeFurthestLevel) {
                    progression.reachHardmodeLevel(reached);
                    SaveGameProgression(progression, activeSaveSlotIndex);
                }
            }
            refreshObjectIdCache();
            resetLevelWrapTriggerState();
            currentLevelThemeOverride = meta.themeOverride;
            syncWorldBackground();
            levelTimerSeconds = 0.0f;
            levelCompleteActive = false;
            levelCompleteCounting = false;
            levelCompleteNextPath.clear();
            levelCompleteAudioChannel = -1;
            levelCompleteAreaId = 0;
            completionTally = {};
            levelCompleteSnapshotSeconds = 0;
            levelCompleteUiLerp = 0.0f;
            levelCompleteCameraLocked = false;
            levelCompleteCameraX = 0.0f;
            levelCompleteCameraY = 0.0f;
            cameraDisabledBySignpost = false;
            cameraDisabledBySignpostLocked = false;
            cameraDisabledBySignpostX = 0.0f;
            cameraDisabledBySignpostY = 0.0f;
            bossEndCameraFreezeEligible = false;
            backgroundCamera.reset();
            previousCameraX = 0.0f;
            previousCameraY = 0.0f;
            endSignCameraLocked = false;
            endSignCameraX = 0.0f;
            minCamXOverride = -1.0f;
            endSignState = EndSignRuntimeState{};
            endSignTemplates.clear();
            for (const auto& obj : objects) {
                if (obj.id == "67") endSignTemplates.push_back(obj);
            }
            refreshEndSignState();
            resetBossStateForLoadedLevel();
            demoState.jumpCooldown = 0.0f;
            demoState.jumpHoldTimer = 0.0f;
            demoState.stuckTime = 0.0f;
            demoState.lastX = player.x;
            demoState.repathTimer = 0.0f;
            demoState.waypointIndex = 0;
            demoState.pathTiles.clear();
            demoState.startTileSet = false;
            demoState.startTile = SDL_Point{0, 0};
            cameraSmoothingSuppressTimer = 0.20f;
            cameraLookAheadX = 0.0f;
            setFastTravelActiveDir(-1, "reload");
            fastTravelOverlapWasActive = false;
            fastTravelBlendVx = 0.0f;
            fastTravelBlendVy = 0.0f;
            timeTravelTriggerCooldown = 0.35f;

            audio.loadLevelMusic(levelManager.musicPath());
            refreshLevelTitle();
            levelReloadTitleTimer = 2.0f;
            currentLevelId = loadedLevelId();
            const std::string activeLevelPath = levelManager.levelPath();
            const std::string normalizedActiveLevelPath = normalizeLevelPath(activeLevelPath);
            // Reloads keep the current checkpoint; changing levels discards it.
            normalizeCheckpointTiles(map);
            if (checkpointLevelPath != normalizedActiveLevelPath) clearCheckpoint();
            if (checkpointActive && checkpointLevelPath == normalizedActiveLevelPath) {
                if (checkpointTileX >= 0 && checkpointTileX < map.w &&
                    checkpointTileY >= 0 && checkpointTileY < map.h) {
                    const int cpIdx = checkpointTileY * map.w + checkpointTileX;
                    levelManager.setTileAt(map, cpIdx, 50);
                    player.x = (float)(checkpointTileX * map.tileSize);
                    player.y = (float)(checkpointTileY * map.tileSize - player.h);
                } else {
                    clearCheckpoint();
                }
            }
            playerInvincibleTimer = std::max(playerInvincibleTimer, kPlayerSpawnInvincibleDuration);
            levelLoadDeathGraceTimer = kLevelLoadDeathGraceDuration;
            playerSpawnLockX = player.x;
            playerSpawnLockY = player.y;
            playerSpawnLockFrames = kPlayerSpawnLockFrames;
            if (showIntroCard) playSceneIntroCard();
            return true;
            } catch (const LevelLoadSafety::MemoryError&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
              catch (const std::bad_alloc&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
              catch (const std::length_error&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
              catch (const std::out_of_range&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
              catch (...) { reportLevelLoadFailure(LevelLoadError::InternalError); }
            return failLevelLoad(lastLevelLoadError());
        };
        auto startLevelCompleteSequence = [&]() {
            if (levelCompleteActive) return;
            if (PLATFORMER_IOS) quickResume.clear();
            player.slideTime = 0.0f;
            levelCompleteActive = true;
            if (progression.recordCompletion(levelManager.levelPath(), levelManager.worldId(),
                levelManager.levelPartId(), levelManager.timeId(), hardmodePractice)) SaveGameProgression(progression, activeSaveSlotIndex);
            if (!hardmodePractice) {
                bool changed = achievements.unlock("complete_level");
                if (IsCampaignLevelPath(levelManager.levelPath()) && levelManager.worldId() == 7 &&
                    levelManager.levelPartId() == 1 && (levelManager.timeId() == 3 || levelManager.timeId() == 4)) {
                    changed |= achievements.unlock("ending");
                    if (levelManager.timeId() == 4) changed |= achievements.unlock("good_ending");
                }
                if (hardmodeRun && HardmodeLevelFromPath(levelManager.levelPath()) == kHardmodeLevelCount)
                    changed |= achievements.unlock("beat_hardmode");
                if (changed) saveClientSettings();
            }
            if (hardmodeRun && HardmodeLevelFromPath(levelManager.levelPath()) == kHardmodeLevelCount) {
                ClearHardmodeSnapshot(activeSaveSlotIndex);
            }
            {
                std::string completedPath = levelManager.levelPath();
                std::replace(completedPath.begin(), completedPath.end(), '\\', '/');
                const bool localEditableLevel =
                    !hardmodeRun && !hardmodePractice &&
                    completedPath.find("://") == std::string::npos &&
                    completedPath.rfind("assets/levels/", 0) != 0 &&
                    completedPath.find("/assets/levels/") == std::string::npos;
                if (localEditableLevel) {
                    SetLocalLevelVerified(levelManager.levelPath(), true);
                }
            }
            levelCompleteCounting = false;
            levelCompleteNextPath = allowNextLevelProgression ? levelManager.nextLevelPath() : "";
            levelCompleteAreaId = levelManager.levelPartId();
            levelCompleteSnapshotSeconds = (int)levelTimerSeconds;
            completionTally = {};
            if (Edition::scoresEnabled) {
                completionTally.start(levelManager.coinCount(), levelTimerSeconds);
            }
            if (audio.isReady()) {
                audio.haltMusic();
                levelCompleteAudioChannel = audio.playVictorySfx();
                if (levelCompleteAudioChannel < 0) {
                    levelCompleteCounting = true;
                }
            } else {
                levelCompleteCounting = true;
            }
        };

        auto restoreSavedButtons = [&]() {
            levelManager.clearButtonAreasForDebug();
            if (hardmodeRun || hardmodePractice) return;
            const auto buttons = restoringQuickResume ? savedGameRoot.value("active_button_world_areas", std::vector<int>{}) :
                LoadGameButtonStates(activeSaveSlotIndex);
            const int currentKey = levelManager.worldId() * 10 + levelManager.levelPartId();
            bool pressed = false;
            for (const int key : buttons) {
                levelManager.setButtonAreaActiveForDebug(key / 10, key % 10, true);
                pressed = pressed || key == currentKey;
            }
            if (pressed) for (int i = 0; i < static_cast<int>(map.tileIds.size()); ++i)
                if (map.tileIds[i] == 66) levelManager.setTileAt(map, i, 67);
        };
        if (loadSavedGame) {
            if (!savedGameRoot.is_object()) {
                SDL_Log("SAVE: continue requested but snapshot was invalid");
                continue;
            }
            const std::string savedLevelPath = savedGameRoot.value("level_path", std::string());
            if (savedLevelPath.empty()) {
                SDL_Log("SAVE: continue requested but level path was missing");
                continue;
            }
            levelManager.setLevelPath(savedLevelPath);
            customLevelName = savedGameRoot.value("custom_level_name", std::string());
            syncWorldBackground();
            if(!reloadLevel(false))continue;
            allowNextLevelProgression = hardmodeRun || savedGameRoot.value("allow_next_level_progression", allowNextLevelProgression);
            if (savedGameRoot.contains("map") && savedGameRoot["map"].is_object()) {
                const auto& mj = savedGameRoot["map"];
                const int savedW = mj.value("w", map.w);
                const int savedH = mj.value("h", map.h);
                const int savedTileSize = mj.value("tile_size", map.tileSize);
                if (savedW == map.w && savedH == map.h && savedTileSize == map.tileSize &&
                    mj.contains("tile_ids") && mj["tile_ids"].is_array() &&
                    mj.contains("bg") && mj["bg"].is_array()) {
                    const auto& tileIds = mj["tile_ids"];
                    const auto& bg = mj["bg"];
                    const int count = std::min((int)tileIds.size(), (int)bg.size());
                    const int limit = std::min(count, (int)map.tileIds.size());
                    for (int i = 0; i < limit; ++i) {
                        const unsigned short tileId = (unsigned short)std::clamp(tileIds[i].get<int>(), 0, 65535);
                        levelManager.setTileAt(map, i, tileId);
                        map.bg[i] = (unsigned short)std::clamp(bg[i].get<int>(), 0, 65535);
                    }
                } else {
                    SDL_Log("SAVE: map size mismatch in %s", saveGamePathForSlot(activeSaveSlotIndex).string().c_str());
                }
            }
            if (savedGameRoot.contains("player") && savedGameRoot["player"].is_object()) {
                const auto& pj = savedGameRoot["player"];
                player.x = pj.value("x", player.x);
                player.y = pj.value("y", player.y);
                player.vx = pj.value("vx", player.vx);
                player.tilePushDirection = std::clamp(pj.value("tilePushDirection", 0), -1, 1);
                player.tile12BounceActive = pj.value("tile12BounceActive", false);
                player.hasShield = pj.value("hasShield", false);
                player.slideTime = std::clamp(pj.value("slideTime", 0.0f), 0.0f, Player::kSlideDuration);
                player.slideDirection = pj.value("slideDirection", 1) < 0 ? -1 : 1;
                player.slideWasDown = pj.value("slideWasDown", false);
                player.vy = pj.value("vy", player.vy);
                player.w = pj.value("w", player.w);
                player.h = pj.value("h", player.h);
                player.onGround = pj.value("onGround", player.onGround);
                player.jumpHeld = pj.value("jumpHeld", player.jumpHeld);
                player.jumpAscent = pj.value("jumpAscent", false) && player.vy < 0 && !player.onGround;
                player.jumpWasDown = pj.value("jumpWasDown", player.jumpWasDown);
                player.jumpHoldTime = pj.value("jumpHoldTime", player.jumpHoldTime);
                player.jumpBufferTime = pj.value("jumpBufferTime", player.jumpBufferTime);
                player.inWater = pj.value("inWater", player.inWater);
                player.drownTimer = pj.value("drownTimer", player.drownTimer);
                player.freeMove = pj.value("freeMove", player.freeMove);
                player.facing = pj.value("facing", player.facing);
                player.anim = pj.value("anim", player.anim);
                player.animTime = pj.value("animTime", player.animTime);
            }
            if (savedGameRoot.contains("meta") && savedGameRoot["meta"].is_object()) {
                const auto& mj = savedGameRoot["meta"];
                meta.name = mj.value("name", meta.name);
                meta.levelId = std::max(0, mj.value("level_id", meta.levelId));
                meta.themeOverride = std::clamp(mj.value("theme_override", meta.themeOverride), 0, 7);
                meta.wrapX = mj.value("wrap_x", meta.wrapX);
                meta.wrapY = mj.value("wrap_y", meta.wrapY);
                currentLevelThemeOverride = meta.themeOverride;
                meta.world = std::clamp(mj.value("world", meta.world), 0, 7);
                meta.area = std::clamp(mj.value("area", meta.area), 0, 3);
                meta.time = std::clamp(mj.value("time", meta.time), 0, 4);
                meta.bouncyTile12 = mj.value("bouncy_tile_12", meta.bouncyTile12);
                meta.useInDevelopmentFeatures = mj.value("use_in_development_features", meta.useInDevelopmentFeatures);
                map.bouncyTile12 = meta.bouncyTile12;
                levelManager.applyLevelConfig(meta);
                meta.entitySpawnPos = mj.value("entity_spawn_pos", meta.entitySpawnPos);
                meta.entitySpawnType = mj.value("entity_spawn_type", meta.entitySpawnType);
            }
            if (savedGameRoot.contains("objects") && savedGameRoot["objects"].is_array()) {
                objects.clear();
                movingPlatformStates.clear();
                objects.reserve(savedGameRoot["objects"].size());
                for (const auto& objj : savedGameRoot["objects"]) {
                    if (!objj.is_object()) continue;
                    ObjectInstance obj;
                    obj.id = objj.value("id", std::string());
                    obj.x = objj.value("x", 0.0f);
                    obj.y = objj.value("y", 0.0f);
                    obj.layer = std::clamp(objj.value("layer", 0), 0, EditorObjects::maxLayer);
                    if (objj.contains("parameter_value") && objj["parameter_value"].is_number_integer())
                        obj.parameterValue = objj["parameter_value"].get<int>();
                    objects.push_back(std::move(obj));
                    MovingPlatform::State platform;
                    platform.elapsed = std::clamp(objj.value("platform_elapsed", 0.0f), 0.0f, MovingPlatform::kDuration);
                    platform.started = objj.value("platform_started", false);
                    movingPlatformStates.push_back(platform);
                }
            }
            refreshObjectIdCache();
            if (restoringQuickResume) {
                if (savedGameRoot.contains("parameter_contacts") && savedGameRoot["parameter_contacts"].size() == objects.size())
                    parameterContacts = savedGameRoot["parameter_contacts"].get<std::vector<bool>>();
                if (savedGameRoot.contains("shell_states") && savedGameRoot["shell_states"].size() == shellChrakerStates.size())
                    for (size_t i = 0; i < shellChrakerStates.size(); ++i) {
                        const auto& entry = savedGameRoot["shell_states"][i];
                        shellChrakerStates[i].time = entry.value("time", 0.0f);
                        shellChrakerStates[i].facing = entry.value("facing", -1);
                        shellChrakerStates[i].cycling = entry.value("cycling", false);
                    }
            }
            resetLevelWrapTriggerState();
            if (savedGameRoot.contains("meta") && savedGameRoot["meta"].is_object()) {
                const auto& savedMeta = savedGameRoot["meta"];
                wrapTriggerXActive = savedMeta.value("wrap_x", wrapTriggerXActive);
                wrapTriggerYActive = savedMeta.value("wrap_y", wrapTriggerYActive);
            }
            syncWorldBackground();
            if (savedGameRoot.contains("checkpoint") && savedGameRoot["checkpoint"].is_object()) {
                const auto& cj = savedGameRoot["checkpoint"];
                checkpointActive = cj.value("active", false);
                checkpointLevelPath = normalizeLevelPath(cj.value("level_path", std::string()));
                checkpointTileX = cj.value("tile_x", -1);
                checkpointTileY = cj.value("tile_y", -1);
            }
            if (!checkpointActive || checkpointLevelPath != normalizeLevelPath(levelManager.levelPath()) ||
                checkpointTileX < 0 || checkpointTileX >= map.w ||
                checkpointTileY < 0 || checkpointTileY >= map.h) {
                clearCheckpoint();
            }
            normalizeCheckpointTiles(map);
            if (checkpointActive) {
                levelManager.setTileAt(map, checkpointTileY * map.w + checkpointTileX, 50);
            }
            levelTimerSeconds = savedGameRoot.value("level_timer_seconds", 0.0f);
            livesCount = savedGameRoot.value("lives_count", livesCount);
            if (Edition::scoresEnabled) scoreCount = std::max(0, savedGameRoot.value("score_count", scoreCount));
            levelManager.resetCoinCount();
            levelManager.addCoins(savedGameRoot.value("coin_count", 0));
            playerInvincibleTimer = savedGameRoot.value("player_invincible_timer", playerInvincibleTimer);
            levelLoadDeathGraceTimer = savedGameRoot.value("level_load_death_grace_timer", levelLoadDeathGraceTimer);
            const auto restoredLock = IosQuickResume::restoredSpawnLock(savedGameRoot, kPlayerSpawnLockFrames, player.x, player.y);
            playerSpawnLockFrames = restoredLock.frames;
            playerSpawnLockX = restoredLock.x;
            playerSpawnLockY = restoredLock.y;
            cameraSmoothingSuppressTimer = savedGameRoot.value("camera_smoothing_suppress_timer", cameraSmoothingSuppressTimer);
            cameraLookAheadX = savedGameRoot.value("camera_look_ahead_x", cameraLookAheadX);
            minCamXOverride = savedGameRoot.value("min_cam_x_override", minCamXOverride);
            timeTravelTriggerCooldown = savedGameRoot.value("time_travel_trigger_cooldown", timeTravelTriggerCooldown);
            fastTravelActiveDir = savedGameRoot.value("fast_travel_active_dir", fastTravelActiveDir);
            fastTravelOverlapWasActive = savedGameRoot.value("fast_travel_overlap_was_active", fastTravelOverlapWasActive);
            fastTravelBlendVx = savedGameRoot.value("fast_travel_blend_vx", fastTravelBlendVx);
            fastTravelBlendVy = savedGameRoot.value("fast_travel_blend_vy", fastTravelBlendVy);
            restoreSavedButtons();
            resetBossStateForLoadedLevel();
            if (savedGameRoot.contains("boss") && savedGameRoot["boss"].is_object()) {
                const auto& bj = savedGameRoot["boss"];
                bossState.active = bj.value("active", bossState.active);
                bossState.world = bj.value("world", bossState.world);
                bossState.sourceWorld = bj.value("source_world", bossState.sourceWorld);
                bossState.activationCooldown = bj.value("activation_cooldown", bossState.activationCooldown);
                bossState.health = bj.value("health", bossState.health);
                bossState.maxHealth = bj.value("max_health", bossState.maxHealth);
                bossState.x = bj.value("x", bossState.x);
                bossState.y = bj.value("y", bossState.y);
                bossState.vx = bj.value("vx", bossState.vx);
                bossState.vy = bj.value("vy", bossState.vy);
                bossState.hurtFlash = bj.value("hurt_flash", bossState.hurtFlash);
                bossState.phase = bj.value("phase", bossState.phase);
                if (bj.contains("replay_index") && bj["replay_index"].is_number_unsigned()) {
                    bossState.replayIndex = (size_t)bj["replay_index"].get<uint64_t>();
                }
                bossState.replayFrameAcc = bj.value("replay_frame_acc", bossState.replayFrameAcc);
                bossState.rainbowTimer = bj.value("rainbow_timer", bossState.rainbowTimer);
                bossState.secretShotTimer = bj.value("secret_shot_timer", bossState.secretShotTimer);
                bossState.secretTouchDamageCooldown = bj.value("secret_touch_damage_cooldown", bossState.secretTouchDamageCooldown);
                bossState.bossPlayerContactCooldown = bj.value("boss_player_contact_cooldown", bossState.bossPlayerContactCooldown);
            }
            secretFireballs.clear();
            if (savedGameRoot.contains("secret_fireballs") && savedGameRoot["secret_fireballs"].is_array()) {
                for (const auto& fj : savedGameRoot["secret_fireballs"]) {
                    if (!fj.is_object()) continue;
                    SecretFireball f;
                    f.x = fj.value("x", f.x);
                    f.y = fj.value("y", f.y);
                    f.vx = fj.value("vx", f.vx);
                    f.vy = fj.value("vy", f.vy);
                    f.timer = fj.value("timer", f.timer);
                    f.phase = fj.value("phase", f.phase);
                    secretFireballs.push_back(f);
                }
            }
            secretExplosions.clear();
            if (savedGameRoot.contains("secret_explosions") && savedGameRoot["secret_explosions"].is_array()) {
                for (const auto& ej : savedGameRoot["secret_explosions"]) {
                    if (!ej.is_object()) continue;
                    SecretExplosion ex;
                    ex.x = ej.value("x", ex.x);
                    ex.y = ej.value("y", ex.y);
                    ex.radius = ej.value("radius", ex.radius);
                    ex.life = ej.value("life", ex.life);
                    ex.hitPlayer = ej.value("hitPlayer", ex.hitPlayer);
                    ex.hitBoss = ej.value("hitBoss", ex.hitBoss);
                    secretExplosions.push_back(ex);
                }
            }
            if (BossFightRules::harmlessContact(bossState.sourceWorld, loadedLevelId() == 59)) {
                bossState.health = BossFightRules::restoreWorld5Health(bossState.health, bossState.maxHealth);
                bossState.maxHealth = BossFightRules::world5Health;
            }
            if (bossState.active && !BossFightRules::mainFinalBoss(bossState.sourceWorld, loadedLevelId() == 59)) {
                const float bossSize = bossState.sourceWorld == 7 ? 56.0f : 28.0f;
                (void)ejectBossFromSolid(bossState.x, bossState.y, bossSize, bossSize);
            }
            refreshEndSignState();
            currentLevelId = loadedLevelId();
            levelReloadTitleTimer = 0.0f;
            refreshLevelTitle();
            if (!restoringQuickResume) playSceneIntroCard();
            if (restoringQuickResume) {
                player.jumpHeld = player.jumpWasDown = player.slideWasDown = false;
                if (savedGameRoot.contains("cycling_blocks")) {
                    cyclingBlocks.tick = std::clamp(savedGameRoot["cycling_blocks"].value("tick", 0), 0, CyclingBlock::cycleTicks - 1);
                    cyclingBlocks.remainder = std::clamp(savedGameRoot["cycling_blocks"].value("remainder", 0.0), 0.0, 1.0);
                }
            }
        } else {
            if(!reloadLevel())continue;
            restoreSavedButtons();
        }
        if (!running) break;

        bool paused = restoringQuickResume;
        std::function<void()> saveQuickResume;
        ButtonAnimations pauseButtonAnimations;
        bool deathSequenceActive = false;
        bool deathLifeDeducted = false;
        float deathTimer = 0.0f;
        DeathAnimation::Flight deathFlight;
        float lastRenderCamX = 0, lastRenderCamY = 0;
        struct DroppedCoin {
            WaterVisuals::InteractionState waterState;
            float x = 0.0f;
            float y = 0.0f;
            float vx = 0.0f;
            float vy = 0.0f;
            float life = 12.0f;
            float noPickupTimer = 0.0f;
            int value = 1;
        };
        std::vector<DroppedCoin> droppedCoins;
        if (restoringQuickResume && savedGameRoot.contains("dropped_coins")) {
            for (const auto& entry : savedGameRoot["dropped_coins"]) {
                DroppedCoin coin;
                coin.x = entry.value("x", 0.0f); coin.y = entry.value("y", 0.0f);
                coin.vx = entry.value("vx", 0.0f); coin.vy = entry.value("vy", 0.0f);
                coin.life = entry.value("life", 12.0f); coin.noPickupTimer = entry.value("no_pickup_timer", 0.0f);
                coin.value = entry.value("value", 1); droppedCoins.push_back(coin);
            }
        }
        levelManager.coinSourceCollected = [&](const std::string& source) {
            if (hardmodeRun || hardmodePractice || !IsCampaignLevelPath(levelManager.levelPath())) return;
            const auto name = std::filesystem::path(levelManager.levelPath()).filename().string();
            if (achievements.campaignCoin(name + ":" + source, campaignCoinCatalog)) pendingAchievementSave.mark(SDL_GetTicks());
        };
        auto transitionToLevelPath = [&](const std::string& path) -> bool {
            if (path.empty()) return false;
            if (hardmodePractice && path != levelManager.levelPath()) return false;
            if (hardmodeRun && HardmodeLevelFromPath(path) == 0) return false;
            if (PLATFORMER_IOS) quickResume.clear();
            clearCheckpoint();
            flushPendingAchievements(true);
            levelManager.setLevelPath(path);
            droppedCoins.clear();
            if(!reloadLevel())return false;
            if (Edition::lite && saveGameToDisk) (void)saveGameToDisk();
            if (saveQuickResume) saveQuickResume();
            return true;
        };
        float fastTravelCooldown = 0.0f;
        bool showHitboxes = defaultShowHitboxes;
        bool showPlayerHitbox = defaultShowPlayerHitbox;
        bool showDebugView = defaultShowDebugView;
        bool showDemoPath = false;
        bool hideUnknownObjectTypes = defaultHideUnknownObjectTypes;
        bool showFpsCounter = defaultShowFpsCounter;
        auto debugToolsEnabled = [&]() -> bool {
            return effectiveDebugToolsEnabled();
        };
        if (!debugToolsEnabled()) {
            defaultShowDetailedDebugger = false;
            showDetailedDebugger = false;
            if (debugWin) {
#if !PLATFORMER_MOBILE
                SDL_DestroyRenderer(debugRen);
                SDL_DestroyWindow(debugWin);
#endif
                debugRen = nullptr;
                debugWin = nullptr;
            }
        }
        if (debugToolsEnabled() && showDetailedDebugger && !debugWin) {
#if PLATFORMER_MOBILE
            debugWin = win;
            debugRen = ren;
#else
            debugWin = SDL_CreateWindow("Detailed Debugger",
                                        560, 760,
                                        SDL_WINDOW_RESIZABLE);
            if (debugWin) {
                #if defined(_WIN32)
                debugRen = SDL_CreateRenderer(debugWin, "direct3d11");
                if (!debugRen) debugRen = SDL_CreateRenderer(debugWin, "direct3d");
                if (!debugRen) debugRen = SDL_CreateRenderer(debugWin, nullptr);
                #else
                debugRen = SDL_CreateRenderer(debugWin, nullptr);
                #endif
                if (!debugRen) {
                    SDL_DestroyWindow(debugWin);
                    debugWin = nullptr;
                    showDetailedDebugger = false;
                }
            } else {
                showDetailedDebugger = false;
            }
#endif
        } else if (debugWin) {
#if !PLATFORMER_MOBILE
            if (showDetailedDebugger) SDL_ShowWindow(debugWin);
            else SDL_HideWindow(debugWin);
#endif
        }
        bool verticalWrapActive = false;
        constexpr int kDetailedDebugTabCount = 5;
        int detailedDebugSubmenu = 0; // 0 Overview, 1 Objects, 2 Performance, 3 Player Status, 4 Texture Inspector
        int detailedDebugObjectIndex = 0;
        int detailedDebugTextureIndex = 0;
        int detailedDebugButtonWorld = std::max(1, levelManager.worldId());
        int detailedDebugButtonArea = std::max(1, levelManager.levelPartId());
        enum class DebugButtonEditField {
            None,
            World,
            Area
        };
        DebugButtonEditField debugButtonEditField = DebugButtonEditField::None;
        std::string debugButtonEditBuffer;
        auto buildDebugButtonEditorRects = [&](int anchorY,
                                               SDL_Rect& worldMinusBtn,
                                               SDL_Rect& worldPlusBtn,
                                               SDL_Rect& areaMinusBtn,
                                               SDL_Rect& areaPlusBtn,
                                               SDL_Rect& addBtn,
                                               SDL_Rect& removeBtn,
                                               SDL_Rect& clearBtn) {
            worldMinusBtn = SDL_Rect{12, anchorY, 40, 28};
            worldPlusBtn = SDL_Rect{184, anchorY, 40, 28};
            areaMinusBtn = SDL_Rect{12, anchorY + 34, 40, 28};
            areaPlusBtn = SDL_Rect{184, anchorY + 34, 40, 28};
            addBtn = SDL_Rect{12, anchorY + 68, 84, 30};
            removeBtn = SDL_Rect{102, anchorY + 68, 84, 30};
            clearBtn = SDL_Rect{192, anchorY + 68, 84, 30};
        };
        constexpr int kDebugButtonEditorAnchorY = 402;
        auto debugButtonTextInputArea = [&](const SDL_Rect& fieldRect) {
            SDL_Rect focusRect = fieldRect;
            const int focusPad = 8;
            focusRect.x -= focusPad;
            focusRect.y -= focusPad;
            focusRect.w += focusPad * 2;
            focusRect.h += focusPad * 2;

            if (showDetailedDebugger && debugWin && debugWin != win) {
                return SDL_Rect{
                    std::max(0, focusRect.x),
                    std::max(0, focusRect.y),
                    std::max(1, focusRect.w),
                    std::max(1, focusRect.h)
                };
            }

            int winW = 0;
            int winH = 0;
            getWindowSizeInPixelsCompat(win, winW, winH);
            if (winW <= 0 || winH <= 0) {
                return SDL_Rect{0, 0, 1, 1};
            }
            const SDL_Rect present = computePresentRect(winW, winH, kBaseScreenW, kBaseScreenH, 1.0f);
            if (present.w <= 0 || present.h <= 0) {
                return SDL_Rect{0, 0, std::max(1, winW), std::max(1, winH)};
            }
            const float sx = (float)present.w / (float)kBaseScreenW;
            const float sy = (float)present.h / (float)kBaseScreenH;
            int wx = present.x + (int)std::floor((float)focusRect.x * sx);
            int wy = present.y + (int)std::floor((float)focusRect.y * sy);
            int ww = std::max(1, (int)std::ceil((float)focusRect.w * sx));
            int wh = std::max(1, (int)std::ceil((float)focusRect.h * sy));
            wx = std::clamp(wx, 0, std::max(0, winW - 1));
            wy = std::clamp(wy, 0, std::max(0, winH - 1));
            ww = std::min(ww, std::max(1, winW - wx));
            wh = std::min(wh, std::max(1, winH - wy));
            return SDL_Rect{wx, wy, ww, wh};
        };
        auto stopDebugButtonEditing = [&]() {
            debugButtonEditField = DebugButtonEditField::None;
            debugButtonEditBuffer.clear();
            SDL_SetTextInputArea(win, nullptr, 0);
            SDL_StopTextInput(win);
        };
        auto beginDebugButtonEditing = [&](DebugButtonEditField field, const SDL_Rect& fieldRect) {
            debugButtonEditField = field;
            debugButtonEditBuffer = (field == DebugButtonEditField::World)
                ? std::to_string(detailedDebugButtonWorld)
                : std::to_string(detailedDebugButtonArea);
            SDL_StartTextInput(win);
            SDL_Rect textInputArea = debugButtonTextInputArea(fieldRect);
            SDL_SetTextInputArea(win, &textInputArea, 0);
        };
        auto applyDebugButtonEditBuffer = [&]() {
            if (debugButtonEditBuffer.empty()) return;
            int value = 0;
            try {
                value = std::stoi(debugButtonEditBuffer);
            } catch (...) {
                return;
            }
            if (debugButtonEditField == DebugButtonEditField::World) {
                detailedDebugButtonWorld = std::clamp(value, 1, 99);
            } else if (debugButtonEditField == DebugButtonEditField::Area) {
                detailedDebugButtonArea = std::clamp(value, 1, 9);
            }
        };
        struct DebugTextureEntry {
            const char* name = "";
            SDL_Texture* tex = nullptr;
            int frameCount = 0;
            int sampleW = 0;
            int sampleH = 0;
        };
        auto makeTextureInspectorEntries = [&]() {
            std::vector<DebugTextureEntry> out;
            out.reserve(11);
            auto addFromList = [&](const char* name, SDL_Texture* tex, const std::vector<FrameEntry>& frames) {
                DebugTextureEntry e{};
                e.name = name;
                e.tex = tex;
                e.frameCount = (int)frames.size();
                if (!frames.empty()) {
                    const Frame& f = frames[0].frame;
                    e.sampleW = std::max(0, f.rotated ? f.rect.h : f.rect.w);
                    e.sampleH = std::max(0, f.rotated ? f.rect.w : f.rect.h);
                }
                out.push_back(e);
            };
            auto addFromMap = [&](const char* name, SDL_Texture* tex, const std::unordered_map<std::string, Frame>& frames) {
                DebugTextureEntry e{};
                e.name = name;
                e.tex = tex;
                e.frameCount = (int)frames.size();
                if (!frames.empty()) {
                    const Frame& f = frames.begin()->second;
                    e.sampleW = std::max(0, f.rotated ? f.rect.h : f.rect.w);
                    e.sampleH = std::max(0, f.rotated ? f.rect.w : f.rect.h);
                }
                out.push_back(e);
            };
            addFromList("Blocks", blocksTex, blocksFrameList);
            addFromList("Player", playerTex, playerFrameList);
            addFromMap("Pause", pauseTex, pauseFrames);
            addFromList("Entities", entitiesTex, entitiesFrameList);
            addFromMap("Bosses", bossesTex, bossesFrames);
            addFromMap("End Sign", endSignTex, endSignFrames);
            addFromMap("Intro Card", introCardTex, introCardFrames);
            addFromMap("BG World 1", bgTexWorld1, bgFrameByNameWorld1);
            addFromMap("BG World 2", bgTexWorld2, bgFrameByNameWorld2);
            addFromMap("BG World 4", bgTexWorld4, bgFrameByNameWorld4);
            addFromMap("BG World 5", bgTexWorld5, bgFrameByNameWorld5);
            addFromMap("BG World 6", bgTexWorld6, bgFrameByNameWorld6);
            return out;
        };
        std::vector<SDL_FRect> solidHitboxes;
        std::vector<SDL_FRect> semiHitboxes;
        std::vector<SDL_FRect> waterHitboxes;
        std::vector<SDL_FRect> airDebugHitboxes;
        const auto pauseMenuScript = MenuScript::view(ReadTextFile("assets/menus/pause.menu"));
        int pauseSelection = 0; // Visual order: 3 = Settings, 0 = Resume, 1 = Restart, 2 = Quit
        std::unordered_map<SDL_FingerID, SDL_FPoint> activeTouches;
        bool hasTouchScreenDevice = false;
#if PLATFORMER_MOBILE
        hasTouchScreenDevice = true;
#endif
        struct ReplayInputSnapshot {
            float touchMove = 0.0f;
            bool touchDown = false;
            bool touchJump = false;
            float gamepadMove = 0.0f;
            bool gamepadDown = false;
            bool gamepadJump = false;
            bool gamepadFreeMove = false;
            float inputMove = 0.0f;
            bool inputDown = false;
            bool forceRightMovement = false;
            bool fastTravelEnabled = false;
            bool demoEnabled = false;
        };
        ReplayInputSnapshot replayInput{};
        struct ReplayRecorder {
            bool enabled = false;
            uint64_t frameIndex = 0;
            Uint64 startTicksNs = 0;
            std::string path;
            std::ofstream out;
        };
        struct ReplayFrameSample {
            float x = 0.0f;
            float y = 0.0f;
            float vx = 0.0f;
            float vy = 0.0f;
            int w = 0;
            int h = 0;
            bool onGround = false;
            bool inWater = false;
            bool hasShield = false;
            int facing = 1;
            bool freeMove = false;
            int anim = 0;
            float animTime = 0.0f;
            bool jumpHeld = false;
            bool jumpAscent = false;
            float jumpHoldTime = 0.0f;
            bool jumpWasDown = false;
            float jumpBufferTime = 0.0f;
            float slideTime = 0.0f;
            int slideDirection = 1;
            bool slideWasDown = false;
            float inputMove = 0.0f;
            bool inputDown = false;
        };
        struct ReplayPlaybackState {
            bool active = false;
            std::string sourcePath;
            std::vector<ReplayFrameSample> frames;
            size_t nextFrame = 0;
        };
        ReplayRecorder replayRecorder{};
        ReplayPlaybackState replayPlayback{};
        auto stopReplayRecording = [&](const char* reason) {
            if (!replayRecorder.enabled || !replayRecorder.out.is_open()) return;
            nlohmann::json end;
            end["type"] = "end";
            end["reason"] = reason ? reason : "stop";
            end["frames"] = replayRecorder.frameIndex;
            end["level_timer"] = levelTimerSeconds;
            replayRecorder.out << end.dump() << "\n";
            replayRecorder.out.flush();
            replayRecorder.out.close();
            replayRecorder.enabled = false;
        };
        auto startReplayRecording = [&]() {
            stopReplayRecording("restart");
            replayRecorder = ReplayRecorder{};
            try {
                std::error_code ec;
                std::filesystem::create_directories(replayDirPath, ec);
                const Uint64 stamp = SDL_GetTicksNS();
                replayRecorder.path = (replayDirPath / ("replay-" + std::to_string((unsigned long long)stamp) + ".jsonl")).string();
                replayRecorder.out.open(replayRecorder.path, std::ios::binary | std::ios::trunc);
                if (replayRecorder.out.is_open()) {
                    replayRecorder.enabled = true;
                    replayRecorder.startTicksNs = stamp;
                    nlohmann::json meta;
                    meta["type"] = "meta";
                    meta["build_uuid"] = buildUuid;
                    meta["version"] = appVersion;
                    meta["level_path"] = levelManager.levelPath();
                    meta["world"] = levelManager.worldId();
                    meta["area"] = levelManager.levelPartId();
                    meta["time_id"] = levelManager.timeId();
                    meta["tile_size"] = map.tileSize;
                    meta["map_w"] = map.w;
                    meta["map_h"] = map.h;
                    meta["start_ticks_ns"] = (uint64_t)replayRecorder.startTicksNs;
                    replayRecorder.out << meta.dump() << "\n";
                    replayRecorder.out.flush();
                    std::ofstream latest((replayDirPath / "latest_replay.txt").string(), std::ios::binary | std::ios::trunc);
                    if (latest.is_open()) latest << replayRecorder.path << "\n";
                    SDL_Log("Replay recording: %s", replayRecorder.path.c_str());
                }
            } catch (...) {
                replayRecorder.enabled = false;
            }
        };
        auto stopReplayPlayback = [&]() {
            replayPlayback.active = false;
            replayPlayback.nextFrame = 0;
            replayPlayback.frames.clear();
            replayPlayback.sourcePath.clear();
        };
        auto loadReplayForPlayback = [&](const std::string& path, std::string& outLevelPath) -> bool {
            std::ifstream in(path, std::ios::binary);
            if (!in.is_open()) return false;
            std::vector<ReplayFrameSample> loaded;
            loaded.reserve(8192);
            outLevelPath.clear();
            std::string line;
            while (std::getline(in, line)) {
                if (line.empty()) continue;
                nlohmann::json j;
                try { j = nlohmann::json::parse(line); } catch (...) { continue; }
                if (!j.is_object()) continue;
                const std::string type = j.value("type", std::string());
                if (type == "meta") {
                    if (j.contains("level_path") && j["level_path"].is_string()) {
                        outLevelPath = j["level_path"].get<std::string>();
                    }
                    continue;
                }
                if (type != "frame") continue;
                if (!j.contains("player") || !j["player"].is_object()) continue;
                const auto& p = j["player"];
                ReplayFrameSample s{};
                s.x = p.value("x", 0.0f);
                s.y = p.value("y", 0.0f);
                s.vx = p.value("vx", 0.0f);
                s.vy = p.value("vy", 0.0f);
                s.w = p.value("w", 32);
                s.h = p.value("h", 32);
                s.onGround = p.value("on_ground", false);
                s.inWater = p.value("in_water", false);
                s.hasShield = p.value("has_shield", false);
                s.facing = p.value("facing", 1);
                s.freeMove = p.value("free_move", false);
                s.anim = p.value("anim", 0);
                s.animTime = p.value("anim_time", 0.0f);
                s.jumpHeld = p.value("jump_held", false);
                s.jumpAscent = p.value("jump_ascent", false);
                s.jumpHoldTime = p.value("jump_hold_time", 0.0f);
                s.jumpWasDown = p.value("jump_was_down", false);
                s.jumpBufferTime = p.value("jump_buffer_time", 0.0f);
                s.slideTime = std::clamp(p.value("slide_time", 0.0f), 0.0f, Player::kSlideDuration);
                s.slideDirection = p.value("slide_direction", 1) < 0 ? -1 : 1;
                s.slideWasDown = p.value("slide_was_down", false);
                if (j.contains("input_map") && j["input_map"].is_object()) {
                    const auto& im = j["input_map"];
                    s.inputMove = im.value("input_move", 0.0f);
                    s.inputDown = im.value("input_down", false);
                }
                loaded.push_back(s);
            }
            if (loaded.empty()) return false;
            replayPlayback.frames = std::move(loaded);
            replayPlayback.nextFrame = 0;
            replayPlayback.sourcePath = path;
            replayPlayback.active = true;
            return true;
        };

        saveGameToDisk = [&]() -> bool {
            if(levelLoadFailed)return false;
            try {
                if (hardmodePractice) return false;
                if (levelManager.levelPath().empty()) return false;
                if (hardmodeRun && levelCompleteActive && HardmodeLevelFromPath(levelManager.levelPath()) == kHardmodeLevelCount) return true;
                const std::filesystem::path savePath = saveGamePathForSlot(activeSaveSlotIndex);
                std::error_code ec;
                std::filesystem::create_directories(savePath.parent_path(), ec);
                // Compact saves retain progression and campaign button flags only.
                nlohmann::json root;
                root["active_button_world_areas"] = levelManager.activeButtonWorldAreas();
                root["resume_world"] = hardmodeRun ? 0 : std::clamp(levelManager.worldId(), 1, 7);
                root["resume_level"] = hardmodeRun ? (deathSequenceActive ? 1 : HardmodeLevelFromPath(levelManager.levelPath())) :
                    (std::clamp(levelManager.levelPartId(), 1, 3) - 1) * 4 + std::clamp(levelManager.timeId(), 1, 4);
                if (!SaveGameSnapshot(activeSaveSlotIndex, hardmodeRun, root)) return false;
                SDL_Log("SAVE: wrote %s", savePath.string().c_str());
                return true;
            } catch (const std::exception& ex) {
                const std::filesystem::path savePath = saveGamePathForSlot(activeSaveSlotIndex);
                SDL_Log("SAVE: failed to write %s (%s)", savePath.string().c_str(), ex.what());
                return false;
            } catch (...) {
                const std::filesystem::path savePath = saveGamePathForSlot(activeSaveSlotIndex);
                SDL_Log("SAVE: failed to write %s", savePath.string().c_str());
                return false;
            }
        };
        auto beginDeathSequence = [&]() {
            if (PLATFORMER_IOS) quickResume.clear();
            if (deathSequenceActive) return;
            float screenX = player.x - lastRenderCamX;
            if (wrapTriggerXActive && map.w > 0) screenX = std::remainder(screenX - kGameplayViewW * 0.5f, (float)(map.w * map.tileSize)) + kGameplayViewW * 0.5f;
            deathFlight.start(std::clamp(screenX, 0.0f, (float)(kGameplayViewW - player.w)),
                std::clamp(player.y - lastRenderCamY, 0.0f, (float)(kGameplayViewH - player.h)));
            player.anim = ANIM_DEATH;
            player.animTime = 0;
            player.vx = 0;
            player.externalVerticalImpulse(0);
            setFastTravelActiveDir(-1, "death");
            player.hasShield = false;
            player.slideTime = 0.0f;
            deathSequenceActive = true;
            deathLifeDeducted = false;
            deathTimer = 0.0f;
            audio.haltAllChannels();
            audio.haltMusic();
            audio.playLoseSfx();
            // Persist failure immediately so reopening the run cannot resume a lost attempt.
            if (hardmodeRun) (void)saveGameToDisk();
        };
        auto absorbShieldDamage = [&]() -> bool {
            if (!Shield::absorbDamage(player)) return false;
            playerInvincibleTimer = kPlayerInvincibleDuration;
            audio.playMessageSfx();
            return true;
        };
        if (allowNextLevelProgression && !hardmodePractice) (void)saveGameToDisk();
        // Replay recording is opt-in; keep disabled until user toggles it.
        SDL_Event e;
        Uint32 lastTicks = SDL_GetTicks();
        Uint64 lastTicksNs = SDL_GetTicksNS();
        Uint32 lastPresentTicks = lastTicks;
        Uint64 lastPresentTicksNs = lastTicksNs;
        Uint64 lastScoreFrameTicksNs = lastTicksNs;
        Uint64 nextPresentNs = lastTicksNs;
        Uint32 nextGarbageCollectTicks = lastTicks + 5000;
        bool mainWindowFocused = true;
        bool mainWindowMinimized = false;
        constexpr double kFpsDisplayUpdatePeriodSec = 0.25;
        double updateFpsSmoothed = 0.0;
        double renderFpsSmoothed = 0.0;
        double updateFpsAccumSec = 0.0;
        double renderFpsAccumSec = 0.0;
        int updateFpsAccumFrames = 0;
        int renderFpsAccumFrames = 0;
        double updateFpsDisplayValue = 0.0;
        double renderFpsDisplayValue = 0.0;
        int updateFpsDisplay = 0;
        int renderFpsDisplay = 0;

        PauseAudioSliders pauseAudioSliders(ren);
        ModalBackdrop pauseBackdrop;
        ModalBackdrop touchControlBackdrop;
        ModalBackdrop playerFlashBackdrop;
        ModalBackdrop endpointSpinBackdrop;
        bool pauseVolumeDirty=false;
        SDL_Rect pauseBtnContinue{0,0,0,0};
        SDL_Rect pauseBtnRestart{0,0,0,0};
        SDL_Rect pauseBtnExit{0,0,0,0};
        SDL_Rect pauseBtnSettings{0,0,0,0};
        bool pauseSettingsRequested = false;
        constexpr float kPauseMenuAnimDurationSec = 0.22f;
        constexpr float kPauseButtonFadeDelay = 0.46f;
        float pauseMenuAnim = 0.0f;
        bool pauseMenuClosing = false;
        bool lowPowerSuspendActive = false;
        Uint32 lowPowerSuspendEligibleTicks = 0;
        constexpr Uint32 kLowPowerSuspendDelayMs = 1250;

        auto openPauseMenu = [&]() {
            flushPendingAchievements(true);
            if (levelCompleteActive) return;
            paused = true;
            pauseMenuClosing = false;
            if (saveQuickResume) saveQuickResume();
        };
        auto closePauseMenu = [&]() {
            if (!paused) return;
            pauseMenuClosing = true;
        };
        auto togglePauseMenu = [&]() {
            if (paused && !pauseMenuClosing) closePauseMenu();
            else openPauseMenu();
        };
        auto handlePauseSelect = [&](int sel) {
            pauseSelection = sel;
            const char* pauseControls[] = {"resume", "restart", "quit", "settings"};
            if (sel < 0 || sel >= 4) return;
            UiClickRelease::request();
            const auto& action = pauseMenuScript.control(pauseControls[sel]);
            if (action.action == "resume") {
                closePauseMenu();
            } else if (action.action == "restart") {
                deathSequenceActive = false;
                deathTimer = 0;
                droppedCoins.clear();
                if(!reloadLevel()) return;
                paused = false;
                pauseMenuAnim = 0.0f;
                pauseMenuClosing = false;
                if (saveQuickResume) saveQuickResume();
            } else if (action.action == "menu") {
                pauseSettingsRequested = true;
            } else if (action.action == "quit") {
                if (hardmodeRun) (void)saveGameToDisk();
                returnToSelect = true;
                levelRunning = false;
            }
        };
        auto enterLowPowerSuspend = [&]() {
            flushPendingAchievements(true);
            if (lowPowerSuspendActive) return;
            paused = true;
            stopDebugButtonEditing();
            unloadGameplayAssets();
            lowPowerSuspendActive = true;
            lastTicks = SDL_GetTicks();
            lastTicksNs = SDL_GetTicksNS();
            lastPresentTicks = lastTicks;
            lastPresentTicksNs = lastTicksNs;
            nextPresentNs = lastTicksNs;
            SDL_Log("Low power mode: suspended reloadable assets");
        };
        auto exitLowPowerSuspend = [&]() -> bool {
            if (!lowPowerSuspendActive) return true;
            bgWorldIdForLoad = levelManager.worldId(); // ensure only the active world's bg is restored
            bool restored = false;
            for (int attempt = 0; attempt < 3 && !restored; ++attempt) {
                if (attempt > 0) {
                    SDL_Delay(50);
                }
                restored = loadGameplayAssets();
            }
            if (!restored) {
                reportStartupError("Low Power Recovery Error",
                                   std::string("Failed to restore gameplay assets: ") + SDL_GetError(),
                                   win);
                running = false;
                levelRunning = false;
                return false;
            }
            // Rebuild player animation frame pointer arrays: they held pointers into
            // playerFramesByName which was cleared by unloadGameplayAssets(), and
            // loadGameplayAssets() just rebuilt playerFramesByName at new addresses.
            animIdleFrames   = framesFromNames(animCfg.idle);
            animWalkFrames   = framesFromNames(animCfg.walk);
            animJumpFrames   = framesFromNames(animCfg.jump);
            animFallFrames   = framesFromNames(animCfg.fall);
            animCrouchFrames = framesFromNames(animCfg.crouch);
            animSkidFrames   = framesFromNames(animCfg.skid);
            animHurtFrames   = framesFromNames(animCfg.hurt);
            animDeathFrames  = framesFromNames(animCfg.death);
            applyAudioVolumes();
            if (audio.isReady()) {
                audio.loadLevelMusic(levelManager.musicPath());
            }
            lowPowerSuspendActive = false;
            lastTicks = SDL_GetTicks();
            lastTicksNs = SDL_GetTicksNS();
            lastPresentTicks = lastTicks;
            lastPresentTicksNs = lastTicksNs;
            nextPresentNs = lastTicksNs;
            SDL_Log("Low power mode: restored gameplay assets");
            return true;
        };
        auto updateLowPowerSuspendState = [&]() -> bool {
            // Unloading assets stops the victory track, which completion would
            // mistake for its natural end. Defer suspension until it finishes.
            const bool shouldSuspend = lowPowerModeEnabled &&
                                       powerManagementEnabled &&
                                       !levelCompleteActive &&
                                       (mainWindowMinimized || !mainWindowFocused);
            if (shouldSuspend) {
                const Uint32 now = SDL_GetTicks();
                if (lowPowerSuspendEligibleTicks == 0) {
                    lowPowerSuspendEligibleTicks = now;
                }
                if ((now - lowPowerSuspendEligibleTicks) >= kLowPowerSuspendDelayMs) {
                    enterLowPowerSuspend();
                }
                return true;
            }
            lowPowerSuspendEligibleTicks = 0;
            if (lowPowerSuspendActive) {
                return !exitLowPowerSuspend();
            }
            return false;
        };
        auto toggleDetailedDebugger = [&]() {
            if (!debugToolsEnabled()) {
                showDetailedDebugger = false;
                return;
            }
            showDetailedDebugger = !showDetailedDebugger;
            if (debugToolsEnabled() && showDetailedDebugger && !debugWin) {
#if PLATFORMER_MOBILE
                debugWin = win;
                debugRen = ren;
#else
                debugWin = SDL_CreateWindow("Detailed Debugger",
                                            560, 760,
                                            SDL_WINDOW_RESIZABLE);
                if (debugWin) {
                    #if defined(_WIN32)
                    debugRen = SDL_CreateRenderer(debugWin, "direct3d11");
                    if (!debugRen) debugRen = SDL_CreateRenderer(debugWin, "direct3d");
                    if (!debugRen) debugRen = SDL_CreateRenderer(debugWin, nullptr);
                    #else
                    debugRen = SDL_CreateRenderer(debugWin, nullptr);
                    #endif
                    if (!debugRen) {
                        SDL_DestroyWindow(debugWin);
                        debugWin = nullptr;
                        showDetailedDebugger = false;
                    }
                } else {
                    showDetailedDebugger = false;
                }
#endif
            } else if (!showDetailedDebugger) {
#if PLATFORMER_MOBILE
                debugWin = nullptr;
                debugRen = nullptr;
#endif
            }
            if (debugWin) {
#if !PLATFORMER_MOBILE
                if (showDetailedDebugger) SDL_ShowWindow(debugWin);
                else SDL_HideWindow(debugWin);
#endif
            }
        };
        auto handleDetailedDebuggerTap = [&](int mx, int my) -> bool {
            if (!showDetailedDebugger) return false;
            SDL_Rect tab0{12, 38, 104, 36};
            SDL_Rect tab1{120, 38, 104, 36};
            SDL_Rect tab2{228, 38, 104, 36};
            SDL_Rect tab3{336, 38, 104, 36};
            SDL_Rect tab4{444, 38, 104, 36};
            SDL_Rect closeBtn{500, 8, 52, 24};
            SDL_Point pt{mx, my};
            auto pointInPaddedRect = [&](const SDL_Rect& r, int pad = 8) -> bool {
                SDL_Rect rr{r.x - pad, r.y - pad, r.w + pad * 2, r.h + pad * 2};
                return SDL_PointInRect(&pt, &rr);
            };
            bool handled = false;
            if (pointInPaddedRect(tab0)) { detailedDebugSubmenu = 0; handled = true; }
            else if (pointInPaddedRect(tab1)) { detailedDebugSubmenu = 1; handled = true; }
            else if (pointInPaddedRect(tab2)) { detailedDebugSubmenu = 2; handled = true; }
            else if (pointInPaddedRect(tab3)) { detailedDebugSubmenu = 3; handled = true; }
            else if (pointInPaddedRect(tab4)) { detailedDebugSubmenu = 4; handled = true; }
            else if (pointInPaddedRect(closeBtn, 10)) {
                stopDebugButtonEditing();
                toggleDetailedDebugger();
                handled = true;
            }
            if (detailedDebugSubmenu == 0) {
                SDL_Rect worldMinusBtn{};
                SDL_Rect worldPlusBtn{};
                SDL_Rect areaMinusBtn{};
                SDL_Rect areaPlusBtn{};
                SDL_Rect addBtn{};
                SDL_Rect removeBtn{};
                SDL_Rect clearBtn{};
                SDL_Rect worldValueBox{58, kDebugButtonEditorAnchorY, 120, 28};
                SDL_Rect areaValueBox{58, kDebugButtonEditorAnchorY + 34, 120, 28};
                buildDebugButtonEditorRects(
                    kDebugButtonEditorAnchorY,
                    worldMinusBtn, worldPlusBtn,
                    areaMinusBtn, areaPlusBtn,
                    addBtn, removeBtn, clearBtn);
                if (pointInPaddedRect(worldMinusBtn, 10)) { stopDebugButtonEditing(); detailedDebugButtonWorld = std::max(1, detailedDebugButtonWorld - 1); handled = true; }
                else if (pointInPaddedRect(worldPlusBtn, 10)) { stopDebugButtonEditing(); detailedDebugButtonWorld = std::min(99, detailedDebugButtonWorld + 1); handled = true; }
                else if (pointInPaddedRect(areaMinusBtn, 10)) { stopDebugButtonEditing(); detailedDebugButtonArea = std::max(1, detailedDebugButtonArea - 1); handled = true; }
                else if (pointInPaddedRect(areaPlusBtn, 10)) { stopDebugButtonEditing(); detailedDebugButtonArea = std::min(9, detailedDebugButtonArea + 1); handled = true; }
                else if (pointInPaddedRect(worldValueBox, 8)) { beginDebugButtonEditing(DebugButtonEditField::World, worldValueBox); handled = true; }
                else if (pointInPaddedRect(areaValueBox, 8)) { beginDebugButtonEditing(DebugButtonEditField::Area, areaValueBox); handled = true; }
                else if (pointInPaddedRect(addBtn, 10)) {
                    stopDebugButtonEditing();
                    levelManager.setButtonAreaActiveForDebug(detailedDebugButtonWorld, detailedDebugButtonArea, true);
                    handled = true;
                } else if (pointInPaddedRect(removeBtn, 10)) {
                    stopDebugButtonEditing();
                    levelManager.setButtonAreaActiveForDebug(detailedDebugButtonWorld, detailedDebugButtonArea, false);
                    handled = true;
                } else if (pointInPaddedRect(clearBtn, 10)) {
                    stopDebugButtonEditing();
                    levelManager.clearButtonAreasForDebug();
                    handled = true;
                }
            } else if (debugButtonEditField != DebugButtonEditField::None) {
                stopDebugButtonEditing();
            }
            if (detailedDebugSubmenu == 1) {
                SDL_Rect prevBtn{12, 92, 120, 34};
                SDL_Rect nextBtn{142, 92, 120, 34};
                if (pointInPaddedRect(prevBtn, 10)) { detailedDebugObjectIndex--; handled = true; }
                if (pointInPaddedRect(nextBtn, 10)) { detailedDebugObjectIndex++; handled = true; }
            } else if (detailedDebugSubmenu == 4) {
                SDL_Rect prevBtn{12, 92, 120, 34};
                SDL_Rect nextBtn{142, 92, 120, 34};
                if (pointInPaddedRect(prevBtn, 10)) { detailedDebugTextureIndex--; handled = true; }
                if (pointInPaddedRect(nextBtn, 10)) { detailedDebugTextureIndex++; handled = true; }
            }
            return handled;
        };
        auto dropPlayerCoins = [&](float originX, float originY) {
            const int owned = levelManager.coinCount();
            if (owned <= 0) return;
            levelManager.resetCoinCount();
            const int spawnCount = std::min(owned, 120);
            droppedCoins.reserve(droppedCoins.size() + spawnCount);
            int remaining = owned;
            for (int i = 0; i < spawnCount; ++i) {
                DroppedCoin c{};
                const float t = (spawnCount <= 1) ? 0.0f : (i / (float)(spawnCount - 1)) * 2.0f - 1.0f;
                c.x = originX;
                c.y = originY;
                c.vx = t * 280.0f;
                c.vy = -430.0f - 90.0f * std::fabs(t);
                c.life = 12.0f;
                // Short grace period so freshly dropped coins don't instantly re-collect.
                c.noPickupTimer = 0.45f;
                droppedCoins.push_back(c);
                remaining--;
            }
            int idx = 0;
            while (remaining > 0 && !droppedCoins.empty()) {
                droppedCoins[idx % droppedCoins.size()].value++;
                remaining--;
                idx++;
            }
        };

        auto spawnWaterParticle = [&](float x, float y, float vx, float vy, float life, float size, bool splash) {
            if (waterParticles.size() > 160) {
                waterParticles.erase(waterParticles.begin(), waterParticles.begin() + std::min<std::size_t>(waterParticles.size(), 24));
            }
            WaterParticle p{};
            p.x = x;
            p.y = y;
            p.vx = vx;
            p.vy = vy;
            p.life = life;
            p.maxLife = std::max(0.05f, life);
            p.size = size;
            p.splash = splash;
            waterParticles.push_back(p);
        };
        auto emitWaterInteraction = [&](const SDL_FRect& body, WaterVisuals::InteractionState& state, float dt) {
            const auto interaction = WaterVisuals::interact(map, body, state, dt,
                levelWrapXEnabled(), levelWrapYEnabled());
            const float speed = std::fabs(interaction.vy) + std::fabs(interaction.vx) * 0.35f;
            if (interaction.splash) {
                waterEffects.splash(interaction.x, interaction.surfaceY, speed);
                const float impact = std::clamp(speed / 240.0f, 0.35f, 1.5f);
                const int count = std::clamp((int)(body.w * 0.4f), 5, 16);
                for (int i = 0; i < count; ++i) {
                    const float side = 2.0f * i / (count - 1) - 1.0f;
                    spawnWaterParticle(interaction.x + side * body.w * 0.4f, interaction.surfaceY - 1.0f,
                        side * 95.0f * impact + interaction.vx * 0.08f,
                        -(80.0f + (1.0f - std::fabs(side)) * 65.0f) * impact,
                        0.55f, 2.5f, true);
                }
            }
            if (interaction.wake && !interaction.splash) {
                waterEffects.splash(interaction.x, interaction.surfaceY, 70.0f);
            }
            if (interaction.bubble) {
                const float x = body.x + body.w * 0.5f;
                const float y = body.y + body.h * 0.65f;
                if (WaterVisuals::wet(map, (int)std::floor(x / map.tileSize),
                    (int)std::floor(y / map.tileSize), levelWrapXEnabled(), levelWrapYEnabled())) {
                    spawnWaterParticle(x, y, -interaction.vx * 0.04f, -32.0f,
                        1.2f, std::clamp(body.w * 0.1f, 1.5f, 3.5f), false);
                }
            }
        };

        auto removeTimewarpObjectsAndExit = [&]() {
            // Keep map objects intact when a boss starts (do not destroy end post or other markers).
            setFastTravelActiveDir(-1, "boss_start_disable_timewarp");
            fastTravelOverlapWasActive = false;
            fastTravelBlendVx = 0.0f;
            fastTravelBlendVy = 0.0f;
            fastTravelCooldown = std::max(fastTravelCooldown, 0.30f);
            timeTravelTriggerCooldown = std::max(timeTravelTriggerCooldown, 0.50f);
        };
        auto restoreEndPostsFromRawLevel = [&]() {
            TileMap rawMap;
            std::vector<ObjectInstance> rawObjects;
            LevelMeta rawMeta;
            if (!loadLevelBNNLVL(levelManager.levelPath(), rawMap, rawObjects, rawMeta)) {
                SDL_Log("endpost.restore: failed to load raw level data: %s", levelManager.levelPath().c_str());
                return;
            }

            for (const auto& rawObj : rawObjects) {
                if (rawObj.id != "67") continue;
                bool repaired = false;
                for (const auto& curObj : objects) {
                    if (curObj.id != "67") continue;
                    if (std::fabs(curObj.x - rawObj.x) <= 0.5f && std::fabs(curObj.y - rawObj.y) <= 0.5f) {
                        repaired = true;
                        break;
                    }
                }
                if (!repaired) {
                    objects.push_back(rawObj);
                }
            }

            for (auto& curObj : objects) {
                if (curObj.id == "67") continue;
                for (const auto& rawObj : rawObjects) {
                    if (rawObj.id != "67") continue;
                    if (std::fabs(curObj.x - rawObj.x) <= 0.5f && std::fabs(curObj.y - rawObj.y) <= 0.5f) {
                        curObj.id = "67";
                        break;
                    }
                }
            }

            for (int idx = 0; idx < (int)rawMap.tileIds.size(); ++idx) {
                if ((int)rawMap.tileIds[idx] != 30) continue;
                if (rawMap.w <= 0) continue;
                const int tx = idx % rawMap.w;
                const int ty = idx / rawMap.w;
                if (tx < 0 || ty < 0 || tx >= map.w || ty >= map.h) continue;
                const int dstIdx = ty * map.w + tx;
                if ((int)map.tileIds[dstIdx] != 30) {
                    levelManager.setTileAt(map, dstIdx, 30);
                }
            }
            refreshObjectIdCache();
        };

        std::string quickResumeLevel, quickResumeRevision;
        saveQuickResume = [&]() {
            if (!PLATFORMER_IOS || levelLoadFailed) return;
            try {
                const auto path = levelManager.levelPath();
                flushPendingAchievements(true);
                if (deathSequenceActive || levelCompleteActive || path.find("://") != std::string::npos) {
                    quickResume.clear(); return;
                }
                if (path != quickResumeLevel) {
                    quickResumeLevel = path;
                    LevelLoadSafety::ScopedReadLimit boundedLevelRead;
                    const auto source = ReadTextFile(path);
                    quickResumeRevision = source.empty() ? std::string() : IosQuickResume::revision(source);
                }
                nlohmann::json state = {
                    {"level_path", path}, {"custom_level_name", customLevelName},
                    {"allow_next_level_progression", allowNextLevelProgression}, {"hardmode_practice",hardmodePractice},
                    {"map", {{"w",map.w},{"h",map.h},{"tile_size",map.tileSize},{"tile_ids",map.tileIds},{"bg",map.bg}}},
                    {"player", {{"x",player.x},{"y",player.y},{"vx",player.vx},{"vy",player.vy},{"w",player.w},{"h",player.h},
                        {"onGround",player.onGround},{"hasShield",player.hasShield},{"inWater",player.inWater},{"drownTimer",player.drownTimer},
                        {"facing",player.facing},{"anim",player.anim},{"animTime",player.animTime},{"slideTime",player.slideTime},
                        {"slideDirection",player.slideDirection},{"tilePushDirection",player.tilePushDirection},{"tile12BounceActive",player.tile12BounceActive},
                        {"jumpAscent",player.jumpAscent}}},
                    {"meta", {{"world",meta.world},{"area",meta.area},{"time",meta.time},{"wrap_x",wrapTriggerXActive},{"wrap_y",wrapTriggerYActive},
                        {"theme_override",meta.themeOverride},{"bouncy_tile_12",meta.bouncyTile12},{"use_in_development_features",meta.useInDevelopmentFeatures}}},
                    {"checkpoint", {{"active",checkpointActive},{"level_path",checkpointLevelPath},{"tile_x",checkpointTileX},{"tile_y",checkpointTileY}}},
                    {"active_button_world_areas",levelManager.activeButtonWorldAreas()},
                    {"level_timer_seconds",levelTimerSeconds},{"lives_count",livesCount},{"score_count",scoreCount},{"coin_count",levelManager.coinCount()},
                    {"player_invincible_timer",playerInvincibleTimer},{"level_load_death_grace_timer",levelLoadDeathGraceTimer},
                    {"player_spawn_lock_frames",playerSpawnLockFrames},{"player_spawn_lock_x",playerSpawnLockX},{"player_spawn_lock_y",playerSpawnLockY},
                    {"cycling_blocks",{{"tick",cyclingBlocks.tick},{"remainder",cyclingBlocks.remainder}}}
                };
                state["objects"] = nlohmann::json::array();
                for (size_t i = 0; i < objects.size(); ++i) {
                    const auto& object = objects[i];
                    nlohmann::json entry = {{"id",object.id},{"x",object.x},{"y",object.y},{"layer",object.layer}};
                    if (object.parameterValue) entry["parameter_value"] = *object.parameterValue;
                    if (i < movingPlatformStates.size()) {
                        entry["platform_elapsed"] = movingPlatformStates[i].elapsed;
                        entry["platform_started"] = movingPlatformStates[i].started;
                    }
                    state["objects"].push_back(std::move(entry));
                }
                state["boss"] = {{"active",bossState.active},{"world",bossState.world},{"source_world",bossState.sourceWorld},
                    {"health",bossState.health},{"max_health",bossState.maxHealth},{"x",bossState.x},{"y",bossState.y},
                    {"vx",bossState.vx},{"vy",bossState.vy},{"phase",bossState.phase},{"hurt_flash",bossState.hurtFlash},
                    {"activation_cooldown",bossState.activationCooldown},{"replay_index",static_cast<uint64_t>(bossState.replayIndex)},
                    {"replay_frame_acc",bossState.replayFrameAcc},{"rainbow_timer",bossState.rainbowTimer},
                    {"secret_shot_timer",bossState.secretShotTimer},{"secret_touch_damage_cooldown",bossState.secretTouchDamageCooldown},
                    {"boss_player_contact_cooldown",bossState.bossPlayerContactCooldown}};
                state["parameter_contacts"] = parameterContacts;
                state["shell_states"] = nlohmann::json::array();
                for (const auto& shell : shellChrakerStates) state["shell_states"].push_back({{"time",shell.time},{"facing",shell.facing},{"cycling",shell.cycling}});
                state["dropped_coins"] = nlohmann::json::array();
                for (const auto& coin : droppedCoins) state["dropped_coins"].push_back({{"x",coin.x},{"y",coin.y},{"vx",coin.vx},{"vy",coin.vy},{"life",coin.life},{"no_pickup_timer",coin.noPickupTimer},{"value",coin.value}});
                state["secret_fireballs"] = nlohmann::json::array();
                for (const auto& shot : secretFireballs) state["secret_fireballs"].push_back({{"x",shot.x},{"y",shot.y},{"vx",shot.vx},{"vy",shot.vy},{"timer",shot.timer},{"phase",shot.phase}});
                state["secret_explosions"] = nlohmann::json::array();
                for (const auto& blast : secretExplosions) state["secret_explosions"].push_back({{"x",blast.x},{"y",blast.y},{"radius",blast.radius},{"life",blast.life},{"hitPlayer",blast.hitPlayer},{"hitBoss",blast.hitBoss}});
                if (!quickResume.save(state, activeSaveSlotIndex, quickResumeRevision)) SDL_Log("Quick resume snapshot could not be saved");
            } catch (const std::exception& error) {
                SDL_Log("Quick resume snapshot skipped: %s", error.what());
            }
        };
        IosAppSleep::Hook quickResumeSleep([&](bool asleep) { if (asleep) saveQuickResume(); });
        Uint64 nextQuickResume = SDL_GetTicks() + 5000;
        saveQuickResume();

        while (levelRunning) {
            // Menus and debug tools keep a visible pointer; ordinary play does not.
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
            const bool showCursor=paused||!mainWindowFocused||showDetailedDebugger||debugFreeCamera.active;
            if(SDL_CursorVisible()!=showCursor) {
                if(showCursor)SDL_ShowCursor();else SDL_HideCursor();
            }
#endif
            if (assetLoadCanceled) { running = false; break; }
            if (!debugToolsEnabled() && debugWin && debugWin != win) {
                showDetailedDebugger = false;
                SDL_HideWindow(debugWin);
            }
            recoverAudioIfNeeded(true);
            if (PLATFORMER_IOS && SDL_GetTicks() >= nextQuickResume) {
                saveQuickResume(); nextQuickResume = SDL_GetTicks() + 5000;
            }
            const Uint64 nowNs = SDL_GetTicksNS();
            const bool updateDue=!gameplayFpsCap || nowNs-lastTicksNs>=FrameRateCaps::period(gameplayFpsCap);
            const double dtPrecise = updateDue ? (double)(nowNs - lastTicksNs) / 1000000000.0 : 0.0;
            const float dt = GameplayDeltaTime(dtPrecise);
            AudioSystem::pumpEventSfx();
            if (debugFreeCamera.active && !debugToolsEnabled()) {
                debugFreeCamera.active=false;
                exclusionCamera.reset();
            }
            const MovementConfig activeMovement = CharacterCreator::movementFor(characterAppearance, movementCfg, !Edition::lite);
            if (updateDue && !paused) spikeImpact.remaining = std::max(0.0f, spikeImpact.remaining - dt);
            if (updateDue && !paused) {
                for (auto it = bumperImpacts.begin(); it != bumperImpacts.end();) {
                    it->second.update(dt);
                    if (it->second.remaining <= 0.0f && it->second.cooldownRemaining <= 0.0f) it = bumperImpacts.erase(it);
                    else ++it;
                }
                for (auto& spark : bumperSparks) {
                    spark.life -= dt;
                    spark.x += spark.vx * dt;
                    spark.y += spark.vy * dt;
                    spark.vy += 210.0f * dt;
                    spark.vx *= std::exp(-2.8f * dt);
                }
                bumperSparks.erase(std::remove_if(bumperSparks.begin(), bumperSparks.end(),
                    [](const BumperSpark& spark) { return spark.life <= 0.0f; }), bumperSparks.end());
            }
            if(updateDue) lastTicksNs = nowNs;
            lastTicks = SDL_GetTicks();
            SetTextScaleMultiplier(UiScale::fitScale(kBaseScreenW,kBaseScreenH,UiScale::multiplier(uiScalePercent),600,400,uiEdgePadding));
            auto isVerticalWrapEnabledAtX = [&](float) -> bool {
                return levelWrapYEnabled();
            };
            // Suspension unloads the render targets and sprite frames. Keep its
            // pause intact until focus returns and the assets have been restored.
            if (updateDue && levelCompleteActive && !lowPowerSuspendActive) {
                paused = false;
                pauseMenuAnim = 0.0f;
                pauseMenuClosing = false;
            }
            if (paused) {
                const float animStep = (kPauseMenuAnimDurationSec > 0.0f) ? (dt / kPauseMenuAnimDurationSec) : 1.0f;
                pauseMenuAnim += pauseMenuClosing ? -animStep : animStep;
                if (pauseMenuAnim <= 0.0f) {
                    pauseMenuAnim = 0.0f;
                    if (pauseMenuClosing) {
                        paused = false;
                        pauseMenuClosing = false;
                    }
                } else if (pauseMenuAnim >= 1.0f) {
                    pauseMenuAnim = 1.0f;
                }
            }
            updateFpsAccumSec += dtPrecise;
            if(updateDue) ++updateFpsAccumFrames;
            if (updateFpsAccumSec >= kFpsDisplayUpdatePeriodSec) {
                updateFpsDisplayValue = (updateFpsAccumSec > 0.0) ? (double)updateFpsAccumFrames / updateFpsAccumSec : 0.0;
                if (updateFpsSmoothed <= 0.0) updateFpsSmoothed = updateFpsDisplayValue;
                else updateFpsSmoothed += (updateFpsDisplayValue - updateFpsSmoothed) * 0.35;
                updateFpsDisplayValue = std::max(0.0, updateFpsSmoothed);
                updateFpsDisplay = (int)std::lround(updateFpsDisplayValue);
                updateFpsAccumSec = std::fmod(updateFpsAccumSec, kFpsDisplayUpdatePeriodSec);
                updateFpsAccumFrames = 0;
            }
            if (updateDue && !paused && !deathSequenceActive && !levelCompleteActive && !lowPowerSuspendActive) {
                const auto activated = LevelParameters::updateIndexed(player, map, objects, objectIndex.parameters, parameterContacts,
                    meta, wrapTriggerXActive, wrapTriggerYActive);
                if (!activated.empty()) {
                    for (int id : activated) {
                        if (id == 1102) wrapTriggerXActive = meta.wrapX;
                        if (id == 1103) wrapTriggerYActive = meta.wrapY;
                    }
                    const auto previousMusic = levelManager.musicPath();
                    levelManager.applyLevelConfig(meta);
                    map.bouncyTile12 = meta.bouncyTile12;
                    currentLevelThemeOverride = meta.themeOverride;
                    currentLevelId = loadedLevelId();
                    syncWorldBackground();
                    refreshLevelTitle();
                    if (levelManager.musicPath() != previousMusic) audio.loadLevelMusic(levelManager.musicPath());
                }
            }
            bool temp1TouchedThisFrame = false;
            wrapTriggerXActive = UpdateIndexedLevelWrapTriggerState(player, objects, objectIndex.wrapXOn, objectIndex.wrapXOff, wrapTriggerXActive);
            wrapTriggerYActive = UpdateIndexedLevelWrapTriggerState(player, objects, objectIndex.wrapYOn, objectIndex.wrapYOff, wrapTriggerYActive);
            const bool gameplayWrapX = levelWrapXEnabled();
            const bool gameplayWrapY = isVerticalWrapEnabledAtX(player.x);
            verticalWrapActive = gameplayWrapY;
            SetHorizontalWrapCollision(gameplayWrapX);
            SetVerticalWrapCollision(gameplayWrapY);
            frameMsHistory[frameMsHistoryHead] = (float)(dtPrecise * 1000.0);
            {
                long rssKB = -1, vmKB = -1;
                if (readProcessMemoryKB(rssKB, vmKB) && rssKB >= 0) {
                    memRssHistory[frameMsHistoryHead] = (float)rssKB / 1024.0f;
                } else {
                    memRssHistory[frameMsHistoryHead] = 0.0f;
                }
            }
            frameMsHistoryHead = (frameMsHistoryHead + 1) % (int)frameMsHistory.size();
            if (updateDue && !paused && !deathSequenceActive) {
                levelTimerSeconds += dt;
                levelReloadTitleTimer = std::max(0.0f, levelReloadTitleTimer - dt);
            }
            if (fastTravelCooldown > 0.0f) {
                fastTravelCooldown = std::max(0.0f, fastTravelCooldown - dt);
            }
            if (timeTravelTriggerCooldown > 0.0f) {
                timeTravelTriggerCooldown = std::max(0.0f, timeTravelTriggerCooldown - dt);
            }
            if (cameraSmoothingSuppressTimer > 0.0f) {
                cameraSmoothingSuppressTimer = std::max(0.0f, cameraSmoothingSuppressTimer - dt);
            }
            if (bossState.hurtFlash > 0.0f) {
                bossState.hurtFlash = std::max(0.0f, bossState.hurtFlash - dt);
            }
            if (bossState.rainbowTimer > 0.0f) {
                bossState.rainbowTimer = std::max(0.0f, bossState.rainbowTimer - dt);
            }
            if (bossState.activationCooldown > 0.0f) {
                bossState.activationCooldown = std::max(0.0f, bossState.activationCooldown - dt);
            }
            if (bossState.secretTouchDamageCooldown > 0.0f) {
                bossState.secretTouchDamageCooldown = std::max(0.0f, bossState.secretTouchDamageCooldown - dt);
            }
            if (bossState.bossPlayerContactCooldown > 0.0f) {
                bossState.bossPlayerContactCooldown = std::max(0.0f, bossState.bossPlayerContactCooldown - dt);
            }
            if (playerInvincibleTimer > 0.0f) {
                playerInvincibleTimer = std::max(0.0f, playerInvincibleTimer - dt);
            }
            if (levelLoadDeathGraceTimer > 0.0f) {
                levelLoadDeathGraceTimer = std::max(0.0f, levelLoadDeathGraceTimer - dt);
            }
            if (updateDue && !paused && !deathSequenceActive && !droppedCoins.empty()) {
                auto tileSolidAt = [&](float wx, float wy) -> bool {
                    const int tx = (int)std::floor(wx / map.tileSize);
                    const int ty = (int)std::floor(wy / map.tileSize);
                    if (ty >= map.h) return false; // allow dropped coins to fall out of the level
                    if (tx < 0 || ty < 0 || tx >= map.w) return true;
                    const int tidx = ty * map.w + tx;
                    return map.solid[tidx] != 0 || map.semisolid[tidx] != 0;
                };
                const float coinR = 8.0f;
                for (auto& c : droppedCoins) {
                    const float prevX = c.x;
                    const float prevY = c.y;
                    c.life -= dt;
                    c.noPickupTimer = std::max(0.0f, c.noPickupTimer - dt);
                    c.vy += 1900.0f * dt;
                    c.vy = std::min(c.vy, 1300.0f);
                    c.x += c.vx * dt;
                    c.y += c.vy * dt;
                    if (tileSolidAt(c.x - coinR, c.y)) {
                        const int gx = (int)std::floor((c.x - coinR) / map.tileSize);
                        c.x = (gx + 1) * map.tileSize + coinR;
                        c.vx = std::fabs(c.vx) * 0.35f;
                    }
                    if (tileSolidAt(c.x + coinR, c.y)) {
                        const int gx = (int)std::floor((c.x + coinR) / map.tileSize);
                        c.x = gx * map.tileSize - coinR;
                        c.vx = -std::fabs(c.vx) * 0.35f;
                    }
                    if (tileSolidAt(c.x, c.y - coinR)) {
                        const int gy = (int)std::floor((c.y - coinR) / map.tileSize);
                        c.y = (gy + 1) * map.tileSize + coinR;
                        c.vy = std::fabs(c.vy) * 0.25f;
                    }
                    if (tileSolidAt(c.x, c.y + coinR)) {
                        int gy = (int)std::floor((c.y + coinR) / map.tileSize);
                        c.y = gy * map.tileSize - coinR;
                        c.vy *= -0.28f;
                        if (std::fabs(c.vy) < 28.0f) c.vy = 0.0f;
                        c.vx *= 0.78f;
                    }
                    // If a coin is still embedded in geometry (e.g. spawned inside a wall),
                    // roll back to the nearest valid previous axis and dampen velocity.
                    if (tileSolidAt(c.x, c.y)) {
                        if (!tileSolidAt(prevX, c.y)) c.x = prevX;
                        else if (!tileSolidAt(c.x, prevY)) c.y = prevY;
                        else {
                            c.x = prevX;
                            c.y = prevY;
                        }
                        c.vx *= -0.25f;
                        c.vy *= -0.25f;
                    }
                    for (int index : objectIndex.launchers) {
                        const auto& object = objects[index];
                        const int id = objectIds[index];
                        float launchY = c.y, launchVy = c.vy;
                        const int direction = CoinLauncher::bounce(id, object.x, object.y,
                            prevX, prevY, c.x, launchY, launchVy,
                            gameplayWrapX ? (float)(map.w * map.tileSize) : 0.0f,
                            gameplayWrapY ? (float)(map.h * map.tileSize) : 0.0f);
                        if (!direction || tileSolidAt(c.x, launchY) ||
                            tileSolidAt(c.x - coinR, launchY) || tileSolidAt(c.x + coinR, launchY) ||
                            tileSolidAt(c.x, launchY - coinR + 0.01f) ||
                            tileSolidAt(c.x, launchY + coinR - 0.01f)) continue;
                        c.y = launchY;
                        c.vy = launchVy;
                        if (id == 46) triggerBumperImpact(index, object.x, object.y, (float)direction);
                        break;
                    }
                    c.vx *= std::exp(-2.0f * dt);
                }
                droppedCoins.erase(std::remove_if(droppedCoins.begin(), droppedCoins.end(), [&](const DroppedCoin& c) {
                    if (c.life <= 0.0f) return true;
                    if (c.y - coinR > (float)(map.h * map.tileSize) + 128.0f) return true;
                    const bool touched = c.noPickupTimer <= 0.0f && !WrappedView::copies(
                        c.x - coinR, c.y - coinR, coinR * 2, coinR * 2,
                        player.x, player.y, static_cast<float>(player.w), static_cast<float>(player.h),
                        gameplayWrapX ? static_cast<float>(map.w * map.tileSize) : 0.0f,
                        gameplayWrapY ? static_cast<float>(map.h * map.tileSize) : 0.0f).empty();
                    if (!touched) return false;
                    levelManager.addCoins(std::max(1, c.value));
                    audio.playCoinSfx();
                    return true;
                }), droppedCoins.end());
            }
            // Keep level music looping even if backend loop handling stops unexpectedly.
            audio.updateGameplayPause(paused, dt);
            audio.ensureLevelMusic(paused, deathSequenceActive, levelCompleteActive);
            {
                const float target = levelCompleteActive ? 1.0f : 0.0f;
                const float speed = 4.5f;
                if (levelCompleteUiLerp < target) {
                    levelCompleteUiLerp = std::min(target, levelCompleteUiLerp + speed * dt);
                } else if (levelCompleteUiLerp > target) {
                    levelCompleteUiLerp = std::max(target, levelCompleteUiLerp - speed * dt);
                }
            }
            if (updateDue && levelCompleteActive && !lowPowerSuspendActive && !levelCompleteCounting) {
                if (!audio.isReady() || levelCompleteAudioChannel < 0 || !audio.isChannelPlaying(levelCompleteAudioChannel)) {
                    levelCompleteCounting = true;
                }
            }
            if (updateDue && levelCompleteActive && !lowPowerSuspendActive && levelCompleteCounting && !paused) {
                if (completionTally.finished()) {
                    if (!levelCompleteNextPath.empty()) {
                        const int completedWorldId = levelManager.worldId();
                        const bool campaignCompletion = IsCampaignLevelPath(levelManager.levelPath()) && !hardmodePractice && !hardmodeRun;
                        if (transitionToLevelPath(levelCompleteNextPath)) {
                            if (campaignCompletion && completedWorldId >= 1 && completedWorldId <= 6 &&
                                levelManager.worldId() != completedWorldId && achievements.unlock("complete_world")) saveClientSettings();
                            if (Edition::lite || hardmodeRun || levelManager.worldId() != completedWorldId) {
                                (void)saveGameToDisk();
                            }
                            continue;
                        }
                    }
                    returnToSelect = true;
                    levelRunning = false;
                    continue;
                }
            }

        float inputMove = 0.0f;
        bool inputDown = false;
        int screenW = kBaseScreenW;
        int screenH = kBaseScreenH;
        const auto touchPauseButton = TouchPauseButton::layout(win, kBaseScreenW, kBaseScreenH);
        const bool showTouchPauseButton = TouchPauseButton::enabled(androidPauseButtonEnabled);
        const float mobileUiScale = UiScale::multiplier(uiScalePercent) * UiScale::menuScreenMultiplier(screenW, screenH);
        const float minScreenDim = std::min((float)screenW, (float)screenH);
        const float baseUiSize = std::clamp(minScreenDim * 0.16f, 110.0f, 190.0f);
        float uiSize = std::clamp(baseUiSize * 2.0f * mobileUiScale, 96.0f, minScreenDim * 0.45f);
        float uiPad = std::clamp(uiSize * 0.22f, 20.0f, 44.0f) + (float)UiScale::safePadding(screenW,screenH,uiEdgePadding);
        uiSize=std::max(1.f,std::min(uiSize,(screenW-2*uiPad-3*34.f)/4.f));
        float uiGap = std::clamp(uiSize * 0.18f, 12.0f, 34.0f);
        SDL_FRect touchLeftBtn{uiPad, screenH - uiPad - uiSize, uiSize, uiSize};
        SDL_FRect touchRightBtn{uiPad + uiSize + uiGap, screenH - uiPad - uiSize, uiSize, uiSize};
        SDL_FRect touchDownBtn{uiPad + (uiSize + uiGap) * 2.0f, screenH - uiPad - uiSize, uiSize, uiSize};
        SDL_FRect touchJumpBtn{screenW - uiPad - uiSize, screenH - uiPad - uiSize, uiSize, uiSize};
        const float cameraButtonW=std::clamp(180.0f*mobileUiScale,140.0f,240.0f);
        const float cameraButtonH=std::clamp(52.0f*mobileUiScale,44.0f,72.0f);
        const SDL_FRect touchCameraBtn{screenW-uiPad-cameraButtonW,
            std::max({76.0f, screenH * 0.12f, showTouchPauseButton ?
                static_cast<float>(touchPauseButton.y + touchPauseButton.h + 16) : 0.0f}),cameraButtonW,cameraButtonH};
        bool touchLeft = false;
        bool touchRight = false;
        bool touchDown = false;
        bool touchJump = false;

        auto computeTouchButtons = [&]() {
            touchLeft = false;
            touchRight = false;
            touchDown = false;
            touchJump = false;
            if (paused) return;
            int winW = 0, winH = 0;
            getWindowSizeInPixelsCompat(win, winW, winH);
            auto expandRect = [](const SDL_FRect& r, float pad) {
                return SDL_FRect{r.x - pad, r.y - pad, r.w + pad * 2.0f, r.h + pad * 2.0f};
            };
            float hitPad = std::max(8.0f, uiSize * 0.12f);
            SDL_FRect leftHit = expandRect(touchLeftBtn, hitPad);
            SDL_FRect rightHit = expandRect(touchRightBtn, hitPad);
            SDL_FRect downHit = expandRect(touchDownBtn, hitPad);
            SDL_FRect jumpHit = expandRect(touchJumpBtn, hitPad);
            for (const auto& kv : activeTouches) {
                int wx = (int)std::lround(kv.second.x * winW);
                int wy = (int)std::lround(kv.second.y * winH);
                int gx = 0, gy = 0;
                if (!windowToGamePoint(wx, wy, winW, winH, kBaseScreenW, kBaseScreenH, gx, gy, 1.0f)) continue;
                float px = (float)gx;
                float py = (float)gy;
                if (pointInRectF(px, py, leftHit)) touchLeft = true;
                if (pointInRectF(px, py, rightHit)) touchRight = true;
                if (pointInRectF(px, py, downHit)) touchDown = true;
                if (pointInRectF(px, py, jumpHit)) touchJump = true;
            }
        };
        computeTouchButtons();

        const SDL_WindowID mainWindowId = SDL_GetWindowID(win);
        const bool embeddedDetailedDebugger = (showDetailedDebugger && debugWin == win && debugRen == ren);
        if (!paused || pauseMenuClosing) {
            pauseAudioSliders.cancel();
            if(pauseVolumeDirty) {saveClientSettings();pauseVolumeDirty=false;}
        }
        while (levelRunning && IosAppSleep::pollEvent(&e)) {
            if(e.type==SDL_EVENT_RENDER_TARGETS_RESET || e.type==SDL_EVENT_RENDER_DEVICE_RESET) {
                generatedTerrain.reset();
                touchControlBackdrop.reset();
            }
            // Input focus belongs to the most recent physical device.
            if(paused&&e.type==SDL_EVENT_KEY_DOWN&&e.key.repeat&&!UiHoverInput::allowsKeyboardSelection())continue;
            const bool slidersInteractive=paused && !pauseMenuClosing && pauseMenuAnim>=0.98f;
            if (slidersInteractive) {
                bool changed=false;
                bool consumed=pauseAudioSliders.input(e,win,kBaseScreenW,kBaseScreenH,musicVolume,sfxVolume,pauseSelection,changed);
                const auto direction=MenuFocus::fromEvent(e);
                if(direction!=MenuFocus::Direction::None) {
                    if(pauseSelection>=4 && !MenuFocus::vertical(direction)) {
                        int& volume=pauseSelection==4?musicVolume:sfxVolume;
                        const int next=std::clamp(volume+(direction==MenuFocus::Direction::Right?4:-4),0,128);
                        changed=changed || volume!=next;volume=next;
                    } else {
                        const std::array<SDL_Rect,6> controls{{pauseBtnContinue,pauseBtnRestart,pauseBtnExit,pauseBtnSettings,
                            pauseAudioSliders.rows[0],pauseAudioSliders.rows[1]}};
                        pauseSelection=MenuFocus::move(pauseSelection,controls,direction);
                    }
                    consumed=true;
                }
                if(changed) { applyAudioVolumes(); pauseVolumeDirty=true; }
                if(pauseVolumeDirty && !pauseAudioSliders.dragging()) {saveClientSettings();pauseVolumeDirty=false;}
                if(consumed) continue;
            }
            if (showTouchPauseButton && !paused && !deathSequenceActive && !levelCompleteActive &&
                TouchPauseButton::pressed(e, win, touchPauseButton, kBaseScreenW, kBaseScreenH)) {
                activeTouches.clear();
                openPauseMenu();
                UiClickRelease::request();
                continue;
            }
            {
                InputSystem::DetectionEvent ev;
                while (input.pollDetectionEvent(ev)) {
                    const char* typeStr = (ev.type == InputSystem::DetectionEvent::Type::Connected) ? "connected" : "disconnected";
                    SDL_Log("controller %s: id=%d name=\"%s\" connected=%d", typeStr, (int)ev.id, ev.name.c_str(), ev.connectedCount);
                }
            }
            if (e.type == SDL_QUIT || (PLATFORMER_IOS && e.type == SDL_EVENT_TERMINATING)) {
                if (saveQuickResume) saveQuickResume();
                if (hardmodeRun) (void)saveGameToDisk();
                running = false; levelRunning = false;
            }
            if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && debugWin &&
                e.window.windowID == SDL_GetWindowID(debugWin)) {
                SDL_HideWindow(debugWin);
                showDetailedDebugger = false;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                if (embeddedDetailedDebugger && e.button.windowID == mainWindowId) {
                    int winW = 0, winH = 0, gx = 0, gy = 0;
                    getWindowSizeInPixelsCompat(win, winW, winH);
                    if (windowToGamePoint(e.button.x, e.button.y, winW, winH, kBaseScreenW, kBaseScreenH, gx, gy, 1.0f)) {
                        if (handleDetailedDebuggerTap(gx, gy)) continue;
                    }
                } else if (debugWin && debugRen &&
                           e.button.windowID == SDL_GetWindowID(debugWin)) {
                    const int mx = e.button.x;
                    const int my = e.button.y;
                    (void)handleDetailedDebuggerTap(mx, my);
                }
            }
            if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND || e.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
                flushPendingAchievements(true);
                activeTouches.clear();
                hairMouse.release(characterParts);
                openPauseMenu();
            }
            if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
                lastTicks = SDL_GetTicks(); lastTicksNs = SDL_GetTicksNS();
                lastPresentTicks = lastTicks; lastPresentTicksNs = lastTicksNs;
                nextPresentNs = lastTicksNs;
            }
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                if (e.window.windowID == mainWindowId) {
                    mainWindowFocused = false;
                    hairMouse.release(characterParts);
                    openPauseMenu();
                }
            }
            if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
                if (e.window.windowID == mainWindowId) {
                    mainWindowFocused = true;
                }
            }
            if (e.type == SDL_EVENT_WINDOW_MINIMIZED) {
                if (e.window.windowID == mainWindowId) {
                    mainWindowMinimized = true;
                }
            }
            if (e.type == SDL_EVENT_WINDOW_RESTORED) {
                if (e.window.windowID == mainWindowId) {
                    mainWindowMinimized = false;
                }
            }
            if ((e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
                e.window.windowID == mainWindowId) {
                if (!lowPowerSuspendActive) applyDynamicResolutionFromWindow(false);
            }
            const bool isTextInputEvent =
#if defined(SDL_EVENT_TEXT_INPUT)
                (e.type == SDL_EVENT_TEXT_INPUT) ||
#endif
                (e.type == SDL_TEXTINPUT);
            if (isTextInputEvent &&
                showDetailedDebugger &&
                detailedDebugSubmenu == 0 &&
                debugButtonEditField != DebugButtonEditField::None) {
                const char* txt = e.text.text ? e.text.text : "";
                for (const char* p = txt; *p; ++p) {
                    if (*p < '0' || *p > '9') continue;
                    if (debugButtonEditBuffer.size() >= 3) break;
                    debugButtonEditBuffer.push_back(*p);
                }
                applyDebugButtonEditBuffer();
                continue;
            }
            if (e.type == SDL_EVENT_FINGER_DOWN) {
                if (!paused && debugToolsEnabled() && (e.tfinger.windowID==mainWindowId || e.tfinger.windowID==0)) {
                    int winW=0,winH=0,gx=0,gy=0;
                    getWindowSizeInPixelsCompat(win,winW,winH);
                    if (windowToGamePoint(static_cast<int>(std::lround(e.tfinger.x*winW)),
                        static_cast<int>(std::lround(e.tfinger.y*winH)),winW,winH,kBaseScreenW,kBaseScreenH,gx,gy,1.0f) &&
                        pointInRectF(static_cast<float>(gx),static_cast<float>(gy),touchCameraBtn)) {
                        hasTouchScreenDevice=true;
                        if (debugFreeCamera.active || (!deathSequenceActive && !levelCompleteActive)) {
                            debugFreeCamera.toggle(previousCameraX,previousCameraY);
                            exclusionCamera.reset();
                            UiClickRelease::request();
                        }
                        continue;
                    }
                }
                bool consumedByDebugger = false;
                if (embeddedDetailedDebugger &&
                    (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0)) {
                    int winW = 0, winH = 0;
                    getWindowSizeInPixelsCompat(win, winW, winH);
                    int wx = (int)std::lround(e.tfinger.x * winW);
                    int wy = (int)std::lround(e.tfinger.y * winH);
                    int gx = 0, gy = 0;
                    if (windowToGamePoint(wx, wy, winW, winH, kBaseScreenW, kBaseScreenH, gx, gy, 1.0f)) {
                        consumedByDebugger = handleDetailedDebuggerTap(gx, gy);
                    }
                } else if (debugWin && e.tfinger.windowID == SDL_GetWindowID(debugWin)) {
                    int dbgW = 0, dbgH = 0;
                    SDL_GetWindowSize(debugWin, &dbgW, &dbgH);
                    const int mx = (int)std::lround(e.tfinger.x * dbgW);
                    const int my = (int)std::lround(e.tfinger.y * dbgH);
                    consumedByDebugger = handleDetailedDebuggerTap(mx, my);
                }
                if (!paused && debugToolsEnabled() && !consumedByDebugger && e.tfinger.windowID == mainWindowId) {
                    // Touch hotspot (top-right) to toggle detailed debugger on mobile.
                    if (e.tfinger.x >= 0.92f && e.tfinger.y <= 0.10f) {
                        toggleDetailedDebugger();
                        consumedByDebugger = true;
                    }
                }
                if (!consumedByDebugger &&
                    (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0)) {
                    hasTouchScreenDevice = true;
                    activeTouches[e.tfinger.fingerID] = SDL_FPoint{e.tfinger.x, e.tfinger.y};
                }
            }
            if (e.type == SDL_EVENT_FINGER_MOTION) {
                if (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0 ||
                    activeTouches.find(e.tfinger.fingerID) != activeTouches.end()) {
                    activeTouches[e.tfinger.fingerID] = SDL_FPoint{e.tfinger.x, e.tfinger.y};
                }
            }
            if (e.type == SDL_EVENT_FINGER_UP) {
                if (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0 ||
                    activeTouches.find(e.tfinger.fingerID) != activeTouches.end()) {
                    activeTouches.erase(e.tfinger.fingerID);
                }
            }
            if (e.type == SDL_EVENT_FINGER_CANCELED) {
                if (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0 ||
                    activeTouches.find(e.tfinger.fingerID) != activeTouches.end()) {
                    activeTouches.erase(e.tfinger.fingerID);
                }
            }
            const bool isKeyDownEvent =
#if defined(SDL_EVENT_KEY_DOWN)
                (e.type == SDL_EVENT_KEY_DOWN) ||
#endif
                (e.type == SDL_KEYDOWN);
            const bool isKeyPauseToggleEvent = isKeyDownEvent && e.key.repeat == 0 && !levelCompleteActive &&
                (e.key.key == SDLK_AC_BACK || e.key.key == SDL_GetKeyFromScancode(keybinds.pause, SDL_KMOD_NONE, false));
            if (isKeyDownEvent && e.key.repeat == 0) {
                if (e.key.key == SDLK_F11) {
#if !PLATFORMER_MOBILE
                    const bool nextFullscreen = !fullscreen;
                    if (applyFullscreen(nextFullscreen)) fullscreen = nextFullscreen;
#endif
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F12) {
                    showHitboxes = !showHitboxes;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F8) {
                    const bool next = !(showHitboxes && showPlayerHitbox && showDebugView);
                    showHitboxes = next;
                    showPlayerHitbox = next;
                    showDebugView = next;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F7) {
                    showDebugView = !showDebugView;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_p) {
                    showDemoPath = !showDemoPath;
                }
                if (e.key.key == SDLK_F6) {
                    showFpsCounter = !showFpsCounter;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F10) {
                    if (e.key.mod & SDL_KMOD_CTRL) {
                        if (debugFreeCamera.active || (!paused && !deathSequenceActive && !levelCompleteActive)) {
                            debugFreeCamera.toggle(previousCameraX, previousCameraY);
                            exclusionCamera.reset();
                        }
                    } else clampCamX = !clampCamX;
                }
                if (debugFreeCamera.active && e.key.key == SDLK_HOME) {
                    debugFreeCamera.x=player.x+player.w*0.5f-kGameplayViewW*0.5f;
                    debugFreeCamera.y=player.y+player.h*0.5f-kGameplayViewH*0.5f;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F5) {
                    stopDebugButtonEditing();
                    toggleDetailedDebugger();
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F4) {
                    detailedDebugSubmenu = (detailedDebugSubmenu + 1) % kDetailedDebugTabCount;
                    if (detailedDebugSubmenu != 0) stopDebugButtonEditing();
                }
                if (showDetailedDebugger &&
                    detailedDebugSubmenu == 0 &&
                    debugButtonEditField != DebugButtonEditField::None) {
                    if (e.key.key == SDLK_BACKSPACE || e.key.key == SDLK_DELETE) {
                        if (!debugButtonEditBuffer.empty()) {
                            debugButtonEditBuffer.pop_back();
                            applyDebugButtonEditBuffer();
                        }
                        continue;
                    }
                    if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER || e.key.key == SDLK_ESCAPE) {
                        applyDebugButtonEditBuffer();
                        stopDebugButtonEditing();
                        continue;
                    }
                }
                if (showDetailedDebugger && detailedDebugSubmenu == 1) {
                    if (e.key.key == SDLK_UP) detailedDebugObjectIndex--;
                    if (e.key.key == SDLK_DOWN) detailedDebugObjectIndex++;
                }
                if (showDetailedDebugger && detailedDebugSubmenu == 0) {
                    if (e.key.key == SDLK_u) detailedDebugButtonWorld = std::max(1, detailedDebugButtonWorld - 1);
                    if (e.key.key == SDLK_o) detailedDebugButtonWorld = std::min(99, detailedDebugButtonWorld + 1);
                    if (e.key.key == SDLK_j) detailedDebugButtonArea = std::max(1, detailedDebugButtonArea - 1);
                    if (e.key.key == SDLK_l) detailedDebugButtonArea = std::min(9, detailedDebugButtonArea + 1);
                    if (e.key.key == SDLK_EQUALS || e.key.key == SDLK_KP_PLUS) {
                        levelManager.setButtonAreaActiveForDebug(detailedDebugButtonWorld, detailedDebugButtonArea, true);
                    }
                    if (e.key.key == SDLK_MINUS || e.key.key == SDLK_KP_MINUS) {
                        levelManager.setButtonAreaActiveForDebug(detailedDebugButtonWorld, detailedDebugButtonArea, false);
                    }
                    if (e.key.key == SDLK_0 || e.key.key == SDLK_KP_0) {
                        levelManager.clearButtonAreasForDebug();
                    }
                }
                if (showDetailedDebugger && detailedDebugSubmenu == 4) {
                    if (e.key.key == SDLK_UP || e.key.key == SDLK_LEFT) detailedDebugTextureIndex--;
                    if (e.key.key == SDLK_DOWN || e.key.key == SDLK_RIGHT) detailedDebugTextureIndex++;
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F9) {
                    if (allowNextLevelProgression) {
                        std::string nextPath = levelManager.nextLevelPath();
                        (void)transitionToLevelPath(nextPath);
                    }
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F3) {
                    demoState.enabled = !demoState.enabled;
                    demoState.jumpCooldown = 0.0f;
                    demoState.jumpHoldTimer = 0.0f;
                    demoState.stuckTime = 0.0f;
                    demoState.lastX = player.x;
                    demoState.repathTimer = 0.0f;
                    demoState.waypointIndex = 0;
                    demoState.pathTiles.clear();
                    demoState.startTileSet = false;
                    SDL_Log("demo autoplay: %s", demoState.enabled ? "enabled" : "disabled");
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F2) {
                    if (replayRecorder.enabled) {
                        stopReplayRecording("user_toggle_off");
                        SDL_Log("replay recording: disabled");
                    } else {
                        startReplayRecording();
                        SDL_Log("replay recording: enabled (%s)", replayRecorder.path.c_str());
                    }
                }
                if (debugToolsEnabled() && e.key.key == SDLK_F1) {
                    if (replayPlayback.active) {
                        stopReplayPlayback();
                        SDL_Log("replay playback: disabled");
                    } else {
                        std::string replayPath;
                        {
                            std::ifstream latest((replayDirPath / "latest_replay.txt").string(), std::ios::binary);
                            if (latest.is_open()) std::getline(latest, replayPath);
                        }
                        if (!replayPath.empty()) {
                            std::string replayLevelPath;
                            if (loadReplayForPlayback(replayPath, replayLevelPath)) {
                                stopReplayRecording("playback_started");
                                if (!replayLevelPath.empty() && replayLevelPath != levelManager.levelPath()) {
                                    (void)transitionToLevelPath(replayLevelPath);
                                }
                                SDL_Log("replay playback: enabled (%s, frames=%d)",
                                        replayPath.c_str(), (int)replayPlayback.frames.size());
                            } else {
                                SDL_Log("replay playback: failed to load %s", replayPath.c_str());
                            }
                        } else {
                            SDL_Log("replay playback: latest replay path not found");
                        }
                    }
                }
                if (isKeyPauseToggleEvent) {
                    togglePauseMenu();
                }
                if (paused) {
                    auto direction=MenuFocus::fromEvent(e);
                    if(e.key.key==SDLK_a)direction=MenuFocus::Direction::Left;
                    if(e.key.key==SDLK_d)direction=MenuFocus::Direction::Right;
                    const std::array<SDL_Rect,4> controls{{pauseBtnContinue,pauseBtnRestart,pauseBtnExit,pauseBtnSettings}};
                    pauseSelection=MenuFocus::move(pauseSelection,controls,direction);
                    if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) {
                        handlePauseSelect(pauseSelection);
                    }
                }
            }
            if (!isKeyPauseToggleEvent && !levelCompleteActive && InputSystem::isPauseToggleEvent(e)) {
                togglePauseMenu();
                continue; // Start must not also activate Resume after opening Pause.
            }
            if (paused && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button==SDL_GAMEPAD_BUTTON_EAST) {closePauseMenu();continue;}
            if (paused && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const std::array<SDL_Rect,4> controls{{pauseBtnContinue,pauseBtnRestart,pauseBtnExit,pauseBtnSettings}};
                pauseSelection=MenuFocus::move(pauseSelection,controls,MenuFocus::fromEvent(e));
            }
            if (paused && InputSystem::isAcceptEvent(e)) {
                handlePauseSelect(pauseSelection);
            }
            const bool pauseButtonsInteractive = paused && !pauseMenuClosing && pauseMenuAnim >= 0.98f;
            if (pauseButtonsInteractive && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                int winW = 0, winH = 0, gx = 0, gy = 0;
                getWindowSizeInPixelsCompat(win, winW, winH);
                if (windowToGamePoint(e.button.x, e.button.y, winW, winH, kBaseScreenW, kBaseScreenH, gx, gy, 1.0f)) {
                    SDL_Point pt{gx, gy};
                    if (SDL_PointInRect(&pt, &pauseBtnContinue)) handlePauseSelect(0);
                    else if (SDL_PointInRect(&pt, &pauseBtnRestart)) handlePauseSelect(1);
                    else if (SDL_PointInRect(&pt, &pauseBtnExit)) handlePauseSelect(2);
                    else if (SDL_PointInRect(&pt, &pauseBtnSettings)) handlePauseSelect(3);
                }
            }
            if (pauseButtonsInteractive && e.type == SDL_EVENT_FINGER_DOWN &&
                (e.tfinger.windowID == mainWindowId || e.tfinger.windowID == 0)) {
                int winW = 0, winH = 0;
                getWindowSizeInPixelsCompat(win, winW, winH);
                int wx = (int)(e.tfinger.x * winW);
                int wy = (int)(e.tfinger.y * winH);
                int gx = 0, gy = 0;
                if (windowToGamePoint(wx, wy, winW, winH, kBaseScreenW, kBaseScreenH, gx, gy, 1.0f)) {
                    SDL_Point pt{gx, gy};
                    if (SDL_PointInRect(&pt, &pauseBtnContinue)) handlePauseSelect(0);
                    else if (SDL_PointInRect(&pt, &pauseBtnRestart)) handlePauseSelect(1);
                    else if (SDL_PointInRect(&pt, &pauseBtnExit)) handlePauseSelect(2);
                    else if (SDL_PointInRect(&pt, &pauseBtnSettings)) handlePauseSelect(3);
                }
            }
        }
        if (!levelRunning) continue;
        if (pauseSettingsRequested) {
            pauseSettingsRequested = false;
            auto settingsCtx = frontendCtx;
            settingsCtx.gameTarget = gameTarget;
            // Keep the last gameplay frame, not the already-dimmed pause UI.
            // A settings request may arrive before the first rendered pause frame.
            if (!pauseBackdrop.texture()) pauseBackdrop.capture(ren,worldTarget,UnifiedMenu::enabled()?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal,UnifiedMenu::enabled());
            settingsCtx.pausedGameplayBackdrop = &pauseBackdrop;
            settingsCtx.menuSession.reset();
            // Restoring while a live level is paused could overwrite restored slots.
            settingsCtx.localBackup = {};
            const auto result = runFrontendMenu(settingsCtx, true);
            if (result == FrontendAction::Quit) { running = false; continue; }
            saveClientSettings();
            applyAudioVolumes();
            showFpsCounter = defaultShowFpsCounter;
            showHitboxes = defaultShowHitboxes;
            showPlayerHitbox = defaultShowPlayerHitbox;
            showDebugView = defaultShowDebugView;
            hideUnknownObjectTypes = defaultHideUnknownObjectTypes;
            if (showDetailedDebugger != defaultShowDetailedDebugger) toggleDetailedDebugger();
            const Uint64 resumedTicks = SDL_GetTicksNS();
            lastTicksNs = lastPresentTicksNs = lastScoreFrameTicksNs = resumedTicks;
            lastTicks = lastPresentTicks = SDL_GetTicks(); nextPresentNs=resumedTicks;
            activeTouches.clear();
            SDL_FlushEvent(SDL_EVENT_KEY_DOWN);
            SDL_FlushEvent(SDL_EVENT_MOUSE_BUTTON_DOWN);
            SDL_FlushEvent(SDL_EVENT_FINGER_DOWN);
            continue;
        }
        if (updateLowPowerSuspendState()) {
            if (!running || !levelRunning) continue;
        }
        if (lowPowerSuspendActive) {
            SDL_Delay(250);
            continue;
        }
        {
            const Uint32 gcNow = SDL_GetTicks();
            if (gcNow >= nextGarbageCollectTicks) {
                const bool aggressiveGc = lowPowerModeEnabled || mainWindowMinimized || !mainWindowFocused || paused;
                CollectTextRendererGarbage(
                    aggressiveGc ? 3000u : 15000u,
                    aggressiveGc ? 96u : 256u
                );
                if (droppedCoins.capacity() > 256 && droppedCoins.size() < 64) {
                    std::vector<DroppedCoin>(droppedCoins.begin(), droppedCoins.end()).swap(droppedCoins);
                }
                if (solidHitboxes.capacity() > 8192 && solidHitboxes.empty()) std::vector<SDL_FRect>().swap(solidHitboxes);
                if (semiHitboxes.capacity() > 4096 && semiHitboxes.empty()) std::vector<SDL_FRect>().swap(semiHitboxes);
                if (waterHitboxes.capacity() > 4096 && waterHitboxes.empty()) std::vector<SDL_FRect>().swap(waterHitboxes);
                if (airDebugHitboxes.capacity() > 4096 && airDebugHitboxes.empty()) std::vector<SDL_FRect>().swap(airDebugHitboxes);
                nextGarbageCollectTicks = gcNow + (aggressiveGc ? 2000u : 5000u);
            }
        }
        computeTouchButtons();

        if(updateDue) {
        if (deathSequenceActive && !paused) {
            deathTimer += dt;
            deathFlight.advance(dtPrecise);
            player.anim = ANIM_DEATH;
            player.animTime = deathTimer;
            if (!deathLifeDeducted && deathTimer >= 0.12f) {
                if (livesSystemEnabled) {
                    livesCount = std::max(0, livesCount - 1);
                }
                deathLifeDeducted = true;
            }
            if (deathLifeDeducted && deathFlight.finished(kGameplayViewH, player.h)) {
                deathSequenceActive = false;
                deathTimer = 0.0f;
                if (hardmodeRun) {
                    clearCheckpoint();
                    scoreCount = 0;
                    levelManager.clearButtonAreasForDebug();
                    if(transitionToLevelPath(HardmodeLevelPath(1))) (void)saveGameToDisk();
                    continue;
                }
                if (!livesSystemEnabled || livesCount > 0) {
                    droppedCoins.clear();
                    reloadLevel(true, true);
                    continue;
                } else {
                    // Preserve the established out-of-lives outcome. Only its
                    // presentation changes; the popup cannot grant extra lives.
                    if (FeatureExperiments::enabled(FeatureExperiments::slimGameOver) && gameTarget &&
                        !ReadTextFile("assets/menus/gameover.menu").empty()) {
                        ModalBackdrop gameOverBackdrop;
                        gameOverBackdrop.capture(ren,gameTarget,ModalBackdrop::Profile::Modal,UnifiedMenu::enabled());
                        SlimMenuContext gameOver{};
                        gameOver.win=win; gameOver.ren=ren; gameOver.gameTarget=gameTarget;
                        gameOver.baseScreenW=kBaseScreenW; gameOver.baseScreenH=kBaseScreenH;
                        gameOver.running=&running;
                        gameOver.uiScalePercent=&uiScalePercent;
                        gameOver.uiEdgePadding=&uiEdgePadding;
                        gameOver.uiMenuPadding=&uiMenuPadding;
                        gameOver.pausedGameplayBackdrop=&gameOverBackdrop;
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
                        SDL_ShowCursor();
#endif
                        (void)RunSlimMenu(gameOver,"gameover");
                    }
                    returnToSelect = true;
                    levelRunning = false;
                    continue;
                }
            }
        }

            bool replayPlaybackDrivingThisFrame = false;
            if (replayPlayback.active && !paused && !deathSequenceActive && !levelCompleteActive) {
                if (replayPlayback.nextFrame < replayPlayback.frames.size()) {
                    const ReplayFrameSample& s = replayPlayback.frames[replayPlayback.nextFrame++];
                    player.x = s.x;
                    player.y = s.y;
                    player.vx = s.vx;
                    player.tilePushDirection = 0;
                    player.tile12BounceActive = false;
                    player.vy = s.vy;
                    player.w = s.w;
                    player.h = s.h;
                    player.onGround = s.onGround;
                    player.inWater = s.inWater;
                    player.hasShield = s.hasShield;
                    player.facing = s.facing;
                    player.freeMove = s.freeMove;
                    player.anim = s.anim;
                    player.animTime = s.animTime;
                    player.jumpHeld = s.jumpHeld;
                    player.jumpAscent = s.jumpAscent && player.vy < 0 && !player.onGround;
                    player.jumpHoldTime = s.jumpHoldTime;
                    player.jumpWasDown = s.jumpWasDown;
                    player.jumpBufferTime = s.jumpBufferTime;
                    player.slideTime = s.slideTime;
                    player.slideDirection = s.slideDirection;
                    player.slideWasDown = s.slideWasDown;
                    inputMove = s.inputMove;
                    inputDown = s.inputDown;
                    replayPlaybackDrivingThisFrame = true;
                } else {
                    stopReplayPlayback();
                }
            }

            if (!paused && !deathSequenceActive && !replayPlaybackDrivingThisFrame && !debugFreeCamera.active) {
            const float frameStartX = player.x;
            const float frameStartY = player.y;
            enum MovementReasonMask : unsigned int {
                MR_FAST_TRAVEL = 1u << 0,
                MR_NORMAL_MOVEMENT = 1u << 1,
                MR_WORLD_WRAP = 1u << 2,
                MR_SPRING = 1u << 3,
                MR_BUMPER = 1u << 4,
                MR_PLATFORM = 1u << 5,
            };
            unsigned int movementReasons = 0u;
            auto addMovementReason = [&](unsigned int reasonBit) {
                movementReasons |= reasonBit;
            };
            const float mapWrapW = (float)(map.w * map.tileSize);
            const float mapWrapH = (float)(map.h * map.tileSize);
            auto wrapCoordNear = [&](float value, float size, float anchor, float wrapSize, bool wrapEnabled) -> float {
                if (!wrapEnabled || wrapSize <= 0.0f) return value;
                float wrapped = value;
                const float centerOffset = size * 0.5f;
                while ((wrapped + centerOffset - anchor) < -wrapSize * 0.5f) wrapped += wrapSize;
                while ((wrapped + centerOffset - anchor) > wrapSize * 0.5f) wrapped -= wrapSize;
                return wrapped;
            };
            auto wrapDeltaNear = [&](float delta, float wrapSize, bool wrapEnabled) -> float {
                if (!wrapEnabled || wrapSize <= 0.0f) return delta;
                while (delta < -wrapSize * 0.5f) delta += wrapSize;
                while (delta > wrapSize * 0.5f) delta -= wrapSize;
                return delta;
            };
            auto overlapPlayerWithWrappedRect = [&](float rx, float ry, float rw, float rh, float& outRx, float& outRy) -> bool {
                const float playerCX = player.x + (float)player.w * 0.5f;
                const float playerCY = player.y + (float)player.h * 0.5f;
                outRx = wrapCoordNear(rx, rw, playerCX, mapWrapW, gameplayWrapX);
                outRy = wrapCoordNear(ry, rh, playerCY, mapWrapH, gameplayWrapY);
                const float px1 = player.x;
                const float px2 = player.x + (float)player.w;
                const float py1 = player.y;
                const float py2 = player.y + (float)player.h;
                return (px2 > outRx) && (px1 < outRx + rw) && (py2 > outRy) && (py1 < outRy + rh);
            };
            bool fastTravelReload = false;
            bool fastTravelTriggered = false;
            auto updateEndSignState = [&]() {
                if (!endSignState.present || levelCompleteActive) return;
                constexpr float kFrameTime = SignpostRendering::frameTime;
                if (endSignState.phase == EndSignPhase::Idle) return;
                const float animStepDt = std::clamp(dt, 0.0f, 0.05f);
                endSignState.frameTimer += animStepDt;
                while (endSignState.frameTimer >= kFrameTime) {
                    endSignState.frameTimer -= kFrameTime;
                    endSignState.previousVisualFrame = SignpostRendering::visualFrame(
                        endSignState.phase, endSignState.signFrame, endSignState.playerFrame);
                    if (endSignState.phase == EndSignPhase::SignForward) {
                        if (endSignState.signFrame < 15) {
                            endSignState.signFrame++;
                        } else {
                            endSignState.phase = EndSignPhase::SignBackward;
                        }
                    } else if (endSignState.phase == EndSignPhase::SignBackward) {
                        if (endSignState.signFrame > 9) {
                            endSignState.signFrame--;
                        } else {
                            endSignState.signLoopCount++;
                            if (endSignState.signLoopCount >= 3) {
                                endSignState.phase = EndSignPhase::PlayerForward;
                                endSignState.lockPlayerRight = true;
                            } else {
                                endSignState.phase = EndSignPhase::SignForward;
                            }
                        }
                    } else if (endSignState.phase == EndSignPhase::PlayerForward) {
                        if (endSignState.playerFrame < 7) {
                            endSignState.playerFrame++;
                        } else {
                            endSignState.phase = EndSignPhase::PlayerBackward;
                        }
                    } else if (endSignState.phase == EndSignPhase::PlayerBackward) {
                        if (endSignState.playerFrame > 1) {
                            endSignState.playerFrame--;
                        } else {
                            endSignState.playerLoopCount++;
                            if (endSignState.playerLoopCount >= 3) {
                                endSignState.phase = EndSignPhase::TriggerComplete;
                            } else {
                                endSignState.phase = EndSignPhase::PlayerForward;
                            }
                        }
                    } else if (endSignState.phase == EndSignPhase::TriggerComplete) {
                        endSignState.phase = EndSignPhase::Done;
                        startLevelCompleteSequence();
                    }
                }
            };
            updateEndSignState();
            auto ejectFromFastTravel = [&](int dirHint) {
                const bool startedInsideSolid = RectHitsSolid(map, player.x, player.y, player.w, player.h);
                float ex = 0.0f;
                if (dirHint == FT_LEFT) ex = -1.0f;
                else if (dirHint == FT_RIGHT) ex = 1.0f;
                const float horizontalRange = 28.0f;
                const float upwardRange = startedInsideSolid ? 96.0f : 30.0f;
                const float stepSize = 2.0f;
                const float startX = player.x;
                const float startY = player.y;

                auto sweepMoveNoClip = [&](float dx, float dy) {
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    const int steps = std::max(1, (int)std::ceil(dist / stepSize));
                    const float sx = dx / (float)steps;
                    const float sy = dy / (float)steps;
                    for (int i = 0; i < steps; ++i) {
                        const float nx = player.x + sx;
                        const float ny = player.y + sy;
                        if (RectHitsSolid(map, nx, ny, player.w, player.h)) break;
                        player.x = nx;
                        player.y = ny;
                    }
                };

                if (startedInsideSolid) {
                    bool foundEscape = false;
                    for (int up = 4; up <= (int)upwardRange && !foundEscape; up += 4) {
                        for (int side = 0; side <= (int)horizontalRange; side += 4) {
                            const float nxA = startX + (ex * side);
                            const float nyA = startY - (float)up;
                            if (!RectHitsSolid(map, nxA, nyA, player.w, player.h)) {
                                player.x = nxA;
                                player.y = nyA;
                                foundEscape = true;
                                break;
                            }
                            if (side == 0) continue;
                            const float nxB = startX - (ex * side);
                            const float nyB = startY - (float)up;
                            if (!RectHitsSolid(map, nxB, nyB, player.w, player.h)) {
                                player.x = nxB;
                                player.y = nyB;
                                foundEscape = true;
                                break;
                            }
                        }
                    }
                    if (!foundEscape) {
                        player.x = startX;
                        player.y = startY;
                    }
                } else {
                    // Keep ejection collision-safe when already in free space.
                    sweepMoveNoClip(ex * horizontalRange, 0.0f);
                    sweepMoveNoClip(0.0f, -upwardRange);
                }

                const float ejectSpeed = 620.0f;
                const float verticalDir = startedInsideSolid ? -1.0f : -0.55f;
                player.vx = ex * ejectSpeed;
                player.tilePushDirection = 0;
                player.tile12BounceActive = false;
                player.externalVerticalImpulse(verticalDir * ejectSpeed);
                player.onGround = false;
            };
            if (timeTravelTriggerCooldown <= 0.0f) {
                int overlapDir = -1;
                for (int objIndex : objectIndex.fastTravel) {
                    const int objId = objectIds[objIndex];
                    if (fastTravelCooldown > 0.0f) break;

                    const auto& obj = objects[objIndex];
                    const float ox = obj.x - 16.0f + kTriggerHitboxInset;
                    const float oy = obj.y - 16.0f + kTriggerHitboxInset;
                    const float ow = kTriggerHitboxSize;
                    const float oh = kTriggerHitboxSize;
                    float testOx = ox;
                    float testOy = oy;
                    const bool overlap = overlapPlayerWithWrappedRect(ox, oy, ow, oh, testOx, testOy);
                    if (!overlap) continue;

                    const int dir = fastTravelDirForObjectId(objId);
                    if (dir < 0) continue;
                    if (dir == FT_EXIT && fastTravelActiveDir < 0) continue;
                    const bool isHighestPriority = (objId == 61);
                    if (isHighestPriority) {
                        temp1TouchedThisFrame = true;
                        overlapDir = dir;
                        break;
                    }
                    if (overlapDir < 0) {
                        overlapDir = dir;
                    }
                }
                if (overlapDir >= 0) {
                    // No delay; velocity blending provides smooth transitions.
                    setFastTravelActiveDir(overlapDir, "set_overlap");
                }
                fastTravelOverlapWasActive = (overlapDir >= 0);
            }
            if (fastTravelActiveDir >= 0) {
                const float eps = 0.01f;
                const float mapW = (float)(map.w * map.tileSize);
                const float mapH = (float)(map.h * map.tileSize);
                const bool insideSolid = RectHitsSolid(map, player.x, player.y, player.w, player.h);
                const float oldX = player.x;
                const float oldY = player.y;
                bool positionChanged = false;
                const float fastTravelSpeed = 900.0f;
                const float fastTravelBlendSpeed = 21.0f;
                float targetVx = 0.0f;
                float targetVy = 0.0f;

                if (fastTravelActiveDir == FT_UP) {
                    targetVy = -fastTravelSpeed;
                } else if (fastTravelActiveDir == FT_DOWN) {
                    targetVy = fastTravelSpeed;
                } else if (fastTravelActiveDir == FT_LEFT) {
                    targetVx = -fastTravelSpeed;
                } else if (fastTravelActiveDir == FT_RIGHT) {
                    targetVx = fastTravelSpeed;
                } else if (fastTravelActiveDir == FT_EXIT && fastTravelCooldown <= 0.0f) {
                    // Keep fast travel active while embedded in solids.
                    if (!insideSolid) {
                        const int previousDir = fastTravelActiveDir;
                        ejectFromFastTravel(previousDir);
                        setFastTravelActiveDir(-1, "exit_mode");
                        fastTravelOverlapWasActive = false;
                        fastTravelBlendVx = 0.0f;
                        fastTravelBlendVy = 0.0f;
                        fastTravelCooldown = 0.2f;
                    }
                }

                // Frame-rate independent smoothing for consistent response.
                const float blendT = 1.0f - std::exp(-fastTravelBlendSpeed * std::max(0.0f, dt));
                fastTravelBlendVx += (targetVx - fastTravelBlendVx) * blendT;
                fastTravelBlendVy += (targetVy - fastTravelBlendVy) * blendT;

                if (fastTravelActiveDir != FT_EXIT) {
                    player.x += fastTravelBlendVx * dt;
                    player.y += fastTravelBlendVy * dt;
                    while (player.y + (float)player.h < 0.0f) player.y += mapH;
                    while (player.y >= mapH) player.y -= mapH;
                    while (player.x + (float)player.w < 0.0f) player.x += mapW;
                    while (player.x >= mapW) player.x -= mapW;
                }

                positionChanged = (std::fabs(player.x - oldX) > eps) || (std::fabs(player.y - oldY) > eps);
                if (positionChanged) addMovementReason(MR_FAST_TRAVEL);
                player.vx = fastTravelBlendVx;
                player.tilePushDirection = 0;
                player.tile12BounceActive = false;
                player.externalVerticalImpulse(fastTravelBlendVy);
                player.onGround = false;
                if (positionChanged || fastTravelReload) {
                    fastTravelTriggered = true;
                }
                if (positionChanged && showDebugView) {
                    SDL_Log("fastTravel move: dir=%d from=(%.2f, %.2f) to=(%.2f, %.2f) delta=(%.2f, %.2f)",
                            fastTravelActiveDir,
                            oldX, oldY,
                            player.x, player.y,
                            player.x - oldX, player.y - oldY);
                }
            }
            if (temp1TouchedThisFrame && fastTravelActiveDir >= 0 &&
                !RectHitsSolid(map, player.x, player.y, player.w, player.h)) {
                const int previousDir = fastTravelActiveDir;
                ejectFromFastTravel(previousDir);
                setFastTravelActiveDir(-1, "temp1_disable");
                fastTravelOverlapWasActive = false;
                fastTravelBlendVx = 0.0f;
                fastTravelBlendVy = 0.0f;
                fastTravelCooldown = std::max(fastTravelCooldown, 0.2f);
            }
            if (fastTravelReload) {
                droppedCoins.clear();
                reloadLevel();
                continue;
            }

            float touchMove = 0.0f;
            if (touchLeft) touchMove -= 1.0f;
            if (touchRight) touchMove += 1.0f;
            const bool demoControlsActive = demoState.enabled && !paused && !deathSequenceActive && !levelCompleteActive;
            bool demoDown = false;
            bool demoJump = false;
            if (demoControlsActive) {
                demoState.jumpCooldown = std::max(0.0f, demoState.jumpCooldown - dt);
                demoState.jumpHoldTimer = std::max(0.0f, demoState.jumpHoldTimer - dt);
                demoState.repathTimer = std::max(0.0f, demoState.repathTimer - dt);
                const float mapWidthPx = (float)(map.w * map.tileSize);
                const float edgePad = (float)map.tileSize * 1.5f;
                const int t = map.tileSize;
                const int playerTilesH = std::max(1, (player.h + t - 1) / t);
                if (player.x <= edgePad) demoState.dir = 1.0f;
                if (player.x + player.w >= mapWidthPx - edgePad) demoState.dir = -1.0f;

                auto passableTile = [&](int tx, int ty) -> bool {
                    if (tx < 0 || ty < 0 || tx >= map.w || ty >= map.h) return false;
                    return !map.getSolid(tx, ty) && !map.getSemiSolid(tx, ty);
                };
                auto standableTile = [&](int tx, int footTy) -> bool {
                    if (tx < 0 || tx >= map.w) return false;
                    if (footTy + 1 < 0 || footTy + 1 >= map.h) return false;
                    const int headTy = footTy - (playerTilesH - 1);
                    if (headTy < 0) return false;
                    for (int ty = headTy; ty <= footTy; ++ty) {
                        if (!passableTile(tx, ty)) return false;
                    }
                    return map.getSolid(tx, footTy + 1) || map.getSemiSolid(tx, footTy + 1);
                };
                auto findNearestStandable = [&](int cx, int cy, int radius) -> SDL_Point {
                    SDL_Point best{-1, -1};
                    int bestDist = 1e9;
                    for (int r = 0; r <= radius; ++r) {
                        for (int dy = -r; dy <= r; ++dy) {
                            for (int dx = -r; dx <= r; ++dx) {
                                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                                const int tx = cx + dx;
                                const int ty = cy + dy;
                                if (!standableTile(tx, ty)) continue;
                                const int dist = std::abs(dx) + std::abs(dy);
                                if (dist < bestDist) {
                                    bestDist = dist;
                                    best = SDL_Point{tx, ty};
                                }
                            }
                        }
                        if (best.x >= 0) break;
                    }
                    return best;
                };
                auto rebuildDemoPath = [&]() {
                    SDL_Log("demo.path: rebuild start");
                    if (!demoState.startTileSet) {
                        const int startTx = (int)std::floor((player.x + player.w * 0.5f) / (float)t);
                        const int startTy = (int)std::floor((player.y + player.h - 1.0f) / (float)t);
                        SDL_Point seeded = findNearestStandable(startTx, startTy, 24);
                        if (seeded.x >= 0) {
                            demoState.startTile = seeded;
                            demoState.startTileSet = true;
                        }
                    }
                    SDL_Point start = demoState.startTileSet ? demoState.startTile : SDL_Point{-1, -1};
                    if (start.x < 0 || !standableTile(start.x, start.y)) {
                        const int startTx = (int)std::floor((player.x + player.w * 0.5f) / (float)t);
                        const int startTy = (int)std::floor((player.y + player.h - 1.0f) / (float)t);
                        start = findNearestStandable(startTx, startTy, 24);
                        if (start.x >= 0) {
                            demoState.startTile = start;
                            demoState.startTileSet = true;
                        }
                    }
                    if (start.x < 0) {
                        SDL_Log("demo.path: rebuild failed (no valid start)");
                        demoState.pathTiles.clear();
                        demoState.waypointIndex = 0;
                        return;
                    }

                    SDL_Point target{-1, -1};
                    int bestTargetX = std::numeric_limits<int>::min();
                    for (const auto& obj : objects) {
                        if (obj.id != "67") continue;
                        const int ex = (int)std::floor(obj.x / (float)t);
                        const int ey = (int)std::floor((obj.y + 12.0f) / (float)t);
                        SDL_Point candidate = findNearestStandable(ex, ey, 10);
                        if (candidate.x < 0) continue;
                        if (candidate.x > bestTargetX) {
                            bestTargetX = candidate.x;
                            target = candidate;
                        }
                    }
                    if (target.x < 0) {
                        for (int x = map.w - 2; x >= 1 && target.x < 0; --x) {
                            for (int y = 1; y < map.h - 2; ++y) {
                                if (standableTile(x, y)) {
                                    target = SDL_Point{x, y};
                                    break;
                                }
                            }
                        }
                    }
                    if (target.x < 0) {
                        SDL_Log("demo.path: rebuild failed (no valid target)");
                        demoState.pathTiles.clear();
                        demoState.waypointIndex = 0;
                        return;
                    }
                    SDL_Log("demo.path: start=(%d,%d) target=(%d,%d)", start.x, start.y, target.x, target.y);
                    auto indexOf = [&](int tx, int ty) { return ty * map.w + tx; };
                    // Hazard-aware costs: steer the route away from bumpers/time-warp objects.
                    std::vector<int> tileRisk((size_t)map.w * (size_t)map.h, 0);
                    for (int objIndex = 0; objIndex < (int)objects.size(); ++objIndex) {
                        if (objIndex >= (int)objectIds.size()) continue;
                        const int objId = objectIds[objIndex];
                        if (objId < 0) continue;
                        const auto& obj = objects[objIndex];
                        int basePenalty = 0;
                        int radiusX = 0;
                        int radiusY = 0;
                        if (objId == 46) { // bumper
                            basePenalty = 26;
                            radiusX = 2;
                            radiusY = 1;
                        } else if (objId >= 57 && objId <= 61) { // fast-travel trigger
                            basePenalty = 16;
                            radiusX = 2;
                            radiusY = 2;
                        } else {
                            continue;
                        }
                        const int ox = (int)std::floor(obj.x / (float)t);
                        const int oy = (int)std::floor(obj.y / (float)t);
                        for (int dy = -radiusY; dy <= radiusY; ++dy) {
                            for (int dx = -radiusX; dx <= radiusX; ++dx) {
                                const int tx = ox + dx;
                                const int ty = oy + dy;
                                if (tx < 0 || ty < 0 || tx >= map.w || ty >= map.h) continue;
                                const int manhattan = std::abs(dx) + std::abs(dy);
                                const int risk = std::max(1, basePenalty - manhattan * 6);
                                tileRisk[indexOf(tx, ty)] = std::max(tileRisk[indexOf(tx, ty)], risk);
                            }
                        }
                    }

                    struct Node {
                        int g = std::numeric_limits<int>::max();
                        int f = std::numeric_limits<int>::max();
                        int parent = -1;
                        bool closed = false;
                    };
                    int foundIdx = -1;
                    int expanded = 0;
                    int guard = 0;
                    int usedAttempt = -1;
                    const int attemptCount = 3;
                    for (int attempt = 0; attempt < attemptCount && foundIdx < 0; ++attempt) {
                        const int heuristicXWeight = (attempt == 0) ? 3 : ((attempt == 1) ? 2 : 1);
                        const int forwardCost = (attempt == 0) ? 6 : ((attempt == 1) ? 8 : 10);
                        const int backCost = (attempt == 0) ? 14 : ((attempt == 1) ? 11 : 9);
                        const int downMax = (attempt == 0) ? 3 : ((attempt == 1) ? 4 : 5);
                        const int jumpMax = (attempt == 0) ? 3 : ((attempt == 1) ? 4 : 5);
                        const int jumpForwardBase = (attempt == 0) ? 20 : ((attempt == 1) ? 17 : 14);
                        const int jumpBackBase = (attempt == 0) ? 36 : ((attempt == 1) ? 26 : 20);
                        const int guardLimit = (attempt == 0) ? 30000 : 60000;
                        const float runMul = (attempt == 0) ? 0.78f : ((attempt == 1) ? 0.92f : 1.0f);
                        SDL_Log("demo.path: attempt %d (hX=%d jumpMax=%d downMax=%d)", attempt, heuristicXWeight, jumpMax, downMax);

                        const int total = map.w * map.h;
                        std::vector<Node> nodes(total);
                        std::vector<int> open;
                        open.reserve(4096);
                        auto heuristic = [&](int tx, int ty) {
                            return std::abs(tx - target.x) * heuristicXWeight + std::abs(ty - target.y);
                        };
                        auto simulateJumpReachable = [&](int fromX, int fromY, int toX, int toY) -> bool {
                        const float tile = (float)t;
                        const float startFootX = (fromX + 0.5f) * tile;
                        const float startFootY = (fromY + 1.0f) * tile;
                        const float targetFootX = (toX + 0.5f) * tile;
                        const float targetFootY = (toY + 1.0f) * tile;
                        const float dir = (targetFootX >= startFootX) ? 1.0f : -1.0f;
                        const float runSpeed = std::max(220.0f, activeMovement.maxSpeedGround * runMul);
                        float px = startFootX - (float)player.w * 0.5f;
                        float py = startFootY - (float)player.h;
                        float vx = dir * runSpeed;
                        float vy = -activeMovement.jumpSpeed;
                        const float g = activeMovement.gravityGround;
                        const float dtSim = 1.0f / 90.0f;
                        const float maxSimT = 1.35f;

                        auto rectHitsSolidOnly = [&](float x, float y, int w, int h) -> bool {
                            int left = (int)std::floor(x / tile);
                            int right = (int)std::floor((x + w - 1) / tile);
                            int top = (int)std::floor(y / tile);
                            int bottom = (int)std::floor((y + h - 1) / tile);
                            for (int ty = top; ty <= bottom; ++ty) {
                                for (int tx = left; tx <= right; ++tx) {
                                    if (tx < 0 || ty < 0 || tx >= map.w || ty >= map.h) return true;
                                    if (map.getSolid(tx, ty)) return true;
                                }
                            }
                            return false;
                        };

                        for (float simT = 0.0f; simT <= maxSimT; simT += dtSim) {
                            float nx = px + vx * dtSim;
                            float ny = py + vy * dtSim;
                            vy += g * dtSim;

                            if (!rectHitsSolidOnly(nx, py, player.w, player.h)) px = nx;
                            else vx = 0.0f;
                            if (!rectHitsSolidOnly(px, ny, player.w, player.h)) py = ny;
                            else {
                                if (vy > 0.0f) {
                                    const float footY = py + (float)player.h;
                                    const float dX = (px + player.w * 0.5f) - targetFootX;
                                    const float dY = footY - targetFootY;
                                    if (std::fabs(dX) <= tile * 0.70f && std::fabs(dY) <= tile * 0.60f &&
                                        standableTile(toX, toY)) {
                                        return true;
                                    }
                                }
                                break;
                            }

                            if (vy > 0.0f) {
                                const float footY = py + (float)player.h;
                                const float dX = (px + player.w * 0.5f) - targetFootX;
                                const float dY = footY - targetFootY;
                                if (std::fabs(dX) <= tile * 0.65f && std::fabs(dY) <= tile * 0.55f &&
                                    standableTile(toX, toY)) {
                                    return true;
                                }
                            }
                        }
                        return false;
                        };
                        auto tryRelax = [&](int fromIdx, int nx, int ny, int stepCost) {
                        if (nx < 0 || ny < 0 || nx >= map.w || ny >= map.h) return;
                        if (!standableTile(nx, ny)) return;
                        const int ni = indexOf(nx, ny);
                        if (nodes[ni].closed) return;
                        const int ng = nodes[fromIdx].g + stepCost + tileRisk[ni];
                        if (ng >= nodes[ni].g) return;
                        nodes[ni].g = ng;
                        nodes[ni].f = ng + heuristic(nx, ny);
                        nodes[ni].parent = fromIdx;
                        open.push_back(ni);
                        };

                        const int startIdx = indexOf(start.x, start.y);
                        nodes[startIdx].g = 0;
                        nodes[startIdx].f = heuristic(start.x, start.y);
                        open.push_back(startIdx);
                        int expandedAttempt = 0;
                        int guardAttempt = 0;
                        while (!open.empty() && guardAttempt++ < guardLimit) {
                        int bestOpenPos = 0;
                        int bestNode = open[0];
                        for (int i = 1; i < (int)open.size(); ++i) {
                            if (nodes[open[i]].f < nodes[bestNode].f) {
                                bestOpenPos = i;
                                bestNode = open[i];
                            }
                        }
                        open[bestOpenPos] = open.back();
                        open.pop_back();
                        if (nodes[bestNode].closed) continue;
                        nodes[bestNode].closed = true;
                        expandedAttempt++;
                        const int cx = bestNode % map.w;
                        const int cy = bestNode / map.w;
                        if (cx == target.x && cy == target.y) {
                            foundIdx = bestNode;
                            expanded = expandedAttempt;
                            guard = guardAttempt;
                            usedAttempt = attempt;
                            break;
                        }

                        tryRelax(bestNode, cx + 1, cy, forwardCost);
                        tryRelax(bestNode, cx - 1, cy, backCost);
                        // Prefer longer stable strides when ground permits.
                        tryRelax(bestNode, cx + 2, cy, forwardCost + 4);
                        tryRelax(bestNode, cx - 2, cy, backCost + 6);
                        // Allow straight drops when directly above a safe standable tile.
                        for (int dy = 1; dy <= downMax + 1; ++dy) {
                            tryRelax(bestNode, cx, cy + dy, 10 + dy * 3);
                        }
                        for (int dy = 1; dy <= downMax; ++dy) {
                            // Descents are allowed but carry slight risk cost.
                            tryRelax(bestNode, cx + 1, cy + dy, forwardCost + 4 + dy * 3);
                            tryRelax(bestNode, cx - 1, cy + dy, backCost + 8 + dy * 4);
                            tryRelax(bestNode, cx + 2, cy + dy, forwardCost + 7 + dy * 4);
                            tryRelax(bestNode, cx - 2, cy + dy, backCost + 11 + dy * 5);
                        }
                        for (int jx = 1; jx <= jumpMax; ++jx) {
                            for (int jy = 1; jy <= jumpMax; ++jy) {
                                int nx = cx + jx;
                                int ny = cy - jy;
                                if (simulateJumpReachable(cx, cy, nx, ny)) tryRelax(bestNode, nx, ny, jumpForwardBase + jx * 2 + jy * 4);
                                nx = cx - jx;
                                if (simulateJumpReachable(cx, cy, nx, ny)) tryRelax(bestNode, nx, ny, jumpBackBase + jx * 4 + jy * 6);
                            }
                        }
                    }
                        if (foundIdx < 0) {
                            SDL_Log("demo.path: attempt %d failed (expanded=%d guard=%d)", attempt, expandedAttempt, guardAttempt);
                        } else {
                            // Reconstruct using nodes from successful attempt.
                            demoState.pathTiles.clear();
                            demoState.waypointIndex = 0;
                            std::vector<SDL_Point> reversePath;
                            for (int at = foundIdx; at >= 0; at = nodes[at].parent) {
                                reversePath.push_back(SDL_Point{at % map.w, at / map.w});
                                if (at == startIdx) break;
                            }
                            for (int i = (int)reversePath.size() - 1; i >= 0; --i) {
                                demoState.pathTiles.push_back(reversePath[(size_t)i]);
                            }
                        }
                    }

                    if (foundIdx < 0) {
                        SDL_Log("demo.path: rebuild failed (unreachable target, expanded=%d, guard=%d)", expanded, guard);
                        demoState.pathTiles.clear();
                        demoState.waypointIndex = 0;
                        return;
                    }
                    if (demoState.pathTiles.size() >= 3) {
                        std::vector<SDL_Point> smoothed;
                        smoothed.reserve(demoState.pathTiles.size());
                        smoothed.push_back(demoState.pathTiles.front());
                        for (size_t i = 1; i + 1 < demoState.pathTiles.size(); ++i) {
                            const SDL_Point& a = smoothed.back();
                            const SDL_Point& b = demoState.pathTiles[i];
                            const SDL_Point& c = demoState.pathTiles[i + 1];
                            const int abx = b.x - a.x;
                            const int aby = b.y - a.y;
                            const int bcx = c.x - b.x;
                            const int bcy = c.y - b.y;
                            const bool sameDirection = (abx == bcx) && (aby == bcy);
                            if (!sameDirection) smoothed.push_back(b);
                        }
                        smoothed.push_back(demoState.pathTiles.back());
                        demoState.pathTiles.swap(smoothed);
                    }
                    SDL_Log("demo.path: rebuild ok (attempt=%d expanded=%d, guard=%d, path_len=%d)", usedAttempt, expanded, guard, (int)demoState.pathTiles.size());
                };

                if (demoState.repathTimer <= 0.0f || demoState.pathTiles.empty() || demoState.waypointIndex >= demoState.pathTiles.size()) {
                    rebuildDemoPath();
                    demoState.repathTimer = 0.85f;
                }

                const float probeNearX = (demoState.dir > 0.0f) ? (player.x + player.w + 6.0f) : (player.x - 6.0f);
                const float probeFarX = (demoState.dir > 0.0f) ? (player.x + player.w + t * 1.3f) : (player.x - t * 1.3f);
                const int txNear = (int)std::floor(probeNearX / (float)t);
                const int txFar = (int)std::floor(probeFarX / (float)t);
                const int topTy = (int)std::floor((player.y + 2.0f) / (float)t);
                const int footTy = (int)std::floor((player.y + player.h + 1.0f) / (float)t);
                bool wallAhead = false;
                for (int ty = topTy; ty <= footTy - 1; ++ty) {
                    if (map.getSolid(txNear, ty) || map.getSolid(txFar, ty)) {
                        wallAhead = true;
                        break;
                    }
                }
                auto hasGroundAt = [&](int tx, int ty) -> bool {
                    if (tx < 0 || ty < 0 || tx >= map.w || ty >= map.h) return false;
                    return map.getSolid(tx, ty) || map.getSemiSolid(tx, ty);
                };
                auto holeDepthAt = [&](int tx, int startTy, int maxDepth) -> int {
                    for (int d = 0; d <= maxDepth; ++d) {
                        const int ty = startTy + d;
                        if (ty >= map.h) return maxDepth + 1;
                        if (hasGroundAt(tx, ty)) return d;
                    }
                    return maxDepth + 1;
                };
                const int txFar2 = (int)std::floor(((demoState.dir > 0.0f) ? (player.x + player.w + t * 2.1f) : (player.x - t * 2.1f)) / (float)t);
                const int txFar3 = (int)std::floor(((demoState.dir > 0.0f) ? (player.x + player.w + t * 2.8f) : (player.x - t * 2.8f)) / (float)t);
                const int probeCols[4] = {txNear, txFar, txFar2, txFar3};
                int longestGapRun = 0;
                int gapRun = 0;
                int minLandingDepth = 9999;
                for (int i = 0; i < 4; ++i) {
                    const int depth = holeDepthAt(probeCols[i], footTy, 6);
                    if (depth == 0) {
                        gapRun = 0;
                    } else {
                        gapRun++;
                        longestGapRun = std::max(longestGapRun, gapRun);
                    }
                    minLandingDepth = std::min(minLandingDepth, depth);
                }
                const bool gapAhead = (longestGapRun >= 2) || (minLandingDepth >= 3);
                // Consider landing "safe" when one of the forward probes can be reached
                // with at most a short drop.
                const bool safeLandingAhead =
                    (holeDepthAt(txFar, footTy, 6) <= 2) ||
                    (holeDepthAt(txFar2, footTy, 6) <= 2) ||
                    (holeDepthAt(txFar3, footTy, 6) <= 2);

                if (!demoState.pathTiles.empty() && demoState.waypointIndex < demoState.pathTiles.size()) {
                    // Track progress on a fixed start->finish path by snapping to nearest upcoming node.
                    const float playerCenterX = player.x + player.w * 0.5f;
                    const float playerCenterY = player.y + player.h * 0.5f;
                    const size_t prevWaypointIndex = demoState.waypointIndex;
                    size_t nearestIdx = demoState.waypointIndex;
                    float nearestD2 = std::numeric_limits<float>::max();
                    const size_t lookEnd = std::min(demoState.pathTiles.size(), demoState.waypointIndex + 28);
                    for (size_t i = demoState.waypointIndex; i < lookEnd; ++i) {
                        const SDL_Point p = demoState.pathTiles[i];
                        const float px = (p.x + 0.5f) * (float)t;
                        const float py = (p.y + 0.5f) * (float)t;
                        const float dx = px - playerCenterX;
                        const float dy = py - playerCenterY;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 < nearestD2) {
                            nearestD2 = d2;
                            nearestIdx = i;
                        }
                    }
                    demoState.waypointIndex = nearestIdx;
                    if (demoState.waypointIndex != prevWaypointIndex) {
                        SDL_Log("demo.path: waypoint %d -> %d", (int)prevWaypointIndex, (int)demoState.waypointIndex);
                    }
                }
                if (!demoState.pathTiles.empty() && demoState.waypointIndex < demoState.pathTiles.size()) {
                    while (demoState.waypointIndex < demoState.pathTiles.size() &&
                           !standableTile(demoState.pathTiles[demoState.waypointIndex].x,
                                          demoState.pathTiles[demoState.waypointIndex].y)) {
                        demoState.waypointIndex++;
                    }
                    if (demoState.waypointIndex >= demoState.pathTiles.size()) {
                        demoState.repathTimer = 0.0f;
                    }
                }
                if (!demoState.pathTiles.empty() && demoState.waypointIndex < demoState.pathTiles.size()) {
                    const SDL_Point wp = demoState.pathTiles[demoState.waypointIndex];
                    const float waypointX = (wp.x + 0.5f) * (float)t;
                    const float waypointY = (wp.y + 0.5f) * (float)t;
                    const float playerCenterX = player.x + player.w * 0.5f;
                    const float playerCenterY = player.y + player.h * 0.5f;
                    const float dxWp = waypointX - playerCenterX;
                    const float dyWp = waypointY - playerCenterY;
                    if (std::fabs(dxWp) < 8.0f && std::fabs(dyWp) < (float)t * 0.55f) {
                        if (demoState.waypointIndex + 1 < demoState.pathTiles.size()) {
                            demoState.waypointIndex++;
                        }
                    }
                    const float steer = (dxWp > 4.0f) ? 1.0f : ((dxWp < -10.0f) ? -1.0f : 1.0f);
                    demoState.dir = steer;
                    touchMove = steer;
                    if (player.onGround && demoState.jumpCooldown <= 0.0f && dyWp < -10.0f) {
                        demoState.jumpCooldown = 0.18f;
                        demoState.jumpHoldTimer = 0.11f;
                    }
                }

                bool bumperAhead = false;
                bool springAhead = false;
                bool fastTravelAhead = false;
                int fastTravelAheadId = -1;
                float nearestFastTravelDist = std::numeric_limits<float>::max();
                float nearestFastTravelCenterX = 0.0f;
                float nearestSpringDist = std::numeric_limits<float>::max();
                float nearestSpringCenterX = 0.0f;
                const float playerCenterX = player.x + player.w * 0.5f;
                const float playerCenterY = player.y + player.h * 0.5f;
                for (int objIndex = 0; objIndex < (int)objects.size(); ++objIndex) {
                    if (objIndex >= (int)objectIds.size()) continue;
                    const int objId = objectIds[objIndex];
                    if (objId < 0) continue;
                    const auto& obj = objects[objIndex];
                    const float objCenterX = obj.x;
                    const float objCenterY = obj.y;
                    const float dx = wrapDeltaNear(objCenterX - playerCenterX, mapWrapW, gameplayWrapX);
                    const float dy = wrapDeltaNear(objCenterY - playerCenterY, mapWrapH, gameplayWrapY);
                    const float aheadDist = dx * ((demoState.dir > 0.0f) ? 1.0f : -1.0f);
                    if (objId == 46) {
                        if (aheadDist >= -8.0f && aheadDist <= (float)t * 3.0f && std::fabs(dy) <= (float)t * 1.5f) {
                            bumperAhead = true;
                        }
                        continue;
                    }
                    if (objId == 31) {
                        if (aheadDist >= -10.0f && aheadDist <= (float)t * 4.0f && std::fabs(dy) <= (float)t * 1.8f) {
                            if (aheadDist < nearestSpringDist) {
                                nearestSpringDist = aheadDist;
                                nearestSpringCenterX = objCenterX;
                                springAhead = true;
                            }
                        }
                        continue;
                    }
                    if (objId < 57 || objId > 61) continue;
                    if (aheadDist < -20.0f || aheadDist > (float)t * 7.0f) continue;
                    if (std::fabs(dy) > (float)t * 2.5f) continue;
                    if (aheadDist < nearestFastTravelDist) {
                        nearestFastTravelDist = aheadDist;
                        nearestFastTravelCenterX = objCenterX;
                        fastTravelAheadId = objId;
                        fastTravelAhead = true;
                    }
                }

                bool shouldJump = false;
                if (player.onGround && demoState.jumpCooldown <= 0.0f) {
                    shouldJump = wallAhead || (gapAhead && safeLandingAhead) || bumperAhead;
                }

                if (springAhead) {
                    // Line up with spring and let spring impulse handle the vertical movement.
                    const float springDeltaX = wrapDeltaNear(nearestSpringCenterX - playerCenterX, mapWrapW, gameplayWrapX);
                    if (std::fabs(springDeltaX) > 4.0f) {
                        touchMove = (springDeltaX > 0.0f) ? 1.0f : -1.0f;
                        demoState.dir = touchMove;
                    }
                    if (nearestSpringDist <= (float)t * 1.6f) {
                        shouldJump = false;
                        demoState.jumpHoldTimer = 0.0f;
                    }
                    // If terrain demands vertical gain and a spring is nearby, trust spring pathing.
                    if (wallAhead || gapAhead) {
                        shouldJump = false;
                    }
                }

                if (fastTravelAhead) {
                    touchMove = demoState.dir;
                    const float targetXDelta = wrapDeltaNear(nearestFastTravelCenterX - playerCenterX, mapWrapW, gameplayWrapX);
                    if (std::fabs(targetXDelta) > 6.0f) {
                        touchMove = (targetXDelta > 0.0f) ? 1.0f : -1.0f;
                        demoState.dir = touchMove;
                    }
                    if (fastTravelAheadId == 58) {
                        demoDown = true;
                    }
                    if (fastTravelAheadId == 57 || fastTravelAheadId == 61) {
                        shouldJump = false;
                    }
                    // Safety: avoid entering nearby fast-travel if already close to route end-sign zone.
                    if (endSignState.present &&
                        std::fabs(wrapDeltaNear(endSignState.objectX - playerCenterX, mapWrapW, gameplayWrapX)) < (float)t * 10.0f) {
                        fastTravelAhead = false;
                        demoDown = false;
                        touchMove = demoState.dir;
                    }
                }

                if (bumperAhead && !wallAhead && player.onGround) {
                    // Prefer avoiding bumper collisions when there is space to sidestep/back off.
                    shouldJump = false;
                    if (!gapAhead) touchMove = -demoState.dir;
                }

                if (shouldJump) {
                    demoState.jumpCooldown = bumperAhead ? 0.14f : 0.22f;
                    demoState.jumpHoldTimer = bumperAhead ? 0.14f : 0.10f;
                }
                demoJump = (demoState.jumpHoldTimer > 0.0f);
                const float dx = player.x - demoState.lastX;
                if (std::fabs(dx) < 2.0f) demoState.stuckTime += dt;
                else demoState.stuckTime = 0.0f;
                if (player.onGround && demoState.stuckTime > 0.9f) {
                    demoState.dir = -demoState.dir;
                    demoState.stuckTime = 0.0f;
                    demoState.jumpCooldown = 0.0f;
                    demoState.jumpHoldTimer = 0.12f;
                    demoJump = true;
                }
                demoState.lastX = player.x;
                if (!fastTravelAhead) {
                    touchMove = demoState.dir;
                } else {
                    touchMove = std::clamp(touchMove, -1.0f, 1.0f);
                }
                touchDown = demoDown;
                touchJump = demoJump;
            }
            const bool forceRightMovement = endSignState.lockPlayerRight;
            float gamepadMove = forceRightMovement ? 1.0f : input.gameplayMoveX();
            bool gamepadDown = forceRightMovement ? false : input.gameplayDownHeld();
            bool gamepadJump = forceRightMovement ? false : input.gameplayJumpHeld();
            bool gamepadFreeMove = input.freeMoveHeld();
            const bool fastTravelEnabled = fastTravelTriggered;
            if (playerSpawnLockFrames > 0) {
                playerSpawnLockFrames--;
                player.x = playerSpawnLockX;
                player.y = playerSpawnLockY;
                player.vx = 0.0f;
                player.externalVerticalImpulse(0.0f);
                player.tilePushDirection = 0;
                player.tile12BounceActive = false;
                player.jumpHeld = false;
                player.jumpWasDown = false;
                player.jumpHoldTime = 0.0f;
                player.jumpBufferTime = 0.0f;
                touchMove = 0.0f;
                touchDown = false;
                touchJump = false;
                inputMove = 0.0f;
                inputDown = false;
                gamepadMove = 0.0f;
                gamepadDown = false;
                gamepadJump = false;
                gamepadFreeMove = false;
            }
            if (forceRightMovement) {
                touchMove = 1.0f;
                touchDown = false;
                touchJump = false;
                inputMove = 1.0f;
                inputDown = false;
            }
            if (!levelCompleteActive) {
                blockObstacles.clear();
                for (int i : objectIndex.platforms) {
                    blockObstacles.push_back({objects[i].x-map.tileSize*0.5f, objects[i].y-map.tileSize*0.5f,
                            static_cast<float>(map.tileSize), static_cast<float>(map.tileSize)});
                }
                const bool crushed = CyclingBlock::advance(cyclingBlocks, dtPrecise, map, player,
                    [&](int index, unsigned short id) { levelManager.setTileAt(map,index,id); },
                    [&](const SDL_FRect& body) {
                        if (RectHitsSolid(map,body.x,body.y,player.w,player.h)) return true;
                        for (auto rect : blockObstacles) {
                            rect=CyclingBlock::nearPlayer(rect,player,gameplayWrapX ? mapWrapW : 0,gameplayWrapY ? mapWrapH : 0);
                            if (CyclingBlock::overlap(body,rect)) return true;
                        }
                        return false;
                    }, blockObstacles, gameplayWrapX ? mapWrapW : 0, gameplayWrapY ? mapWrapH : 0);
                if (crushed) { beginDeathSequence(); continue; }
            }
            PlayerUpdateResult upd = PlayerUpdateResult::RenderOnly;
            int platformRider = -1;
            bool platformContact = false;
            if (!fastTravelEnabled && !player.freeMove && playerSpawnLockFrames <= 0) {
                for (int index : objectIndex.platforms) {
                    const auto bounds = MovingPlatform::nearPlayer(objects[index].x, objects[index].y, (float)map.tileSize,
                        player, gameplayWrapX ? mapWrapW : 0, gameplayWrapY ? mapWrapH : 0);
                    if (MovingPlatform::touching(player, bounds)) platformContact = true;
                    if (platformRider < 0 && MovingPlatform::standingOn(player, bounds)) platformRider = index;
                }
            }
            if (!objectIndex.platforms.empty()) {
                MovingPlatform::synchronizeIndexed(movingPlatformStates, objectIndex.platforms, platformContact);
                MovingPlatform::advanceObjectsIndexed(objects, movingPlatformStates, objectIds, objectIndex.platforms,
                    platformDeltas, platformCarried, dt, (float)map.tileSize, gameplayWrapX ? mapWrapW : 0, gameplayWrapY ? mapWrapH : 0);
                if (platformRider >= 0) {
                    const auto delta = platformDeltas[platformRider];
                    MovingPlatform::carry(player, map, delta);
                    const auto bounds = MovingPlatform::nearPlayer(objects[platformRider].x, objects[platformRider].y, (float)map.tileSize,
                        player, gameplayWrapX ? mapWrapW : 0, gameplayWrapY ? mapWrapH : 0);
                    player.onGround = MovingPlatform::standingOn(player, bounds);
                    if (delta.x != 0 || delta.y != 0) addMovementReason(MR_PLATFORM);
                }
            }
            const float beforeNormalX = player.x;
            const float beforeNormalY = player.y;
            const float beforeNormalVy = player.vy;
                if (!fastTravelEnabled) {
                    platformSolids.clear();
                    for (int index : objectIndex.platforms) {
                        platformSolids.push_back(MovingPlatform::nearPlayer(objects[index].x, objects[index].y,
                            (float)map.tileSize, player, gameplayWrapX ? mapWrapW : 0, gameplayWrapY ? mapWrapH : 0));
                    }
                    upd = UpdatePlayerMovement(
                        player, map, dt, activeMovement,
                        touchMove, touchDown, touchJump,
                        gamepadMove, gamepadDown, gamepadJump, gamepadFreeMove,
                        effectiveDebugModeEnabled(),
                        keybinds,
                        inputMove, inputDown, &platformSolids,
                        [&](const SDL_FRect& contact) {
                            if (levelManager.openCoinBoxesInRect(map, contact, objects, player,
                                gameplayWrapX, gameplayWrapY) > 0) audio.playCoinSfx();
                        }
                    );
                    if (player.tile12BounceActive && player.vy < 0 && beforeNormalVy >= 0)
                        SoundEvents::emit(SoundEvents::Event::Bounce);
                    if (upd == PlayerUpdateResult::Normal && !player.freeMove) {
                        bool touchedPlatform = false;
                        for (const auto& bounds : platformSolids) {
                            if (!MovingPlatform::touching(player, bounds)) continue;
                            touchedPlatform = true;
                            if (MovingPlatform::touchingTop(player, bounds) && beforeNormalY + player.h <= bounds.y + 1.5f)
                                MovingPlatform::settleRider(player, map, bounds);
                        }
                        if (touchedPlatform) {
                            MovingPlatform::synchronizeIndexed(movingPlatformStates, objectIndex.platforms, true);
                            addMovementReason(MR_PLATFORM);
                        }
                    }
                    if (std::fabs(player.x - beforeNormalX) > 0.01f || std::fabs(player.y - beforeNormalY) > 0.01f) {
                        addMovementReason(MR_NORMAL_MOVEMENT);
                    }
            } else {
                // Fast-travel mode disables normal movement/physics.
                inputMove = 0.0f;
                inputDown = false;
            }
            if (waterEffectsEnabled) {
                waterEffects.update(dt);
                emitWaterInteraction({player.x, player.y, (float)player.w, (float)player.h}, playerWaterState, dt);
                for (int index : objectIndex.water) {
                    emitWaterInteraction({objects[index].x - 16.0f, objects[index].y - 16.0f, 32.0f, 32.0f},
                        objectWaterStates[index], dt);
                }
                for (auto& coin : droppedCoins) {
                    emitWaterInteraction({coin.x - 8.0f, coin.y - 8.0f, 16.0f, 16.0f}, coin.waterState, dt);
                }
            } else {
                waterParticles.clear();
                playerWaterState = {};
                std::fill(objectWaterStates.begin(), objectWaterStates.end(), WaterVisuals::InteractionState{});
                for (auto& coin : droppedCoins) coin.waterState = {};
            }

            splashPlatforms.clear();
            if (!waterParticles.empty()) {
                for (int index : objectIndex.platforms) {
                    splashPlatforms.push_back({objects[index].x - map.tileSize * 0.5f,
                        objects[index].y - map.tileSize * 0.5f, (float)map.tileSize, (float)map.tileSize});
                }
            }
            for (auto it = waterParticles.begin(); it != waterParticles.end();) {
                it->life -= dt;
                if (it->life <= 0.0f) {
                    it = waterParticles.erase(it);
                    continue;
                }
                if (it->splash) {
                    const float t = std::clamp(it->life / it->maxLife, 0.0f, 1.0f);
                    const float size = std::max(1.0f, it->size * (0.7f + 0.7f * (1.0f - t)));
                    if (!WaterVisuals::moveSplash(map, it->x, it->y, it->vx * dt, it->vy * dt,
                        size, gameplayWrapX, gameplayWrapY, splashPlatforms)) {
                        it = waterParticles.erase(it);
                        continue;
                    }
                    it->vy += 190.0f * dt;
                    it->vx *= std::max(0.0f, 1.0f - 2.4f * dt);
                } else {
                    const float previousY = it->y;
                    if (!WaterVisuals::moveSplash(map, it->x, it->y, it->vx * dt, it->vy * dt,
                        it->size, gameplayWrapX, gameplayWrapY, splashPlatforms)) {
                        it = waterParticles.erase(it);
                        continue;
                    }
                    if (!WaterVisuals::wet(map, (int)std::floor(it->x / map.tileSize),
                        (int)std::floor(it->y / map.tileSize), gameplayWrapX, gameplayWrapY)) {
                        float surfaceY = it->y;
                        if (WaterVisuals::nearbySurface(map, it->x, it->y, previousY,
                            gameplayWrapX, gameplayWrapY, surfaceY)) waterEffects.splash(it->x, surfaceY, 30.0f);
                        it = waterParticles.erase(it);
                        continue;
                    }
                    it->vy -= 5.0f * dt;
                    it->x += std::sin((it->maxLife - it->life) * 9.0f + it->size) * 4.0f * dt;
                }
                ++it;
            }

            replayInput.touchMove = touchMove;
            replayInput.touchDown = touchDown;
            replayInput.touchJump = touchJump;
            replayInput.gamepadMove = gamepadMove;
            replayInput.gamepadDown = gamepadDown;
            replayInput.gamepadJump = gamepadJump;
            replayInput.gamepadFreeMove = gamepadFreeMove;
            replayInput.inputMove = inputMove;
            replayInput.inputDown = inputDown;
            replayInput.forceRightMovement = forceRightMovement;
            replayInput.fastTravelEnabled = fastTravelEnabled;
            replayInput.demoEnabled = demoState.enabled;
            {
                const float beforeWrapX = player.x;
                const float beforeWrapY = player.y;
                bool wrappedX = false;
                bool wrappedY = false;
                const bool horizontalWrapActive = gameplayWrapX;
                if (horizontalWrapActive) {
                    const float mapWidthPx = (float)(map.w * map.tileSize);
                    while (player.x + (float)player.w <= 0.0f) {
                        player.x += mapWidthPx;
                        wrappedX = true;
                    }
                    while (player.x >= mapWidthPx) {
                        player.x -= mapWidthPx;
                        wrappedX = true;
                    }
                }
                // Keep the trigger state sampled before movement for this frame.
                // The player may have crossed the map edge and no longer overlap
                // the trigger by the time its wrapped position is normalized.
                const bool verticalWrapNow = gameplayWrapY;
                verticalWrapActive = verticalWrapNow;
                if (verticalWrapNow) {
                    const float mapHeightPx = (float)(map.h * map.tileSize);
                    while (player.y + (float)player.h <= 0.0f) {
                        player.y += mapHeightPx;
                        wrappedY = true;
                    }
                    while (player.y >= mapHeightPx) {
                        player.y -= mapHeightPx;
                        wrappedY = true;
                    }
                }
                if ((wrappedX || wrappedY) && RectHitsSolid(map, player.x, player.y, player.w, player.h)) {
                    const float wrappedPosX = player.x;
                    const float wrappedPosY = player.y;
                    bool foundSafe = false;
                    auto tryPlace = [&](float nx, float ny) -> bool {
                        if (RectHitsSolid(map, nx, ny, player.w, player.h)) return false;
                        player.x = nx;
                        player.y = ny;
                        foundSafe = true;
                        return true;
                    };
                    float preferX = 0.0f;
                    float preferY = 0.0f;
                    if (wrappedX) {
                        if (player.vx > 0.01f) preferX = -1.0f;
                        else if (player.vx < -0.01f) preferX = 1.0f;
                        else preferX = (beforeWrapX <= player.x) ? 1.0f : -1.0f;
                    }
                    if (wrappedY) {
                        if (player.vy > 0.01f) preferY = -1.0f;
                        else if (player.vy < -0.01f) preferY = 1.0f;
                        else preferY = (beforeWrapY <= player.y) ? 1.0f : -1.0f;
                    }
                    for (int up = 0; up <= 72 && !foundSafe; up += 2) {
                        for (int side = 0; side <= 36 && !foundSafe; side += 2) {
                            const float sx = (side == 0) ? 0.0f : ((preferX == 0.0f) ? (float)side : preferX * (float)side);
                            const float uy = (up == 0) ? 0.0f : ((preferY == 0.0f) ? -(float)up : preferY * (float)up);
                            if (tryPlace(wrappedPosX + sx, wrappedPosY + uy)) break;
                            if (side > 0 && tryPlace(wrappedPosX - sx, wrappedPosY + uy)) break;
                            if (up > 0 && tryPlace(wrappedPosX + sx, wrappedPosY - uy)) break;
                        }
                    }
                    if (!foundSafe) {
                        player.x = beforeWrapX;
                        player.y = beforeWrapY;
                        if (wrappedX) {
                            player.vx = 0.0f;
                            player.tilePushDirection = 0;
                        }
                        if (wrappedY) player.externalVerticalImpulse(0.0f);
                    } else if (std::fabs(player.y - wrappedPosY) > 0.01f) {
                        player.onGround = false;
                    }
                }
                if (std::fabs(player.x - beforeWrapX) > 0.01f || std::fabs(player.y - beforeWrapY) > 0.01f) {
                    addMovementReason(MR_WORLD_WRAP);
                }
            }
            if (upd == PlayerUpdateResult::Reloaded) {
                if (levelLoadDeathGraceTimer > 0.0f) {
                    continue;
                }
                const float pitResetY = (float)((map.h + 7) * map.tileSize);
                const bool bottomlessPit = (player.y >= pitResetY);
                if (bottomlessPit) {
                    // Bottomless pit routing, based on world/area/time variant logic.
                    const char tw = levelManager.timeWarpId();
                    const int world = levelManager.worldId();
                    const int area = levelManager.levelPartId();
                    const int ot = levelManager.timeId();
                    if (tw != 'F' && world > 0 && area > 0) {
                        // In normal world ('N'), pit falls should trigger death flow.
                        if (tw != 'N') {
                            int targetTime = 2;
                            if (ot == 1) {
                                if (tw == '2') {
                                    targetTime = 3;
                                } else {
                                    targetTime = 2;
                                }
                            } else if (ot == 2) {
                                targetTime = 3;
                            } else {
                                targetTime = 2;
                            }
                            std::string pitPath = levelManager.levelPathByWorldAreaTime(world, area, targetTime);
                            if (transitionToLevelPath(pitPath) || !levelRunning) continue;
                        }
                    }
                }
                beginDeathSequence();
                continue;
            }

            if (upd == PlayerUpdateResult::RenderOnly) {
                updatePlayerAnimState(inputMove, inputDown, dt);
                goto RENDER_ONLY;
            }

            const bool isSecretBossLevel = (currentLevelId == 59);
            const bool preserveObjectsForLevel = (currentLevelId == 9 || currentLevelId == 10);
            if (!isSecretBossLevel &&
                !bossState.active && bossState.activationCooldown <= 0.0f &&
                playerTouchesTileId(map, player, 68, 68, gameplayWrapX, gameplayWrapY)) {
                bossState.active = true;
                bossEndCameraFreezeEligible = true;
                audio.loadLevelMusic("assets/Audio/Music/Boss.mp3");
                if (bossState.sourceWorld != 1 && !preserveObjectsForLevel) {
                    removeTimewarpObjectsAndExit();
                } else {
                    // World 1 boss start: keep all map objects intact.
                    setFastTravelActiveDir(-1, "boss_start_world1_keep_objects");
                }
            }

            if (bossState.active && bossState.activationCooldown <= 0.0f && !levelCompleteActive) {
                const bool mainFinalBoss = BossFightRules::mainFinalBoss(bossState.sourceWorld, isSecretBossLevel);
                auto applyBossContactDamageToPlayer = [&]() -> bool {
                    if (BossFightRules::harmlessContact(bossState.sourceWorld, isSecretBossLevel)) return false;
                    if (absorbShieldDamage()) return false;
                    const bool hasCoins = levelManager.coinCount() > 0;
                    if (hasCoins) {
                        dropPlayerCoins(player.x + player.w * 0.5f, player.y + player.h * 0.5f);
                        playerInvincibleTimer = kPlayerInvincibleDuration;
                        player.anim = ANIM_HURT;
                        player.animTime = 0.0f;
                        const float playerCenterX = player.x + player.w * 0.5f;
                        const float pushDir = (playerCenterX < bossState.x) ? -1.0f : 1.0f;
                        player.vx = pushDir * 520.0f;
                        player.tilePushDirection = 0;
                        player.tile12BounceActive = false;
                        player.externalVerticalImpulse(-760.0f);
                        player.onGround = false;
                        audio.playLoseSfx();
                        return false;
                    }
                    beginDeathSequence();
                    return true;
                };
                auto applyBossDamage = [&](int amount) -> bool {
                    if (amount <= 0 || !bossState.active ||
                        BossFightRules::flashingImmune(bossState.sourceWorld, isSecretBossLevel,
                            bossState.rainbowTimer, bossState.hurtFlash)) return false;
                    const int oldHp = bossState.health;
                    bossState.health = std::max(0, bossState.health - amount);
                    if (bossState.health < oldHp) {
                        bossState.hurtFlash = 0.18f;
                    }
                if (bossState.health <= 0) {
                    if (!hardmodePractice && achievements.unlock("beat_boss")) saveClientSettings();
                    bossState.active = false;
                    secretFireballs.clear();
                    secretExplosions.clear();
                        // Boss ended: remove all activator tiles and restore end signs
                        // for worlds that actually clear them during the fight.
                        for (int i = 0; i < (int)map.tileIds.size(); ++i) {
                            if ((int)map.tileIds[i] == 68) levelManager.setTileAt(map, i, 2);
                        }
                        restoreEndPostsFromRawLevel();
                        endSignState = EndSignRuntimeState{};
                        float nearestAheadDist = 1e30f;
                        int fallbackSignIndex = -1;
                        for (int i : objectIndex.signs) {
                            if (fallbackSignIndex < 0) fallbackSignIndex = i;
                            const float dx = wrapDeltaNear(objects[i].x - player.x, mapWrapW, gameplayWrapX);
                            if (dx >= 0.0f && dx < nearestAheadDist) {
                                nearestAheadDist = dx;
                                endSignState.objectIndex = i;
                            }
                        }
                        if (endSignState.objectIndex < 0) endSignState.objectIndex = fallbackSignIndex;
                        if (endSignState.objectIndex >= 0 && endSignState.objectIndex < (int)objects.size()) {
                            endSignState.present = true;
                            endSignState.objectX = objects[endSignState.objectIndex].x;
                            endSignState.objectY = objects[endSignState.objectIndex].y;
                        }
                        if (bossState.sourceWorld == 1) {
                            clampCamX = true;
                            minCamXOverride = std::max((float)map.tileSize, 1170.0f - (float)kGameplayViewW * 0.5f);
                            bossEndCameraFreezeEligible = false;
                            cameraDisabledBySignpost = false;
                            cameraDisabledBySignpostLocked = false;
                            refreshEndSignState();
                        } else if (bossEndCameraFreezeEligible) {
                            cameraDisabledBySignpost = true;
                            cameraDisabledBySignpostLocked = false;
                            cameraDisabledBySignpostX = 0.0f;
                            cameraDisabledBySignpostY = 0.0f;
                        }
                        if (bossState.sourceWorld != 1) {
                            startLevelCompleteSequence();
                        }
                    }
                    return true;
                };

                const bool bossUsesFinalAnimation = (bossState.sourceWorld == 7);
                const float bossBaseSize = bossUsesFinalAnimation ? 56.0f : 28.0f; // normal-animation bosses are 50% smaller
                const float bossW = bossBaseSize;
                const float bossH = bossBaseSize;
                const float halfW = bossW * 0.5f;
                const float halfH = bossH * 0.5f;
                // A teleporting World 4 boss is repaired only by the
                // viewport-aware search below, never the unrestricted ejector.
                if (!mainFinalBoss && (bossState.sourceWorld != 4 || bossState.rainbowTimer <= 0.f))
                    (void)ejectBossFromSolid(bossState.x, bossState.y, bossW, bossH);
                const float secretCenterX = (float)(map.w * map.tileSize) * 0.5f;
                const float secretCenterY = (float)(map.h * map.tileSize) * 0.5f;
                float arenaLeft = (float)map.tileSize * 2.0f;
                float arenaTop = (float)map.tileSize * 2.0f;
                float arenaRight = (float)(map.w * map.tileSize) - (float)map.tileSize * 2.0f;
                float arenaBottom = (float)(map.h * map.tileSize) - (float)map.tileSize * 2.0f;
                BossTeleport::Bounds bossViewport{arenaLeft,arenaTop,arenaRight,arenaBottom};
                if (!isSecretBossLevel && bossState.sourceWorld == 3) {
                    const float playerCenterX = player.x + player.w * 0.5f;
                    const float playerCenterY = player.y + player.h * 0.5f;
                    if (bossState.phase == 0) {
                        if (!bossState.replayPath.empty()) {
                            bossState.x = bossState.replayPath[0].x;
                            bossState.y = bossState.replayPath[0].y;
                        }
                        const float dx = playerCenterX - bossState.x;
                        const float dy = playerCenterY - bossState.y;
                        if (dx * dx + dy * dy <= 260.0f * 260.0f) {
                            bossState.phase = 1;
                            bossState.replayIndex = 0;
                            bossState.replayFrameAcc = 0.0f;
                            SDL_Log("boss.w3: phase 0 -> 1 (start replay)");
                        }
                    } else if (bossState.phase == 1) {
                        if (!bossState.replayPath.empty()) {
                            bossState.replayFrameAcc += dt * 24.0f;
                            while (bossState.replayFrameAcc >= 1.0f && bossState.replayIndex + 1 < bossState.replayPath.size()) {
                                bossState.replayFrameAcc -= 1.0f;
                                bossState.replayIndex++;
                            }
                            const SDL_FPoint& p = bossState.replayPath[std::min(bossState.replayIndex, bossState.replayPath.size() - 1)];
                            bossState.x = p.x;
                            bossState.y = p.y;
                            if (bossState.replayIndex + 1 >= bossState.replayPath.size()) {
                                bossState.phase = 2;
                                SDL_Log("boss.w3: phase 1 -> 2 (replay done)");
                            }
                        } else {
                            bossState.phase = 2;
                        }
                    } else if (bossState.phase == 2) {
                        const float dx = playerCenterX - bossState.x;
                        const float dy = playerCenterY - bossState.y;
                        if (dx * dx + dy * dy <= 300.0f * 300.0f) {
                            bossState.phase = 3;
                            bossState.health = bossState.maxHealth;
                            bossState.vx = 280.0f;
                            bossState.vy = 220.0f;
                            if (!preserveObjectsForLevel) {
                                removeTimewarpObjectsAndExit();
                            }
                            SDL_Log("boss.w3: phase 2 -> 3 (fight active)");
                        }
                    }
                }
                const bool hasBossCameraLock =
                    (LevelAllowsInDevelopmentFeatures(meta) && !bossCameraCenters.empty() &&
                     (bossState.sourceWorld != 3 || bossState.phase == 3)) ||
                    isSecretBossLevel ||
                    (bossState.sourceWorld == 1 || bossState.sourceWorld == 2) ||
                    (bossState.sourceWorld == 4) ||
                    (bossState.sourceWorld == 5) ||
                    (bossState.sourceWorld == 7) ||
                    (bossState.sourceWorld == 3 && bossState.phase == 3);
                if (hasBossCameraLock) {
                    float lockCx = 1170.0f;
                    float lockCy = 132.0f;
                    if (isSecretBossLevel) {
                        lockCx = secretCenterX;
                        lockCy = secretCenterY;
                    } else if (bossState.sourceWorld == 2) {
                        lockCx = 1887.0f;
                        lockCy = 744.0f;
                    } else if (bossState.sourceWorld == 4) {
                        lockCx = 1315.0f + kGameplayViewW * 0.5f;
                        lockCy = 202.0f + kGameplayViewH * 0.5f;
                    } else if (bossState.sourceWorld == 5) {
                        lockCx = 5728.0f + kGameplayViewW * 0.5f;
                        lockCy = 2832.0f + kGameplayViewH * 0.5f;
                    } else if (bossState.sourceWorld == 7) {
                        lockCx = 96.0f + kGameplayViewW * 0.5f;
                        lockCy = 32.0f + kGameplayViewH * 0.5f;
                    } else if (bossState.sourceWorld == 3) {
                        lockCx = 2528.0f + kGameplayViewW * 0.5f;
                        lockCy = 976.0f + kGameplayViewH * 0.5f;
                    }
                    const auto overrideCenter = BossCameraOverride::resolve({lockCx, lockCy}, bossCameraCenters, LevelAllowsInDevelopmentFeatures(meta));
                    lockCx = overrideCenter.x;
                    lockCy = overrideCenter.y;
                    const float bossMinCamX = (minCamXOverride >= 0.0f)
                        ? std::max((float)map.tileSize, minCamXOverride)
                        : (float)map.tileSize;
                    const float bossMaxCamX = map.w * map.tileSize - kGameplayViewW - map.tileSize;
                    const float bossMinCamY = (float)map.tileSize;
                    const float bossMaxCamY = map.h * map.tileSize - kGameplayViewH;
                    const float bossCamX = std::clamp(lockCx - kGameplayViewW * 0.5f, bossMinCamX, std::max(bossMinCamX, bossMaxCamX));
                    const float bossCamY = std::clamp(lockCy - kGameplayViewH * 0.5f, bossMinCamY, std::max(bossMinCamY, bossMaxCamY));
                    lockCx = bossCamX + kGameplayViewW * 0.5f;
                    lockCy = bossCamY + kGameplayViewH * 0.5f;
                    const float lockLeft = lockCx - kGameplayViewW * 0.5f + halfW + 8.0f;
                    const float lockRight = lockCx + kGameplayViewW * 0.5f - halfW - 8.0f;
                    const float lockTop = lockCy - kGameplayViewH * 0.5f + halfH + 8.0f;
                    const float lockBottom = lockCy + kGameplayViewH * 0.5f - halfH - 8.0f;
                    arenaLeft = std::max(arenaLeft, lockLeft);
                    arenaRight = std::min(arenaRight, lockRight);
                    arenaTop = std::max(arenaTop, lockTop);
                    arenaBottom = std::min(arenaBottom, lockBottom);
                    // Keep player inside the locked camera viewport during boss fights.
                    const float viewLeft = lockCx - kGameplayViewW * 0.5f;
                    const float viewRight = lockCx + kGameplayViewW * 0.5f;
                    const float viewTop = lockCy - kGameplayViewH * 0.5f;
                    const float viewBottom = lockCy + kGameplayViewH * 0.5f;
                    // Teleports use the same locked viewport as rendering,
                    // not the full map or an unchecked arena coordinate.
                    bossViewport={std::round(viewLeft),std::round(viewTop),
                        std::round(viewLeft)+kGameplayViewW,std::round(viewTop)+kGameplayViewH};
                    const float minPlayerX = viewLeft + 4.0f;
                    const float maxPlayerX = std::max(minPlayerX, viewRight - (float)player.w - 4.0f);
                    const float minPlayerY = viewTop + 4.0f;
                    const float maxPlayerY = std::max(minPlayerY, viewBottom - (float)player.h - 4.0f);
                    if (player.x < minPlayerX) {
                        player.x = minPlayerX;
                        if (player.vx < 0.0f) player.vx = 0.0f;
                        player.tilePushDirection = 0;
                    } else if (player.x > maxPlayerX) {
                        player.x = maxPlayerX;
                        if (player.vx > 0.0f) player.vx = 0.0f;
                        player.tilePushDirection = 0;
                    }
                    if (player.y < minPlayerY) {
                        player.y = minPlayerY;
                        if (player.vy < 0.0f) player.externalVerticalImpulse(0.0f);
                    } else if (player.y > maxPlayerY) {
                        player.y = maxPlayerY;
                        if (player.vy > 0.0f) player.externalVerticalImpulse(0.0f);
                        player.onGround = true; // treat boss-screen bottom as floor
                    }
                }
                if (arenaLeft > arenaRight) std::swap(arenaLeft, arenaRight);
                if (arenaTop > arenaBottom) std::swap(arenaTop, arenaBottom);
                auto resolvedBossView = [&]() {
                    auto view=bossViewport;
                    // Predict the render camera without changing its state. An
                    // exclusion object may move the locked view away from its target.
                    if (hasBossCameraLock && !cameraExclusions.empty()) {
                        auto predictedCamera=exclusionCamera;
                        const auto resolved=predictedCamera.update(view.left,view.top,kGameplayViewW,kGameplayViewH,cameraExclusions,dt,
                            gameplayWrapX?static_cast<float>(map.w*map.tileSize):0.f,
                            verticalWrapActive?static_cast<float>(map.h*map.tileSize):0.f);
                        if (resolved.resolved) view={resolved.x,resolved.y,resolved.x+kGameplayViewW,resolved.y+kGameplayViewH};
                    }
                    return view;
                };
                auto visibleBossCenters = [&]() {
                    auto view=resolvedBossView();
                    if (!gameplayWrapX) {
                        view.left=std::max(0.f,view.left);
                        view.right=std::min(static_cast<float>(map.w*map.tileSize),view.right);
                    }
                    if (!verticalWrapActive) {
                        view.top=std::max(0.f,view.top);
                        view.bottom=std::min(static_cast<float>(map.h*map.tileSize),view.bottom);
                    }
                    return BossTeleport::centers(view,bossW,bossH);
                };
                auto bossTeleportSolid = [&](float x,float y) { return bossRectHitsSolid(x,y,bossW,bossH); };
                auto relocateBoss = [&]() {
                    const auto allowed=visibleBossCenters();
                    auto preferred=BossTeleport::intersect(allowed,
                        BossTeleport::centers({arenaLeft,arenaTop,arenaRight,arenaBottom},bossW,bossH,0.f));
                    if (!BossTeleport::valid(preferred)) preferred=allowed;
                    if (BossTeleport::valid(preferred)) {
                        preferred.top+=(preferred.bottom-preferred.top)*.5f;
                        preferred=BossTeleport::inset(preferred,20.f);
                    }
                    const auto destination=BossTeleport::find(allowed,preferred,{bossState.x,bossState.y},
                        std::max(1.f,map.tileSize*.25f),bossTeleportSolid,
                        [] { return float(std::rand())/float(RAND_MAX); });
                    if (!destination) return false; // No legal position: never jump into a wall or off-screen.
                    bossState.x=destination->x;
                    bossState.y=destination->y;
                    return true;
                };
                const bool bossCanMoveAndTakeDamage = !(bossState.sourceWorld == 3 && bossState.phase != 3);
                const bool world4RainbowActive = (bossState.sourceWorld == 4 && bossState.rainbowTimer > 0.0f);
                // A resize or changing collision tile during the flash can
                // invalidate a previously legal destination. Revalidate it.
                if (world4RainbowActive && BossTeleport::blocked(visibleBossCenters(),
                    {bossState.x,bossState.y},bossTeleportSolid)) (void)relocateBoss();
                if (bossCanMoveAndTakeDamage && !world4RainbowActive) {
                    if (isSecretBossLevel) {
                        bossState.x = secretCenterX;
                        bossState.y = secretCenterY;
                        bossState.vx = 0.0f;
                        bossState.vy = 0.0f;
                    } else if (mainFinalBoss) {
                        // Flight uses the visible sprite bounds instead of the inset arena.
                        // Terrain, boss barriers and the normal in-view teleport rule do not apply.
                        const Frame* frame = bossFinalNormalFrame ? bossFinalNormalFrame :
                            (bossState.hurtFlash > 0.0f && bossHurtFrame ? bossHurtFrame : bossNormalFrame);
                        const auto size = frame ? BossFightRules::finalSpriteSize(
                            frame->rotated ? frame->rect.h : frame->rect.w,
                            frame->rotated ? frame->rect.w : frame->rect.h) : BossFightRules::Size{56,56};
                        const auto flight = BossFightRules::advanceFinalFlight(
                            {{bossState.x,bossState.y},bossState.vy,bossState.phase == 1},
                            resolvedBossView(), size.w * .5f, size.h * .5f, dt,
                            [] { return float(std::rand()) / float(RAND_MAX); });
                        bossState.x = flight.center.x;
                        bossState.y = flight.center.y;
                        bossState.vx = 0.0f;
                        bossState.vy = flight.vy;
                        bossState.phase = flight.entered ? 1 : 0;
                    } else {
                        const int bossHitW = (int)std::lround(bossW);
                        const int bossHitH = (int)std::lround(bossH);
                        bossState.vy += bossGravity * dt;
                        const float nextX = bossState.x + bossState.vx * dt;
                        if (!RectHitsBossSolid(map, nextX - halfW, bossState.y - halfH, bossHitW, bossHitH)) {
                            bossState.x = nextX;
                        } else {
                            bossState.vx = -bossState.vx;
                        }
                        const float nextY = bossState.y + bossState.vy * dt;
                        if (!RectHitsBossSolid(map, bossState.x - halfW, nextY - halfH, bossHitW, bossHitH)) {
                            bossState.y = nextY;
                        } else {
                            bossState.vy = -bossState.vy;
                        }
                        if (bossState.x - halfW < arenaLeft) {
                            bossState.x = arenaLeft + halfW;
                            bossState.vx = std::fabs(bossState.vx);
                        }
                        if (bossState.x + halfW > arenaRight) {
                            bossState.x = arenaRight - halfW;
                            bossState.vx = -std::fabs(bossState.vx);
                        }
                        if (bossState.y - halfH < arenaTop) {
                            bossState.y = arenaTop + halfH;
                            bossState.vy = std::fabs(bossState.vy);
                        }
                        if (bossState.y + halfH > arenaBottom) {
                            bossState.y = arenaBottom - halfH;
                            bossState.vy = -std::fabs(bossState.vy);
                        }
                        (void)ejectBossFromSolid(bossState.x, bossState.y, bossW, bossH);
                    }
                }
                if (isSecretBossLevel) {
                    bossState.secretShotTimer -= dt;
                    if (bossState.secretShotTimer <= 0.0f) {
                        bossState.secretShotTimer += 0.85f;
                        SecretFireball fb{};
                        fb.x = bossState.x;
                        fb.y = bossState.y - halfH - 6.0f;
                        fb.vx = 0.0f;
                        fb.vy = -900.0f;
                        fb.timer = 0.0f;
                        fb.phase = 0;
                        secretFireballs.push_back(fb);
                    }
                    bool playerKilledByExplosion = false;
                    for (auto& fb : secretFireballs) {
                        if (fb.phase == 0) {
                            fb.timer += dt;
                            fb.y += fb.vy * dt;
                            if (fb.timer >= 0.33f) {
                                const float dir = ((float)std::rand() / (float)RAND_MAX) < 0.5f ? -1.0f : 1.0f;
                                const float speedX = 220.0f + ((float)std::rand() / (float)RAND_MAX) * 260.0f;
                                fb.vx = dir * speedX;
                                fb.vy = -180.0f;
                                fb.phase = 1;
                            }
                        } else {
                            fb.vy += 1800.0f * dt;
                            fb.x += fb.vx * dt;
                            fb.y += fb.vy * dt;
                            const float toBossX = fb.x - bossState.x;
                            const float toBossY = fb.y - bossState.y;
                            const bool hitBoss = (toBossX * toBossX + toBossY * toBossY) <= (halfW + 8.0f) * (halfW + 8.0f);
                            const bool hitGround = fb.y >= arenaBottom - 2.0f;
                            if (hitGround || hitBoss) {
                                SecretExplosion ex{};
                                ex.x = fb.x;
                                ex.y = std::min(fb.y, arenaBottom - 2.0f);
                                secretExplosions.push_back(ex);
                                fb.timer = -9999.0f;
                            }
                        }
                    }
                    secretFireballs.erase(
                        std::remove_if(secretFireballs.begin(), secretFireballs.end(), [&](const SecretFireball& fb) {
                            return fb.timer < -1000.0f ||
                                fb.y > arenaBottom + 80.0f ||
                                fb.x < arenaLeft - 120.0f ||
                                fb.x > arenaRight + 120.0f;
                        }),
                        secretFireballs.end());
                    for (auto& ex : secretExplosions) {
                        ex.life -= dt;
                        const float pCx = player.x + player.w * 0.5f;
                        const float pCy = player.y + player.h * 0.5f;
                        const float pDx = pCx - ex.x;
                        const float pDy = pCy - ex.y;
                        const bool touchingPlayer = (pDx * pDx + pDy * pDy) <= ex.radius * ex.radius;
                        if (!ex.hitPlayer && touchingPlayer && playerInvincibleTimer <= 0.0f && player.slideTime <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                            ex.hitPlayer = true;
                            if (applyBossContactDamageToPlayer()) {
                                playerKilledByExplosion = true;
                            }
                        }
                        const float bDx = bossState.x - ex.x;
                        const float bDy = bossState.y - ex.y;
                        const bool touchingBoss = (bDx * bDx + bDy * bDy) <= (ex.radius + halfW) * (ex.radius + halfW);
                        if (!ex.hitBoss && touchingBoss && bossState.active) {
                            ex.hitBoss = true;
                            applyBossDamage(1);
                        }
                    }
                    secretExplosions.erase(
                        std::remove_if(secretExplosions.begin(), secretExplosions.end(), [](const SecretExplosion& ex) {
                            return ex.life <= 0.0f;
                        }),
                        secretExplosions.end());
                    if (playerKilledByExplosion) {
                        continue;
                    }
                }

                const float bx = bossState.x - halfW;
                const float by = bossState.y - halfH;
                float testBx = bx;
                float testBy = by;
                // Do not wrap the off-screen main boss back into the player's hitbox.
                const bool overlap = mainFinalBoss
                    ? (player.x + player.w > bx && player.x < bx + bossW &&
                       player.y + player.h > by && player.y < by + bossH)
                    : overlapPlayerWithWrappedRect(bx, by, bossW, bossH, testBx, testBy);
                bool secretTouchingBoss = overlap;
                if (isSecretBossLevel && !secretTouchingBoss) {
                    const float playerCx = player.x + player.w * 0.5f;
                    const float playerCy = player.y + player.h * 0.5f;
                    const float dx = playerCx - bossState.x;
                    const float dy = playerCy - bossState.y;
                    const float playerRadius = std::max((float)player.w, (float)player.h) * 0.5f;
                    const float touchRadius = halfW + playerRadius * 0.85f;
                    secretTouchingBoss = (dx * dx + dy * dy) <= (touchRadius * touchRadius);
                }
                if (overlap || (isSecretBossLevel && secretTouchingBoss)) {
                    if (isSecretBossLevel && secretTouchingBoss) {
                        if (bossState.secretTouchDamageCooldown <= 0.0f) {
                            applyBossDamage(1);
                            bossState.secretTouchDamageCooldown = 0.20f;
                            audio.playBumperSfx();
                        }
                    } else if (!bossCanMoveAndTakeDamage) {
                        if (playerInvincibleTimer <= 0.0f && player.slideTime <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                            if (applyBossContactDamageToPlayer()) continue;
                        }
                    } else {
                        if (BossFightRules::contactAttacksFromAllDirections(bossState.sourceWorld, isSecretBossLevel)) {
                            if (bossState.bossPlayerContactCooldown <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                                // World 5 side/bottom hits leave the player's movement intact.
                                // Retain the existing bounce for World 1 and downward stomps.
                                if (bossState.sourceWorld == 1 || (!player.onGround && player.vy > 0.0f &&
                                    player.y + player.h * .5f < testBy + halfH)) {
                                    player.y = testBy - (float)player.h;
                                    player.externalVerticalImpulse(-1000.0f);
                                    player.onGround = false;
                                    playerInvincibleTimer = std::max(playerInvincibleTimer, 0.12f);
                                }
                                bossState.bossPlayerContactCooldown = 0.12f;
                                applyBossDamage(1);
                                audio.playBumperSfx();
                                if (bossState.sourceWorld == 1) continue;
                            }
                        } else {
                            // Any airborne downward contact is an attack. A speed
                            // threshold or shallow-overlap test can misclassify a
                            // slow fall or a deep one-frame overlap as player damage.
                            const bool stomp = !player.onGround && player.vy > 0.0f;
                            if (stomp && bossState.bossPlayerContactCooldown <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                                player.y = testBy - (float)player.h;
                                player.externalVerticalImpulse(-1000.0f);
                                player.onGround = false;
                                playerInvincibleTimer = std::max(playerInvincibleTimer, 0.12f);
                                bossState.bossPlayerContactCooldown = 0.12f;
                                const bool damaged = applyBossDamage(1);
                                if (damaged && bossState.active && bossState.sourceWorld == 4) {
                                    bossState.rainbowTimer = 3.0f;
                                    (void)relocateBoss();
                                } else if (damaged && bossState.active && mainFinalBoss) {
                                    // Finish a downward pass before choosing the next random entry.
                                    BossFightRules::knockDown(bossState.vy);
                                }
                                audio.playBumperSfx();
                            } else if (!stomp && playerInvincibleTimer <= 0.0f && player.slideTime <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                                if (applyBossContactDamageToPlayer()) continue;
                            }
                        }
                    }
                }
            }

            if (!paused && !deathSequenceActive && !levelCompleteActive && player.onGround) {
                const float footX = player.x + player.w * 0.5f;
                const float footY = player.y + (float)player.h + 1.0f;
                int tx = (int)std::floor(footX / (float)map.tileSize);
                int ty = (int)std::floor(footY / (float)map.tileSize);
                if (gameplayWrapX && map.w > 0) {
                    tx %= map.w;
                    if (tx < 0) tx += map.w;
                }
                if (gameplayWrapY && map.h > 0) {
                    ty %= map.h;
                    if (ty < 0) ty += map.h;
                }
                if (tx >= 0 && tx < map.w && ty >= 0 && ty < map.h) {
                    const int idx = ty * map.w + tx;
                    const int standingTileId = (int)map.tileIds[idx];
                    if (standingTileId == 20) {
                        levelManager.openCoinBox(map, idx, objects, player, gameplayWrapX, gameplayWrapY);
                        audio.playCoinSfx();
                    } else if (standingTileId == 13 && playerInvincibleTimer <= 0.0f && player.slideTime <= 0.0f && levelLoadDeathGraceTimer <= 0.0f) {
                        const bool hasCoins = levelManager.coinCount() > 0;
                        spikeImpact.x = player.x + player.w * 0.5f;
                        spikeImpact.y = player.y + player.h - 2.0f;
                        spikeImpact.fatal = !hasCoins && !player.hasShield;
                        spikeImpact.duration = spikeImpact.fatal ? 0.4f : 0.28f;
                        spikeImpact.remaining = spikeImpact.duration;
                        if (absorbShieldDamage()) {
                            // The shield takes this hit before coins, knockback, or death.
                        } else if (hasCoins) {
                            dropPlayerCoins(player.x + player.w * 0.5f, player.y + player.h * 0.5f);
                            playerInvincibleTimer = kPlayerInvincibleDuration;
                            player.anim = ANIM_HURT;
                            player.animTime = 0.0f;
                            player.vx = (player.facing < 0) ? 320.0f : -320.0f;
                            player.tilePushDirection = 0;
                            player.tile12BounceActive = false;
                            player.externalVerticalImpulse(-760.0f);
                            player.onGround = false;
                            audio.playLoseSfx();
                        } else {
                            beginDeathSequence();
                            continue;
                        }
                    }
                }
            }

            // Checkpoint detection: tile 49 is passthrough (non-solid), so detect by
            // body overlap rather than requiring the player to stand on it.
            if (!paused && !deathSequenceActive && !levelCompleteActive) {
                const int cpT = map.tileSize;
                const int cpLeft  = std::max(0, (int)std::floor(player.x / cpT));
                const int cpRight = std::min(map.w - 1, (int)std::floor((player.x + player.w - 1) / cpT));
                const int cpTop   = std::max(0, (int)std::floor(player.y / cpT));
                const int cpBot   = std::min(map.h - 1, (int)std::floor((player.y + player.h - 1) / cpT));
                bool cpFound = false;
                for (int cpy = cpTop; cpy <= cpBot && !cpFound; ++cpy) {
                    int qy = cpy;
                    if (gameplayWrapY && map.h > 0) { qy %= map.h; if (qy < 0) qy += map.h; }
                    for (int cpx = cpLeft; cpx <= cpRight && !cpFound; ++cpx) {
                        int qx = cpx;
                        if (gameplayWrapX && map.w > 0) { qx %= map.w; if (qx < 0) qx += map.w; }
                        if (qx < 0 || qx >= map.w || qy < 0 || qy >= map.h) continue;
                        const int cpIdx = qy * map.w + qx;
                        if ((int)map.tileIds[cpIdx] == 49) {
                            normalizeCheckpointTiles(map);
                            levelManager.setTileAt(map, cpIdx, 50);
                            checkpointActive = true;
                            checkpointLevelPath = normalizeLevelPath(levelManager.levelPath());
                            checkpointTileX = qx;
                            checkpointTileY = qy;
                            SoundEvents::emit(SoundEvents::Event::Checkpoint);
                            cpFound = true;
                        }
                    }
                }
            }

            int collectedNow = levelManager.collectCoinsAtPlayer(map, player, gameplayWrapX, gameplayWrapY);
            if (collectedNow > 0) {
                audio.playCoinSfx();
            }
            if (levelManager.activateButtonsAtPlayer(map, player, gameplayWrapX, gameplayWrapY) > 0 &&
                !hardmodePractice && !hardmodeRun && IsCampaignLevelPath(levelManager.levelPath()) &&
                achievements.button(levelManager.worldId(), levelManager.levelPartId())) saveClientSettings();
            if (timeTravelTriggerCooldown <= 0.0f) {
                levelManager.updateTimeWarpIdAtPlayer(map, player, gameplayWrapX, gameplayWrapY);
            }

            auto objectOverlapsPlayer = [&](const ObjectInstance& obj, float halfW = 16.0f, float halfH = 16.0f) {
                float testX = obj.x - halfW;
                float testY = obj.y - halfH;
                return overlapPlayerWithWrappedRect(obj.x - halfW, obj.y - halfH, halfW * 2.0f, halfH * 2.0f, testX, testY);
            };
            removedObjects.clear();
            for (int objIdx : objectIndex.contacts) {
                const int objId = objectIds[objIdx];
                if (objId == ObjectIds::ShellChraker && !paused && !deathSequenceActive && !levelCompleteActive) {
                    auto& state = shellChrakerStates[objIdx];
                    const auto& obj = objects[objIdx];
                    const float dx = wrapDeltaNear(player.x + player.w * 0.5f - obj.x, mapWrapW, gameplayWrapX);
                    const float dy = wrapDeltaNear(player.y + player.h * 0.5f - obj.y, mapWrapH, gameplayWrapY);
                    ShellChraker::update(state, dt, dx, dy, (float)map.tileSize);
                    const auto geometry = ShellChraker::geometry(state, obj.x, obj.y, (float)map.tileSize);
                    auto knockPlayerAway = [&]() {
                        player.externalVerticalImpulse(-480.0f);
                        player.onGround = false;
                        player.tile12BounceActive = false;
                        player.anim = ANIM_HURT;
                        player.animTime = 0.0f;
                    };
                    float hitX = 0.0f, hitY = 0.0f;
                    if (fastTravelActiveDir < 0 && !player.freeMove) {
                        const auto& body = geometry.body;
                        if (overlapPlayerWithWrappedRect(body.x, body.y, body.w, body.h, hitX, hitY)) {
                            knockPlayerAway();
                            removedObjects.push_back(objIdx);
                            audio.playMessageSfx();
                            continue;
                        }
                        const auto& arm = geometry.exposedArm;
                        if (arm.w > 0.0f && playerInvincibleTimer <= 0.0f && player.slideTime <= 0.0f && levelLoadDeathGraceTimer <= 0.0f &&
                            overlapPlayerWithWrappedRect(arm.x, arm.y, arm.w, arm.h, hitX, hitY)) {
                            if (absorbShieldDamage()) {
                                // Absorbed hits do not interrupt movement or drop coins.
                            } else if (levelManager.coinCount() > 0) {
                                knockPlayerAway();
                                dropPlayerCoins(player.x + player.w * 0.5f, player.y + player.h * 0.5f);
                                playerInvincibleTimer = kPlayerInvincibleDuration;
                                audio.playLoseSfx();
                            } else {
                                knockPlayerAway();
                                beginDeathSequence();
                            }
                        }
                    }
                }
                if (deathSequenceActive) break;
                if (objId == ObjectIds::Pickup && objectOverlapsPlayer(objects[objIdx], 12.0f, 12.0f)) {
                    if (levelManager.coinSourceCollected)
                        levelManager.coinSourceCollected(CampaignCoins::pickup(objects[objIdx].x, objects[objIdx].y));
                    removedObjects.push_back(objIdx);
                    levelManager.addCoins(1);
                    audio.playCoinSfx();
                    continue;
                }
                if (objId == ObjectIds::Goal && objectOverlapsPlayer(objects[objIdx], 16.0f, 16.0f) && !levelCompleteActive) {
                    startLevelCompleteSequence();
                }
            }
            if (!removedObjects.empty()) {
                ObjectRemoval::compact(objects, removedObjects);
                ObjectRemoval::compact(objectIds, removedObjects);
                ObjectRemoval::compact(objectWaterStates, removedObjects);
                ObjectRemoval::compact(parameterContacts, removedObjects);
                ObjectRemoval::compact(shellChrakerStates, removedObjects);
                ObjectRemoval::compact(movingPlatformStates, removedObjects);
                // Shift the few active impact records once, preserving their state.
                std::unordered_map<int, BumperImpact> shifted;
                shifted.reserve(bumperImpacts.size());
                for (const auto& impact : bumperImpacts) {
                    const int index = ObjectRemoval::remap(impact.first, removedObjects);
                    if (index >= 0) shifted.emplace(index, impact.second);
                }
                bumperImpacts.swap(shifted);
                endSignState.objectIndex = ObjectRemoval::remap(endSignState.objectIndex, removedObjects);
                objectIndex.rebuild(objects, objectIds);
            }
            if (deathSequenceActive) goto RENDER_ONLY;

            // Spring objects (id 31): bounce player upward on top contact.
            for (int objIdx : objectIndex.springs) {
                const auto& obj = objects[objIdx];
                const float sx = obj.x - 16.0f;
                const float sy = obj.y - 16.0f;
                const float sw = 32.0f;
                const float sh = 32.0f;
                float testSx = sx;
                float testSy = sy;
                if (!overlapPlayerWithWrappedRect(sx, sy, sw, sh, testSx, testSy)) continue;
                const float px1 = player.x;
                const float px2 = player.x + (float)player.w;
                const float py2 = player.y + (float)player.h;
                const bool xOverlap = (px2 > testSx) && (px1 < testSx + sw);
                const bool crossedTop = beforeNormalY + player.h <= testSy && py2 >= testSy;
                const bool nearTop = crossedTop || ((py2 >= testSy) && (py2 <= testSy + sh * 0.75f));
                if (xOverlap && nearTop && player.vy >= 0.0f) {
                    player.y = testSy - (float)player.h;
                    player.externalVerticalImpulse(-1800.0f);
                    player.onGround = false;
                    addMovementReason(MR_SPRING);
                    break;
                }
            }
            // Bumper objects (id 46): vertical bounce, up/down depending approach.
            for (int objIdx : objectIndex.bumpers) {
                const auto& obj = objects[objIdx];
                const float bx = obj.x - 16.0f + kTriggerHitboxInset;
                const float by = obj.y - 16.0f + kTriggerHitboxInset;
                const float bw = kTriggerHitboxSize;
                const float bh = kTriggerHitboxSize;
                float testBx = bx;
                float testBy = by;
                const bool overlap = overlapPlayerWithWrappedRect(bx, by, bw, bh, testBx, testBy);
                if (!overlap) continue;

                const float playerCY = player.y + player.h * 0.5f;
                const float bumperCY = testBy + bh * 0.5f;
                if (playerCY <= bumperCY && player.vy >= 0.0f) {
                    if (Bumper::bounce(player, map, testBy - (float)player.h, -1200.0f)) {
                        addMovementReason(MR_BUMPER);
                        triggerBumperImpact(objIdx, obj.x, obj.y, -1.0f);
                    }
                    break;
                }
                if (playerCY > bumperCY && player.vy <= 0.0f) {
                    if (Bumper::bounce(player, map, testBy + bh, 1200.0f)) {
                        addMovementReason(MR_BUMPER);
                        triggerBumperImpact(objIdx, obj.x, obj.y, 1.0f);
                    }
                    break;
                }
            }
            if (showDebugView && (std::fabs(player.x - frameStartX) > 0.01f || std::fabs(player.y - frameStartY) > 0.01f)) {
                std::string reasonText;
                if (movementReasons & MR_FAST_TRAVEL) reasonText += (reasonText.empty() ? "" : ",") + std::string("fast_travel");
                if (movementReasons & MR_NORMAL_MOVEMENT) reasonText += (reasonText.empty() ? "" : ",") + std::string("normal_movement");
                if (movementReasons & MR_WORLD_WRAP) reasonText += (reasonText.empty() ? "" : ",") + std::string("world_wrap");
                if (movementReasons & MR_SPRING) reasonText += (reasonText.empty() ? "" : ",") + std::string("spring");
                if (movementReasons & MR_BUMPER) reasonText += (reasonText.empty() ? "" : ",") + std::string("bumper");
                if (movementReasons & MR_PLATFORM) reasonText += (reasonText.empty() ? "" : ",") + std::string("platform");
                if (reasonText.empty()) reasonText = "unknown";
                SDL_Log("player move: from=(%.2f, %.2f) to=(%.2f, %.2f) delta=(%.2f, %.2f) reason=%s",
                        frameStartX, frameStartY,
                        player.x, player.y,
                        player.x - frameStartX, player.y - frameStartY,
                        reasonText.c_str());
            }

            if (!levelCompleteActive && endSignState.present && !endSignState.triggered) {
                const float playerCenterX = player.x + player.w * 0.5f;
                // Keep the crossing continuous when the player crosses a map seam.
                const float prevPlayerCenterX = playerCenterX +
                    wrapDeltaNear(frameStartX - player.x, mapWrapW, gameplayWrapX);
                int triggerIdx = -1;
                float triggerX = 0.0f;
                float triggerY = 0.0f;
                float bestDxNow = 1e30f;
                for (int i : objectIndex.signs) {
                    const SDL_Rect fallbackSource{0, 0, 32, 70};
                    // Activation runs before this tick's render camera is computed;
                    // cull against the viewport used for the last rendered frame.
                    const auto bounds = SignpostRendering::destination(objects[i].x - previousCameraX,
                        objects[i].y + 16.0f - previousCameraY,
                        defaultEndSignFrame ? defaultEndSignFrame->rect : fallbackSource,
                        defaultEndSignFrame && defaultEndSignFrame->rotated);
                    SignpostRendering::forEachActivation(bounds, kGameplayViewW, kGameplayViewH,
                        gameplayWrapX ? map.w * map.tileSize : 0, gameplayWrapY ? map.h * map.tileSize : 0,
                        objects[i].x, prevPlayerCenterX, playerCenterX,
                        [&](const SDL_Rect& copy, float signX) {
                            const float signY = objects[i].y + (copy.y - bounds.y);
                            const float dxNow = signX - playerCenterX;
                            if (player.y - signY > 220.0f || dxNow >= bestDxNow) return;
                            bestDxNow = dxNow;
                            triggerIdx = i;
                            triggerX = signX;
                            triggerY = signY;
                        });
                }
                if (triggerIdx >= 0) {
                    endSignState.objectIndex = triggerIdx;
                    endSignState.objectX = triggerX;
                    endSignState.objectY = triggerY;
                    endSignState.triggered = true;
                    SoundEvents::emit(SoundEvents::Event::Sign);
                    endSignState.phase = EndSignPhase::SignForward;
                    endSignState.frameTimer = 0.0f;
                    endSignState.previousVisualFrame = {};
                    cameraDisabledBySignpost = true;
                    cameraDisabledBySignpostLocked = false;
                    cameraDisabledBySignpostX = 0.0f;
                    cameraDisabledBySignpostY = 0.0f;
                    endSignCameraLocked = false; // recapture stable X lock at trigger time
                    cameraSmoothingSuppressTimer = std::max(cameraSmoothingSuppressTimer, 0.12f);
                }
            }

            // Fallback for levels without end_sign object.
            if (!levelCompleteActive && !endSignState.present &&
                playerTouchesTileId(map, player, 30, 30, gameplayWrapX, gameplayWrapY)) {
                startLevelCompleteSequence();
            }
            const unsigned int specialCameraMovementMask =
                MR_FAST_TRAVEL |
                MR_WORLD_WRAP |
                MR_SPRING |
                MR_BUMPER;
            if ((movementReasons & specialCameraMovementMask) != 0u) {
                cameraSmoothingSuppressTimer = std::max(cameraSmoothingSuppressTimer, 0.12f);
            }
            updatePlayerAnimState(inputMove, inputDown, dt);
        }

        if (!paused && !deathSequenceActive && !levelCompleteActive && !Edition::lite) {
            DFPlayerState modPlayer{sizeof(DFPlayerState), player.x, player.y, player.vx, player.vy,
                player.onGround ? 1 : 0, player.facing, player.hasShield ? 1 : 0};
            const DFLevelState modLevel{sizeof(DFLevelState), loadedLevelId(), levelManager.worldId(),
                levelManager.levelPartId(), levelManager.timeId(), map.w, map.h, map.tileSize};
            DFRunState modRun{sizeof(DFRunState), levelManager.coinCount(), livesCount, scoreCount};
            NativeMods::TileAccess tiles;
            tiles.get = [&](int x, int y) { return static_cast<int>(map.tileIds[y * map.w + x]); };
            tiles.set = [&](int x, int y, int id) { levelManager.setTileAt(map, y * map.w + x, static_cast<unsigned short>(id)); };
            nativeMods.tick(dtPrecise, modPlayer, modLevel, modLevelGeneration, &modRun, &tiles);
            levelManager.resetCoinCount(); levelManager.addCoins(modRun.coins);
            livesCount = modRun.lives; scoreCount = modRun.score;
            player.x = modPlayer.x; player.y = modPlayer.y; player.vx = modPlayer.velocity_x;
            if (player.vy != modPlayer.velocity_y) player.externalVerticalImpulse(modPlayer.velocity_y);
            player.onGround = modPlayer.on_ground != 0; player.facing = modPlayer.facing < 0 ? -1 : 1; player.hasShield = modPlayer.has_shield != 0;
        }
        } // gameplay update
        RENDER_ONLY:
        if (paused || !mainWindowFocused) hairMouse.release(characterParts);
        if (updateDue && !paused) {
            if (!Edition::lite && characterAppearance.enabled) {
                const bool hairSliding = player.slideTime > 0.0f;
                const float hairHeight = hairSliding ? std::max(1.0f, std::round(player.h * 0.65f)) : (float)player.h;
                const CharacterCreator::HairPhysics::Box hairPlayer{player.x, player.y + player.h - hairHeight, (float)player.w, hairHeight};
                auto hairScene = CharacterCreator::hairBodyCollisions(characterAppearance, player.facing, hairSliding);
                const float floorHairReach = characterAppearance.uncapHairLength && characterAppearance.hairStyle == CharacterCreator::customPartsHairStyle ?
                    std::min((float)kGameplayViewW, (float)std::max({characterAppearance.hairShape[1],
                        characterAppearance.hairShape[2], characterAppearance.hairShape[5]}) * player.w / 16) : 0;
                CharacterCreator::addHairTileCollisions(hairScene, map, hairPlayer, (float)kGameplayViewH, gameplayWrapX, gameplayWrapY, floorHairReach);
                for (int index : objectIndex.platforms) {
                    const auto bounds = MovingPlatform::nearPlayer(objects[index].x, objects[index].y, (float)map.tileSize,
                        player, gameplayWrapX ? (float)(map.w * map.tileSize) : 0, gameplayWrapY ? (float)(map.h * map.tileSize) : 0);
                    CharacterCreator::addHairWorldBox(hairScene, {bounds.x, bounds.y, bounds.w, bounds.h}, hairPlayer);
                }
                characterParts.update(dt, player.vx, player.vy, player.onGround,
                    hairSliding, player.facing, CharacterCreator::attributeMultiplier(characterAppearance.springiness), &hairScene, &characterAppearance);
            } else {
                hairMouse.release(characterParts);
                characterParts = CharacterCreator::PartPhysics{};
            }
        }
        {
            const Uint64 renderNow = SDL_GetTicksNS();
            if (renderNow < nextPresentNs) {
                // Skip rendering on this tick so simulation updates can run independently.
                SDL_Delay(1);
                continue;
            }
        }

        const Uint64 renderFrameStartedNs=SDL_GetTicksNS();
        // Presentation deadlines only affect ordinary gameplay, never menus,
        // transitions, recording/playback or diagnostic rendering.
        const bool canTruncateFrame = deadlinePartialFrames && mainWindowFocused && !mainWindowMinimized &&
            !paused && pauseMenuAnim <= 0.001f && !deathSequenceActive && !levelCompleteActive &&
            levelCompleteUiLerp <= 0.001f && !lowPowerSuspendActive && fastTravelActiveDir < 0 &&
            !replayRecorder.enabled && !replayPlayback.active && !demoState.enabled && !showDemoPath &&
            !showDetailedDebugger && !showDebugView && !showHitboxes && !showPlayerHitbox && !debugFreeCamera.active;
        PartialFrameBudget::Deadline frameDeadline(canTruncateFrame, renderFrameStartedNs,
            FrameRateCaps::period(renderFpsCap));
        const auto renderBudgetOpen = [&] { return frameDeadline.allow([] { return SDL_GetTicksNS(); }); };
        // Award only on displayed frames, never on simulation-only ticks.
        const double scoreFrameSeconds = static_cast<double>(renderFrameStartedNs - lastScoreFrameTicksNs) / 1000000000.0;
        lastScoreFrameTicksNs = renderFrameStartedNs;
        if (Edition::scoresEnabled && levelCompleteActive && levelCompleteCounting &&
            !lowPowerSuspendActive && !paused && !completionTally.finished()) {
            if (completionTally.advance(scoreCount, scoreFrameSeconds)) audio.playCoinSfx();
        }

        const bool renderWrapX = gameplayWrapX;
        const bool renderWrapY = verticalWrapActive;
        const int renderLevelId = currentLevelId;
        const bool cameraWrapX = renderWrapX;
        const bool cameraWrapY = renderWrapY;

        const int worldViewW = kGameplayViewW;
        const int worldViewH = kGameplayViewH;
        const bool renderSecretBossLevel = (renderLevelId == 59);
        const bool lockCameraToEndSign =
            endSignState.triggered &&
            endSignState.objectIndex >= 0 &&
            endSignState.phase != EndSignPhase::Done;
        const bool forceBossCamera =
            bossState.active &&
            ((LevelAllowsInDevelopmentFeatures(meta) && !bossCameraCenters.empty() &&
                     (bossState.sourceWorld != 3 || bossState.phase == 3)) ||
             renderSecretBossLevel ||
             bossState.sourceWorld == 1 ||
             bossState.sourceWorld == 2 ||
             bossState.sourceWorld == 4 ||
             bossState.sourceWorld == 5 ||
             bossState.sourceWorld == 7 ||
             (bossState.sourceWorld == 3 && bossState.phase == 3));
        float forcedBossCameraX = 1170.0f;
        float forcedBossCameraY = 132.0f;
        if (renderSecretBossLevel) {
            forcedBossCameraX = (float)(map.w * map.tileSize) * 0.5f;
            forcedBossCameraY = (float)(map.h * map.tileSize) * 0.5f;
        } else if (bossState.sourceWorld == 2) {
            forcedBossCameraX = 1887.0f;
            forcedBossCameraY = 744.0f;
        } else if (bossState.sourceWorld == 4) {
            forcedBossCameraX = 1315.0f + kGameplayViewW * 0.5f;
            forcedBossCameraY = 202.0f + kGameplayViewH * 0.5f;
        } else if (bossState.sourceWorld == 5) {
            forcedBossCameraX = 5728.0f + kGameplayViewW * 0.5f;
            forcedBossCameraY = 2832.0f + kGameplayViewH * 0.5f;
        } else if (bossState.sourceWorld == 7) {
            forcedBossCameraX = 96.0f + kGameplayViewW * 0.5f;
            forcedBossCameraY = 32.0f + kGameplayViewH * 0.5f;
        } else if (bossState.sourceWorld == 3) {
            forcedBossCameraX = 2528.0f + kGameplayViewW * 0.5f;
            forcedBossCameraY = 976.0f + kGameplayViewH * 0.5f;
        }
        if (forceBossCamera) {
            const auto overrideCenter = BossCameraOverride::resolve({forcedBossCameraX, forcedBossCameraY}, bossCameraCenters, LevelAllowsInDevelopmentFeatures(meta));
            forcedBossCameraX = overrideCenter.x;
            forcedBossCameraY = overrideCenter.y;
            const float bossMinCamX = (minCamXOverride >= 0.0f)
                ? std::max((float)map.tileSize, minCamXOverride)
                : (float)map.tileSize;
            const float bossMaxCamX = map.w * map.tileSize - worldViewW - map.tileSize;
            const float bossMinCamY = (float)map.tileSize;
            const float bossMaxCamY = map.h * map.tileSize - worldViewH;
            const float forcedCamX = std::clamp(forcedBossCameraX - worldViewW * 0.5f, bossMinCamX, std::max(bossMinCamX, bossMaxCamX));
            const float forcedCamY = std::clamp(forcedBossCameraY - worldViewH * 0.5f, bossMinCamY, std::max(bossMinCamY, bossMaxCamY));
            forcedBossCameraX = forcedCamX + worldViewW * 0.5f;
            forcedBossCameraY = forcedCamY + worldViewH * 0.5f;
        }
        const bool forceBossCameraActive = forceBossCamera && !lockCameraToEndSign;
        const float cameraTargetX = forceBossCameraActive
            ? forcedBossCameraX
            : (lockCameraToEndSign ? endSignState.objectX : (player.x + player.w * 0.5f));
        const float cameraTargetY = forceBossCameraActive
            ? forcedBossCameraY
            : (player.y + player.h * 0.5f);

        // Look-ahead disabled: keep the camera centered on the player/boss target.
        cameraLookAheadX = 0.0f;

        // Desired camera top-left (before clamping).
        const float freeCamX = cameraTargetX + cameraLookAheadX - worldViewW * 0.5f;
        float camX = freeCamX;
        const float freeCamY = cameraTargetY - worldViewH * 0.5f;
        float camY = freeCamY;
        float maxCamX = map.w * map.tileSize - worldViewW - map.tileSize;
        float maxCamY = map.h * map.tileSize - worldViewH;
        const float minCamX = (minCamXOverride >= 0.0f)
            ? std::max((float)map.tileSize, minCamXOverride)
            : (float)map.tileSize;
        camX = CameraBounds::target(freeCamX, minCamX, maxCamX, cameraWrapX);
        camY = CameraBounds::target(freeCamY, static_cast<float>(map.tileSize), maxCamY, cameraWrapY);

        if (lockCameraToEndSign) {
            if (!endSignCameraLocked) {
                endSignCameraLocked = true;
                endSignCameraX = camX;
            }
            camX = endSignCameraX;
        } else {
            endSignCameraLocked = false;
        }
        if (cameraDisabledBySignpost) {
            if (!cameraDisabledBySignpostLocked) {
                cameraDisabledBySignpostLocked = true;
                cameraDisabledBySignpostX = camX;
                cameraDisabledBySignpostY = camY;
            }
            camX = cameraDisabledBySignpostX;
            camY = cameraDisabledBySignpostY;
        } else {
            cameraDisabledBySignpostLocked = false;
        }
        if (levelCompleteActive) {
            if (!levelCompleteCameraLocked) {
                levelCompleteCameraLocked = true;
                levelCompleteCameraX = camX;
                levelCompleteCameraY = camY;
            }
            camX = levelCompleteCameraX;
            camY = levelCompleteCameraY;
        } else {
            levelCompleteCameraLocked = false;
        }
        if (bossState.active && bossEndCameraFreezeEligible) {
            if (std::fabs(camX - previousCameraX) > 0.5f || std::fabs(camY - previousCameraY) > 0.5f) {
                bossEndCameraFreezeEligible = false;
            }
        }
        // Round the base target; exclusion sliding retains subpixel continuity.
        if (deathSequenceActive) { camX = lastRenderCamX; camY = lastRenderCamY; }
        // Stored camera locks may refer to an image from the previous wrap mode.
        // Apply today's render bounds after every lock, before exclusions.
        camX = CameraBounds::target(camX, minCamX, maxCamX, cameraWrapX);
        camY = CameraBounds::target(camY, static_cast<float>(map.tileSize), maxCamY, cameraWrapY);
        camX = std::round(camX);
        camY = std::round(camY);
        const auto excludedCamera = exclusionCamera.update(camX, camY, worldViewW, worldViewH, cameraExclusions, dt,
            cameraWrapX ? static_cast<float>(map.w * map.tileSize) : 0.0f,
            cameraWrapY ? static_cast<float>(map.h * map.tileSize) : 0.0f);
        if (excludedCamera.resolved) { camX = excludedCamera.x; camY = excludedCamera.y; }
        if (debugFreeCamera.active) {
            if (!paused && !lowPowerSuspendActive && (hasTouchScreenDevice || SDL_GetKeyboardFocus()==win)) {
                const bool* keys=SDL_GetKeyboardState(nullptr);
                const float horizontal=static_cast<float>(keys[SDL_SCANCODE_D]||keys[SDL_SCANCODE_RIGHT]||touchRight)-
                    static_cast<float>(keys[SDL_SCANCODE_A]||keys[SDL_SCANCODE_LEFT]||touchLeft);
                const float vertical=static_cast<float>(keys[SDL_SCANCODE_S]||keys[SDL_SCANCODE_DOWN]||touchDown)-
                    static_cast<float>(keys[SDL_SCANCODE_W]||keys[SDL_SCANCODE_UP]||touchJump);
                debugFreeCamera.pan(horizontal,vertical,dtPrecise,
                    keys[SDL_SCANCODE_LSHIFT]||keys[SDL_SCANCODE_RSHIFT]);
            }
            camX=std::round(debugFreeCamera.x);camY=std::round(debugFreeCamera.y);
        }
        previousCameraX = camX;
        previousCameraY = camY;
        if (!deathSequenceActive) { lastRenderCamX = camX; lastRenderCamY = camY; }

        int nativeTextWinW = 0;
        int nativeTextWinH = 0;
        getWindowSizeInPixelsCompat(win, nativeTextWinW, nativeTextWinH);
        SDL_Rect nativeTextPresentDst = computePresentRect(nativeTextWinW, nativeTextWinH, kBaseScreenW, kBaseScreenH, 1.0f);
        SDL_SetRenderTarget(ren, worldTarget);
        SDL_SetRenderScale(ren, kGameplayZoom, kGameplayZoom);
        const int currentWorldId = activeThemeWorldId();
        if (currentWorldId == 4) {
            SDL_SetRenderDrawColor(ren, 192, 104, 114, 255); // #c06872
        } else if (currentWorldId == 3) {
            SDL_SetRenderDrawColor(ren, 20, 20, 30, 255); // dark background for world 3
        } else {
            SDL_SetRenderDrawColor(ren, 118, 225, 255, 255); // #76e1ff
        }
        SDL_RenderClear(ren);

        backgroundCamera.update(camX, camY, (float)(map.w * map.tileSize),
            (float)(map.h * map.tileSize), renderWrapX, renderWrapY);

        // World 3 uses a full-screen block pattern from DF_Blocks (3.1..3.10).
        const bool renderedWorld3PatternBg = renderBudgetOpen() && (currentWorldId == 3) &&
            RenderWorld3PatternBackground(
                ren,
                blocksTex,
                world3PatternFrames,
                currentLevelId,
                map.tileSize,
                worldViewW,
                worldViewH,
                backgroundCamera.x,
                backgroundCamera.y,
                &frameDeadline
            );

        // World 6 uses an animated full-screen background instead of parallax.
        bool renderedWorld6AnimatedBg = false;
        if (renderBudgetOpen() && currentWorldId == 6 && bgTexWorld6 && !bgAnimFramesWorld6.empty()) {
            const int animIndex = (int)((SDL_GetTicks() / 120) % (Uint32)bgAnimFramesWorld6.size());
            const Frame& animFrame = bgAnimFramesWorld6[animIndex];
            const SDL_Rect fullDst{0, 0, worldViewW, worldViewH};
            renderFrame(ren, bgTexWorld6, animFrame, fullDst);
            renderedWorld6AnimatedBg = true;
        }
        if (renderBudgetOpen() && !renderedWorld3PatternBg && !renderedWorld6AnimatedBg) {
            RenderParallaxBackground(
                ren,
                currentWorldId,
                renderWrapY,
                backgroundCamera.x,
                backgroundCamera.y,
                map.w,
                map.h,
                map.tileSize,
                worldViewW,
                worldViewH,
                parallaxLayerScales,
                ParallaxWorldAssets{bgTexWorld1, &bgFrameByNameWorld1, &bgFrameListWorld1},
                ParallaxWorldAssets{bgTexWorld2, &bgFrameByNameWorld2, &bgFrameListWorld2},
                ParallaxWorldAssets{bgTexWorld4, &bgFrameByNameWorld4, &bgFrameListWorld4},
                ParallaxWorldAssets{bgTexWorld5, &bgFrameByNameWorld5, &bgFrameListWorld5},
                &frameDeadline
            );
        }
        if (renderBudgetOpen()) map.renderBgDebug(ren, camX, camY);

        const int tileMinX = renderWrapX
            ? ((int)std::floor(camX / map.tileSize) - 1)
            : std::max(0, (int)std::floor(camX / map.tileSize) - 1);
        const int tileMaxX = renderWrapX
            ? ((int)std::floor((camX + worldViewW) / map.tileSize) + 1)
            : std::min(map.w - 1, (int)std::floor((camX + worldViewW) / map.tileSize) + 1);
        const int tileMinY = renderWrapY
            ? ((int)std::floor(camY / map.tileSize) - 1)
            : std::max(0, (int)std::floor(camY / map.tileSize) - 1);
        const int tileMaxY = renderWrapY
            ? ((int)std::floor((camY + worldViewH) / map.tileSize) + 1)
            : std::min(map.h - 1, (int)std::floor((camY + worldViewH) / map.tileSize) + 1);

        // Tile textures (DF_Blocks)
        if (renderBudgetOpen() && blocksTex && !blocksFrameList.empty()) {
            auto frameByName = [&](const std::string& key) -> const Frame* {
                auto it = blocksFrameByName.find(key);
                if (it != blocksFrameByName.end()) return &it->second;
                auto itPng = blocksFrameByName.find(key + ".png");
                if (itPng != blocksFrameByName.end()) return &itPng->second;
                return nullptr;
            };
            const float tileSizeF = (float)map.tileSize;
            const int cycleIndex = (int)((SDL_GetTicks() / 300) % 8);
            const bool useGeneratedTerrain = currentWorldId != 3 && currentWorldId != 6;
            if (useGeneratedTerrain && generatedTerrain.needsBuild())
                generatedTerrain.regenerate(ren,levelManager.levelPath());
            TileRenderPass tilePass(ren);
            const int tileStartY = renderWrapY ? tileMinY : std::max(1, tileMinY);
            for (int y = tileStartY; y <= tileMaxY && renderBudgetOpen(); y++) {
                int mapY = y;
                if (renderWrapY) {
                    mapY %= map.h;
                    if (mapY < 0) mapY += map.h;
                }
                const int row = mapY * map.w;
                for (int x = tileMinX; x <= tileMaxX && renderBudgetOpen(); x++) {
                    int mapX = x;
                    if (renderWrapX) {
                        mapX %= map.w;
                        if (mapX < 0) mapX += map.w;
                    }
                    const unsigned short sourceId = map.tileIds[row + mapX];
                    const unsigned short id = waterEffectsEnabled && sourceId == 29 ? 41 : sourceId;
                    if (id == TileIds::BossBarrier) continue;
                    if (id == 0 || (waterEffectsEnabled && map.water[row + mapX])) continue;

                    if(useGeneratedTerrain && generatedTerrain.ready() && DefaultTiles::contains(id)) {
                        const auto occupied=[&](int tx,int ty){
                            const int dx=tx-mapX,dy=ty-mapY;
                            if(renderWrapX)tx=(tx%map.w+map.w)%map.w;
                            if(renderWrapY)ty=(ty%map.h+map.h)%map.h;
                            if(tx<0 || ty<0 || tx>=map.w || ty>=map.h)return true;
                            return DefaultTiles::joins(map.tileIds[ty*map.w+tx],dx,dy);
                        };
                        if(generatedTerrain.draw(tilePass,id,mapX,mapY,SDL_FRect{x*tileSizeF-camX,y*tileSizeF-camY,tileSizeF,tileSizeF},occupied))continue;
                    }
                    const Frame* frame = nullptr;
                    if (id == 24) {
                        frame = cycleFrames[cycleIndex];
                    } else {
                        if (const char* key = DefaultTiles::worldOverrideKey(currentWorldId, id, mapX, mapY))
                            frame = frameByName(key);
                        if (!frame) {
                            auto tileIt = tileFrameById.find((int)id);
                            if (tileIt != tileFrameById.end()) frame = frameByName(tileIt->second);
                        }
                    }
                    if (!frame) {
                        frame = blocksFrameById[id];
                    }
                    if (!frame) continue;

                    SDL_FRect dst{x * tileSizeF - camX, y * tileSizeF - camY, tileSizeF, tileSizeF};
                    tilePass.draw(blocksTex, *frame, dst);
                }
            }
        } else if (renderBudgetOpen()) {
            if (!waterEffectsEnabled) map.renderWater(ren, camX, camY);
            if (renderBudgetOpen()) map.renderSemiSolid(ren, camX, camY);
            if (renderBudgetOpen()) map.renderSolid(ren, camX, camY);
        }

        std::string debugAnimName = "IDLE";
        std::string renderFrameName;
        int renderAnimFrameIndex = -1;
        switch (player.anim) {
            case 1: debugAnimName = "WALK"; break;
            case 2: debugAnimName = "JUMP"; break;
            case 3: debugAnimName = "FALL"; break;
            case 4: debugAnimName = "SLIDE"; break;
            case 5: debugAnimName = "SKID"; break;
            case 6: debugAnimName = "HURT"; break;
            case 7: debugAnimName = "DEATH"; break;
            default: debugAnimName = "IDLE"; break;
        }

        auto debugRectIsVisible = [&](const SDL_FRect& rect) -> bool {
            return rect.x + rect.w > 0.0f && rect.y + rect.h > 0.0f &&
                   rect.x < (float)worldViewW && rect.y < (float)worldViewH;
        };
        auto drawVisibleDebugRect = [&](const SDL_FRect& rect) {
            if (debugRectIsVisible(rect)) SDL_RenderDrawRectF(ren, &rect);
        };

        if (showHitboxes || showPlayerHitbox) {
            if (showHitboxes) {
                // Tile hitboxes
                solidHitboxes.clear();
                semiHitboxes.clear();
                waterHitboxes.clear();
                airDebugHitboxes.clear();
                int visibleTiles = (tileMaxX - tileMinX + 1) * (tileMaxY - tileMinY + 1);
                if ((int)solidHitboxes.capacity() < visibleTiles) solidHitboxes.reserve(visibleTiles);
                if ((int)semiHitboxes.capacity() < visibleTiles) semiHitboxes.reserve(visibleTiles);
                if ((int)waterHitboxes.capacity() < visibleTiles) waterHitboxes.reserve(visibleTiles);
                if ((int)airDebugHitboxes.capacity() < visibleTiles) airDebugHitboxes.reserve(visibleTiles);
                const float tileSizeF = (float)map.tileSize;
                // The visible viewport is small; use the existing buffers rather
                // than allocating buckets and launching/joining workers each frame.
                for (int y = tileMinY; y <= tileMaxY; ++y) {
                    const int mapY = renderWrapY ? (y % map.h + map.h) % map.h : y;
                    const float screenY = y * tileSizeF - camY;
                    const int row = mapY * map.w;
                    for (int x = tileMinX; x <= tileMaxX; ++x) {
                        const int mapX = renderWrapX ? (x % map.w + map.w) % map.w : x;
                        const int idx = row + mapX;
                        const SDL_FRect rect{x * tileSizeF - camX, screenY, tileSizeF, tileSizeF};
                        if (map.solid[idx]) solidHitboxes.push_back(rect);
                        else if (map.semisolid[idx]) semiHitboxes.push_back(rect);
                        else if (map.water[idx]) waterHitboxes.push_back(rect);
                        else if (map.tileIds[idx] != 2) airDebugHitboxes.push_back(rect);
                    }
                }
                if (!solidHitboxes.empty()) {
                    SDL_SetRenderDrawColor(ren, 255, 60, 60, 255);
                    SDL_RenderDrawRectsF(ren, solidHitboxes.data(), (int)solidHitboxes.size());
                }
                if (!semiHitboxes.empty()) {
                    SDL_SetRenderDrawColor(ren, 120, 220, 255, 255);
                    SDL_RenderDrawRectsF(ren, semiHitboxes.data(), (int)semiHitboxes.size());
                }
                if (!waterHitboxes.empty()) {
                    SDL_SetRenderDrawColor(ren, 60, 120, 220, 255);
                    SDL_RenderDrawRectsF(ren, waterHitboxes.data(), (int)waterHitboxes.size());
                }
                if (!airDebugHitboxes.empty()) {
                    SDL_SetRenderDrawColor(ren, 180, 180, 180, 255);
                    SDL_RenderDrawRectsF(ren, airDebugHitboxes.data(), (int)airDebugHitboxes.size());
                }
            }

            // Player hitbox
            if (showPlayerHitbox) {
                SDL_SetRenderDrawColor(ren, 255, 200, 80, 255);
                SDL_FRect pr{ player.x - camX, player.y - camY, (float)player.w, (float)player.h };
                drawVisibleDebugRect(pr);
                if (renderWrapY) {
                    const float wrapH = (float)(map.h * map.tileSize);
                    SDL_FRect prTop{ pr.x, pr.y - wrapH, pr.w, pr.h };
                    SDL_FRect prBottom{ pr.x, pr.y + wrapH, pr.w, pr.h };
                    drawVisibleDebugRect(prTop);
                    drawVisibleDebugRect(prBottom);
                }
                if (renderWrapX) {
                    const float wrapW = (float)(map.w * map.tileSize);
                    SDL_FRect prLeft{ pr.x - wrapW, pr.y, pr.w, pr.h };
                    SDL_FRect prRight{ pr.x + wrapW, pr.y, pr.w, pr.h };
                    drawVisibleDebugRect(prLeft);
                    drawVisibleDebugRect(prRight);
                }
            }
        }


        for (int objIdx : objectIndex.renderOrder) {
            if (!renderBudgetOpen()) break;
            const auto& obj = objects[objIdx];
            const int objId = (objIdx < (int)objectIds.size()) ? objectIds[objIdx] : -1;
            if (objId == ObjectIds::Shield) {
                int x = (int)std::floor(obj.x / map.tileSize), y = (int)std::floor(obj.y / map.tileSize);
                if (renderWrapX) x = (x % map.w + map.w) % map.w;
                if (renderWrapY) y = (y % map.h + map.h) % map.h;
                if (x >= 0 && x < map.w && y >= 0 && y < map.h && map.tileIds[y * map.w + x] == 21) continue;
            }
            if (objId == ObjectIds::ShellChraker) {
                const auto base = entitiesFrameByName.find("ShellChraker_base");
                const auto arm = entitiesFrameByName.find("ShellChraker_arm");
                // Include the extended arm in visibility, but keep the same
                // center and world periods as all other active objects.
                const float extent=map.tileSize*7.0f;
                for (const auto& copy : ObjectWrapping::copies(obj.x,obj.y,extent,extent,
                    camX,camY,worldViewW,worldViewH,
                    renderWrapX ? static_cast<float>(map.w*map.tileSize) : 0.0f,
                    renderWrapY ? static_cast<float>(map.h*map.tileSize) : 0.0f)) {
                    const auto geometry=ShellChraker::geometry(shellChrakerStates[objIdx],
                        copy.x+copy.w*0.5f,copy.y+copy.h*0.5f,static_cast<float>(map.tileSize));
                    RenderShellChraker(ren, entitiesTex, base == entitiesFrameByName.end() ? nullptr : &base->second,
                        arm == entitiesFrameByName.end() ? nullptr : &arm->second, geometry);
                }
                continue;
            }
            const bool isFastTravelChanger = (objId >= 57 && objId <= 61);
            const bool isBumper = (objId == 46);
            const bool isEndSign = (objId == 67);
            const bool isWrapControl = (objId == 62 || objId == 63 || objId == 69 || objId == 70);
            // Wrap controls affect wrap state through levelWrap*Enabled(). They
            // are editor-only triggers and must not borrow an entity frame (or
            // the fallback frame) during gameplay.
            if (isWrapControl || objId == ObjectIds::CameraExclusion || objId == ObjectIds::DiagonalCameraExclusion || objId == ObjectIds::BossCameraOverride || LevelParameters::definition(objId)) continue;
            const auto objectCopies = [&](float width, float height) {
                return ObjectWrapping::copies(obj.x,obj.y,width,height,camX,camY,worldViewW,worldViewH,
                    renderWrapX ? static_cast<float>(map.w*map.tileSize) : 0.0f,
                    renderWrapY ? static_cast<float>(map.h*map.tileSize) : 0.0f);
            };
            const Frame* of = nullptr;
            const Frame* nextSignFrame = nullptr;
            float signMix = 0.0f;
            bool signSpinning = false;
            SDL_Texture* objectTex = entitiesTex;
            bool objectTypeKnown = knownObjectIds.find(objId) != knownObjectIds.end();
            bool objectFrameFound = false;
            if (isEndSign) {
                objectTex = endSignTex;
                auto findSignFrame = [&](const SignpostRendering::VisualFrame& frame) -> const Frame* {
                    const std::string key = std::string(frame.playerFace ? "SignPostPlayer1." : "SignPost") + std::to_string(frame.index);
                    auto sit = endSignFrames.find(key);
                    if (sit == endSignFrames.end()) sit = endSignFrames.find(key + ".png");
                    return sit == endSignFrames.end() ? nullptr : &sit->second;
                };
                const auto phase = endSignState.present && endSignState.triggered ? endSignState.phase : EndSignPhase::Idle;
                const auto current = SignpostRendering::visualFrame(phase, endSignState.signFrame, endSignState.playerFrame);
                of = findSignFrame(current);
                signSpinning = SignpostRendering::spinning(phase);
                if (signSpinning) {
                    const auto next = SignpostRendering::nextVisualFrame(phase, endSignState.signFrame,
                        endSignState.signLoopCount, endSignState.playerFrame);
                    const auto blend = SignpostRendering::sample(endSignState.previousVisualFrame, current, next, endSignState.frameTimer);
                    const auto* firstFrame = findSignFrame(blend.first);
                    const auto* secondFrame = findSignFrame(blend.second);
                    if (firstFrame && secondFrame) {
                        of = firstFrame;
                        if (firstFrame != secondFrame) {
                            nextSignFrame = secondFrame;
                            signMix = blend.mix;
                        }
                    } else if (!of) of = firstFrame ? firstFrame : secondFrame;
                }
                if (of) {
                    objectTypeKnown = true;
                    objectFrameFound = true;
                }
            } else {
                std::string frameKey = obj.id;
                auto mapIt = entityFrameKeyByObjectId.find(obj.id);
                if (mapIt != entityFrameKeyByObjectId.end()) frameKey = mapIt->second;

                auto it = entitiesFrameByName.find(frameKey);
                if (it != entitiesFrameByName.end()) {
                    of = &it->second;
                    objectTypeKnown = true;
                    objectFrameFound = true;
                } else {
                    std::string pngKey = frameKey + ".png";
                    it = entitiesFrameByName.find(pngKey);
                    if (it != entitiesFrameByName.end()) {
                        of = &it->second;
                        objectTypeKnown = true;
                        objectFrameFound = true;
                    }
                }
            }
            if (!of && isEndSign) of = defaultEndSignFrame;
            if (isEndSign) {
                const SDL_Rect fallbackSource{0, 0, 32, 70};
                const auto dst = SignpostRendering::destination(obj.x - camX, obj.y + 16.0f - camY,
                    of ? of->rect : fallbackSource, of && of->rotated);
                const auto nextDst = nextSignFrame ? SignpostRendering::destination(obj.x - camX,
                    obj.y + 16.0f - camY, nextSignFrame->rect, nextSignFrame->rotated) : dst;
                // Both atlas frames retain their own size and the same bottom
                // center. Cull their union so wrap/edge transitions cannot pop.
                const auto bounds = SignpostRendering::unionBounds(dst, nextDst);
                bool spinCaptureAttempted = false, spinCaptureOk = false;
                SignpostRendering::forEachVisible(bounds, worldViewW, worldViewH,
                    renderWrapX ? map.w * map.tileSize : 0, renderWrapY ? map.h * map.tileSize : 0,
                    [&](const SDL_Rect& visible) {
                        if (signSpinning && objectTex && of) {
                            if (!spinCaptureAttempted) {
                                spinCaptureAttempted = true;
                                spinCaptureOk = endpointSpinBackdrop.capture(ren, worldTarget, ModalBackdrop::Profile::TouchControls);
                            }
                            if (spinCaptureOk) {
                                const float strength = .70f + .20f * 4.f * signMix * (1.f - signMix);
                                endpointSpinBackdrop.drawFeatheredRegion(ren,
                                    {float(visible.x), float(visible.y), float(visible.w), float(visible.h)}, strength);
                            }
                        }
                        if (objectTex && of) {
                            const int dx = visible.x - bounds.x, dy = visible.y - bounds.y;
                            const SDL_Rect first{dst.x + dx, dst.y + dy, dst.w, dst.h};
                            if (nextSignFrame && signMix > 0) {
                                const SDL_Rect second{nextDst.x + dx, nextDst.y + dy, nextDst.w, nextDst.h};
                                Uint8 oldAlpha = 255;
                                SDL_BlendMode oldBlend = SDL_BLENDMODE_BLEND;
                                SDL_GetTextureAlphaMod(objectTex, &oldAlpha);
                                SDL_GetTextureBlendMode(objectTex, &oldBlend);
                                SDL_SetTextureBlendMode(objectTex, SDL_BLENDMODE_BLEND);
                                if (signMix < 1.f) {
                                    SDL_SetTextureAlphaMod(objectTex, (Uint8)std::lround(oldAlpha * (1.f - signMix)));
                                    renderFrame(ren, objectTex, *of, first);
                                }
                                SDL_SetTextureAlphaMod(objectTex, (Uint8)std::lround(oldAlpha * signMix));
                                renderFrame(ren, objectTex, *nextSignFrame, second);
                                SDL_SetTextureAlphaMod(objectTex, oldAlpha);
                                SDL_SetTextureBlendMode(objectTex, oldBlend);
                            } else renderFrame(ren, objectTex, *of, first);
                        } else {
                            SDL_SetRenderDrawColor(ren, 120, 220, 120, 255);
                            SDL_RenderDrawRect(ren, &visible);
                        }
                    });
                continue;
            }
            if (!of) of = defaultEntityFrame;
            if (!isFastTravelChanger && !isBumper && !isEndSign && !isWrapControl && hideUnknownObjectTypes &&
                currentLevelId != 9 && currentLevelId != 10 && !objectTypeKnown) {
                continue;
            }
            if (!isFastTravelChanger && !isBumper && !isEndSign && !isWrapControl && objectTypeKnown && !objectFrameFound) {
                Uint8 r = 220, g = 220, b = 240;
                if (objId == ObjectIds::Pickup) { r = 120; g = 255; b = 185; }
                else if (objId == ObjectIds::MovingPlatform) { r = 130; g = 155; b = 185; }
                else if (objId == ObjectIds::Goal) { r = 255; g = 245; b = 150; }
                for (const auto& copy : objectCopies(24,24)) {
                    const SDL_Rect placeholder{static_cast<int>(std::lround(copy.x)),static_cast<int>(std::lround(copy.y)),24,24};
                    SDL_SetRenderDrawColor(ren, r, g, b, 230);
                    SDL_RenderFillRect(ren, &placeholder);
                    SDL_SetRenderDrawColor(ren, 20, 24, 32, 255);
                    SDL_RenderDrawRect(ren, &placeholder);
                }
                continue;
            }

            if (!isFastTravelChanger && objectTex && of) {
                int fw = 32;
                int fh = 32;
                const auto bumperImpact = bumperImpacts.find(objIdx);
                if (isBumper && bumperImpact != bumperImpacts.end() && bumperImpact->second.remaining > 0.0f) {
                    const float age = bumperImpactDuration - bumperImpact->second.remaining;
                    const float spring = std::cos(age * 25.0f) * std::exp(-age * 9.0f);
                    fw = (int)std::lround(32.0f * (1.0f + 0.28f * spring));
                    fh = (int)std::lround(32.0f * (1.0f - 0.26f * spring));
                }
                auto renderObjFrame = [&](const SDL_Rect& outDst) {
                    renderFrame(ren, objectTex, *of, outDst);
                    if (isBumper && bumperImpact != bumperImpacts.end() && bumperImpact->second.remaining > 0.0f) {
                        const float t = bumperImpact->second.remaining / bumperImpactDuration;
                        const float radius = 15.0f + (1.0f - t) * 25.0f;
                        const float cx = outDst.x + outDst.w * 0.5f;
                        const float cy = outDst.y + outDst.h * 0.5f;
                        if (cx + radius < 0 || cy + radius < 0 ||
                            cx - radius > worldViewW || cy - radius > worldViewH) return;
                        SDL_BlendMode previousBlend;
                        SDL_GetRenderDrawBlendMode(ren, &previousBlend);
                        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);
                        SDL_SetRenderDrawColor(ren, 255, 210, 105, (Uint8)(190.0f * t * t));
                        for (int segment = 0; segment < 24; ++segment) {
                            const float a = segment * 6.2831853f / 24.0f;
                            const float b = (segment + 1) * 6.2831853f / 24.0f;
                            SDL_RenderLine(ren, cx + std::cos(a) * radius, cy + std::sin(a) * radius,
                                cx + std::cos(b) * radius, cy + std::sin(b) * radius);
                        }
                        SDL_SetRenderDrawBlendMode(ren, previousBlend);
                    }
                };
                for (const auto& copy : objectCopies(static_cast<float>(fw),static_cast<float>(fh))) {
                    const SDL_Rect dst{static_cast<int>(std::lround(copy.x)),static_cast<int>(std::lround(copy.y)),fw,fh};
                    renderObjFrame(dst);
                }
            } else if (!isFastTravelChanger) {
                SDL_SetRenderDrawColor(ren, 120, 220, 120, 255);
                for (const auto& copy : objectCopies(32,32)) {
                    const SDL_FRect rect{copy.x,copy.y,copy.w,copy.h};
                    SDL_RenderDrawRectF(ren,&rect);
                }
            }

            if (showHitboxes) {
                if (isFastTravelChanger) SDL_SetRenderDrawColor(ren, 220, 60, 220, 255);
                else SDL_SetRenderDrawColor(ren, 255, 150, 60, 255);
                const float inset = (isBumper || isFastTravelChanger) ? kTriggerHitboxInset : 0.0f;
                for (const auto& copy : objectCopies(32-2*inset,32-2*inset)) {
                    const SDL_FRect hitbox{copy.x,copy.y,copy.w,copy.h};
                    drawVisibleDebugRect(hitbox);
                    DrawGameText(ren,static_cast<int>(std::lround(copy.x)),
                        static_cast<int>(std::lround(copy.y))-10,1,obj.id);
                }
            }
        }

        if (renderBudgetOpen() && bossState.active && bossesTex && bossNormalFrame) {
            const Frame* bf = (bossState.hurtFlash > 0.0f && bossHurtFrame) ? bossHurtFrame : bossNormalFrame;
            if (bossState.sourceWorld == 7 && bossFinalNormalFrame) {
                bf = bossFinalNormalFrame;
            }
            const bool bossUsesFinalAnimation = (bossState.sourceWorld == 7);
            int dstW = bossUsesFinalAnimation ? 56 : 28;
            int dstH = bossUsesFinalAnimation ? 56 : 28;
            if (bossUsesFinalAnimation && bf) {
                const int srcW = bf->rotated ? bf->rect.h : bf->rect.w;
                const int srcH = bf->rotated ? bf->rect.w : bf->rect.h;
                const auto size = BossFightRules::finalSpriteSize(srcW, srcH);
                dstW = size.w;
                dstH = size.h;
            }
            const bool mainFinalBoss = BossFightRules::mainFinalBoss(bossState.sourceWorld, renderSecretBossLevel);
            const auto bossCopies = WrappedView::copies(bossState.x - dstW * 0.5f, bossState.y - dstH * 0.5f,
                static_cast<float>(dstW), static_cast<float>(dstH), camX, camY, worldViewW, worldViewH,
                renderWrapX && !mainFinalBoss ? static_cast<float>(map.w * map.tileSize) : 0.0f,
                renderWrapY && !mainFinalBoss ? static_cast<float>(map.h * map.tileSize) : 0.0f);
            for (const auto& copy : bossCopies) {
                SDL_Rect dst{static_cast<int>(std::lround(copy.x)), static_cast<int>(std::lround(copy.y)), dstW, dstH};
                if (bossState.sourceWorld == 4 && bossState.rainbowTimer > 0.0f) {
                    const float t = (float)((double)SDL_GetTicksNS() / 1000000000.0 * 6.5);
                    const int r = (int)std::lround(127.0 + 128.0 * std::sin(t));
                    const int g = (int)std::lround(127.0 + 128.0 * std::sin(t + 2.0943951f));
                    const int b = (int)std::lround(127.0 + 128.0 * std::sin(t + 4.1887902f));
                    SDL_SetTextureColorMod(bossesTex, (Uint8)std::clamp(r, 0, 255), (Uint8)std::clamp(g, 0, 255), (Uint8)std::clamp(b, 0, 255));
                } else {
                    SDL_SetTextureColorMod(bossesTex, 255, 255, 255);
                }
                renderFrame(ren, bossesTex, *bf, dst);
                SDL_SetTextureColorMod(bossesTex, 255, 255, 255);
                if (showHitboxes) {
                    SDL_SetRenderDrawColor(ren, 255, 60, 60, 255);
                    SDL_FRect hb{(float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h};
                    SDL_RenderDrawRectF(ren, &hb);
                }
                if (showDebugView) {
                    const std::string hpText = std::string("BOSS HP: ") + std::to_string(bossState.health) + "/" + std::to_string(bossState.maxHealth);
                    DrawGameText(ren, std::max(8, dst.x - 8), std::max(8, dst.y - 18), 1, hpText);
                }
            }
        }
        if (renderBudgetOpen() && (!secretFireballs.empty() || !secretExplosions.empty())) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            const float bossWrapW = renderWrapX ? static_cast<float>(map.w * map.tileSize) : 0.0f;
            const float bossWrapH = renderWrapY ? static_cast<float>(map.h * map.tileSize) : 0.0f;
            for (const auto& fb : secretFireballs) {
                if (!renderBudgetOpen()) break;
                SDL_SetRenderDrawColor(ren, 255, 110, 20, 255);
                for (const auto& copy : WrappedView::copies(fb.x - 5, fb.y - 5, 10, 10,
                    camX, camY, worldViewW, worldViewH, bossWrapW, bossWrapH)) {
                    const SDL_FRect r{copy.x, copy.y, copy.w, copy.h};
                    SDL_RenderFillRectF(ren, &r);
                }
            }
            for (const auto& ex : secretExplosions) {
                if (!renderBudgetOpen()) break;
                const float d = ex.radius * 2.0f;
                const float t = std::clamp(ex.life / 0.24f, 0.0f, 1.0f);
                const Uint8 a = (Uint8)std::lround(200.0f * t);
                for (const auto& copy : WrappedView::copies(ex.x - ex.radius, ex.y - ex.radius, d, d,
                    camX, camY, worldViewW, worldViewH, bossWrapW, bossWrapH)) {
                    const SDL_FRect r{copy.x, copy.y, copy.w, copy.h};
                    SDL_SetRenderDrawColor(ren, 255, 170, 70, a);
                    SDL_RenderFillRectF(ren, &r);
                    SDL_SetRenderDrawColor(ren, 255, 235, 130, a);
                    SDL_RenderDrawRectF(ren, &r);
                }
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        if (renderBudgetOpen() && !droppedCoins.empty()) {
            const int cycleIndex = (int)((SDL_GetTicks() / 300) % 8);
            const Frame* coinFrame = cycleFrames[cycleIndex];
            const float coinWrapW = renderWrapX ? static_cast<float>(map.w * map.tileSize) : 0.0f;
            const float coinWrapH = renderWrapY ? static_cast<float>(map.h * map.tileSize) : 0.0f;
            for (const auto& c : droppedCoins) {
                if (!renderBudgetOpen()) break;
                for (const auto& copy : WrappedView::copies(c.x - 8, c.y - 8, 16, 16,
                    camX, camY, worldViewW, worldViewH, coinWrapW, coinWrapH)) {
                    SDL_Rect dst{static_cast<int>(std::lround(copy.x)), static_cast<int>(std::lround(copy.y)), 16, 16};
                    if (blocksTex && coinFrame) {
                        renderFrame(ren, blocksTex, *coinFrame, dst);
                    } else {
                        SDL_SetRenderDrawColor(ren, 255, 220, 40, 255);
                        SDL_RenderFillRect(ren, &dst);
                    }
                }
            }
        }

        if (showDemoPath && !demoState.pathTiles.empty()) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            for (size_t i = 0; i < demoState.pathTiles.size(); ++i) {
                const SDL_Point p = demoState.pathTiles[i];
                const bool completed = i < demoState.waypointIndex;
                SDL_SetRenderDrawColor(ren, completed ? 70 : 80, completed ? 80 : 240, completed ? 95 : 120, completed ? 110 : 190);
                SDL_FRect tileRect{
                    p.x * (float)map.tileSize - camX + 4.0f,
                    p.y * (float)map.tileSize - camY + 4.0f,
                    (float)map.tileSize - 8.0f,
                    (float)map.tileSize - 8.0f
                };
                SDL_RenderDrawRectF(ren, &tileRect);
                if (i > 0) {
                    const SDL_Point prev = demoState.pathTiles[i - 1];
                    const bool segmentCompleted = (i - 1) < demoState.waypointIndex;
                    SDL_SetRenderDrawColor(ren, segmentCompleted ? 70 : 80, segmentCompleted ? 80 : 240, segmentCompleted ? 95 : 120, segmentCompleted ? 95 : 180);
                    const float x1 = prev.x * (float)map.tileSize + map.tileSize * 0.5f - camX;
                    const float y1 = prev.y * (float)map.tileSize + map.tileSize * 0.5f - camY;
                    const float x2 = p.x * (float)map.tileSize + map.tileSize * 0.5f - camX;
                    const float y2 = p.y * (float)map.tileSize + map.tileSize * 0.5f - camY;
                    SDL_RenderLine(ren, x1, y1, x2, y2);
                }
            }
            if (!demoState.pathTiles.empty()) {
                const SDL_Point start = demoState.pathTiles.front();
                const SDL_Point finish = demoState.pathTiles.back();
                SDL_SetRenderDrawColor(ren, 90, 180, 255, 220);
                SDL_FRect sRect{
                    start.x * (float)map.tileSize - camX + 1.0f,
                    start.y * (float)map.tileSize - camY + 1.0f,
                    (float)map.tileSize - 2.0f,
                    (float)map.tileSize - 2.0f
                };
                SDL_RenderDrawRectF(ren, &sRect);
                SDL_SetRenderDrawColor(ren, 255, 120, 90, 220);
                SDL_FRect fRect{
                    finish.x * (float)map.tileSize - camX + 1.0f,
                    finish.y * (float)map.tileSize - camY + 1.0f,
                    (float)map.tileSize - 2.0f,
                    (float)map.tileSize - 2.0f
                };
                SDL_RenderDrawRectF(ren, &fRect);
            }
            if (demoState.waypointIndex < demoState.pathTiles.size()) {
                const SDL_Point wp = demoState.pathTiles[demoState.waypointIndex];
                SDL_SetRenderDrawColor(ren, 255, 240, 80, 220);
                SDL_FRect wpRect{
                    wp.x * (float)map.tileSize - camX + 2.0f,
                    wp.y * (float)map.tileSize - camY + 2.0f,
                    (float)map.tileSize - 4.0f,
                    (float)map.tileSize - 4.0f
                };
                SDL_RenderDrawRectF(ren, &wpRect);
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            DrawGameText(ren, 12, 82, 2, "PATH S->F");
        }

        SDL_FRect pr{ player.x - camX, player.y - camY, (float)player.w, (float)player.h };
        if (renderWrapX && !deathSequenceActive) {
            const float wrapW = (float)(map.w * map.tileSize);
            while (pr.x < -wrapW * 0.5f) pr.x += wrapW;
            while (pr.x >  wrapW * 0.5f) pr.x -= wrapW;
        }
        if (renderWrapY && !deathSequenceActive) {
            const float wrapH = (float)(map.h * map.tileSize);
            while (pr.y < -wrapH * 0.5f) pr.y += wrapH;
            while (pr.y >  wrapH * 0.5f) pr.y -= wrapH;
        }
        if (deathSequenceActive) {
            player.anim = ANIM_DEATH;
            pr.x = deathFlight.x; pr.y = deathFlight.y();
        }
        if (fastTravelActiveDir < 0) {
            const std::vector<const Frame*>* seq = &animIdleFrames;
            switch (player.anim) {
                case ANIM_WALK: seq = &animWalkFrames; break;
                case ANIM_JUMP: seq = &animJumpFrames; break;
                case ANIM_FALL: seq = &animFallFrames; break;
                case ANIM_SLIDE: seq = &animCrouchFrames; break;
                case ANIM_SKID: seq = &animSkidFrames; break;
                case ANIM_HURT: seq = &animHurtFrames; break;
                case ANIM_DEATH: seq = &animDeathFrames; break;
                default: seq = &animIdleFrames; break;
            }

            const Frame* renderFramePtr = nullptr;
            int frameCount = (int)seq->size();
            if (frameCount > 0) {
                float fps = animCfg.fps > 0.0f ? animCfg.fps : 20.0f;
                fps = std::max(20.0f, fps);
                int idx = (int)(player.animTime * fps) % frameCount;
                renderAnimFrameIndex = idx;
                renderFramePtr = (*seq)[idx];
                if (player.anim == ANIM_IDLE && idx < (int)animCfg.idle.size()) {
                    renderFrameName = animCfg.idle[idx];
                } else if (player.anim == ANIM_WALK && idx < (int)animCfg.walk.size()) {
                    renderFrameName = animCfg.walk[idx];
                } else if (player.anim == ANIM_JUMP && idx < (int)animCfg.jump.size()) {
                    renderFrameName = animCfg.jump[idx];
                } else if (player.anim == ANIM_FALL && idx < (int)animCfg.fall.size()) {
                    renderFrameName = animCfg.fall[idx];
                } else if (player.anim == ANIM_SLIDE && idx < (int)animCfg.crouch.size()) {
                    renderFrameName = animCfg.crouch[idx];
                } else if (player.anim == ANIM_SKID && idx < (int)animCfg.skid.size()) {
                    renderFrameName = animCfg.skid[idx];
                } else if (player.anim == ANIM_HURT && idx < (int)animCfg.hurt.size()) {
                    renderFrameName = animCfg.hurt[idx];
                } else if (player.anim == ANIM_DEATH && idx < (int)animCfg.death.size()) {
                    renderFrameName = animCfg.death[idx];
                }
            }

            const bool useCustomCharacter = !Edition::lite && characterAppearance.enabled;
            if (useCustomCharacter || (playerTex && renderFramePtr)) {
                Uint8 playerAlpha = 255;
                const bool playerFlashing = !deathSequenceActive && (playerInvincibleTimer > 0.0f || player.slideTime > 0.0f);
                if (playerFlashing) {
                    const float phase = (float)(SDL_GetTicksNS() / 1000000000.0) * 14.0f;
                    const float wave = 0.5f + 0.5f * std::sin(phase);
                    playerAlpha = (Uint8)std::clamp((int)std::lround(95.0f + 160.0f * wave), 70, 255);
                }
                if (playerTex) SDL_SetTextureAlphaMod(playerTex, playerAlpha);
                bool flashCaptureAttempted = false, flashCaptureOk = false;
                const float blurStrength = playerFlashing ? (255.0f - playerAlpha) / 160.0f * .9f : 0.0f;
                auto blurBehindPlayer = [&](const SDL_FRect& bounds) {
                    if (blurStrength <= 0.0f || !renderBudgetOpen()) return;
                    // Snapshot once before drawing any visible copy of the
                    // player. Wrap copies reuse it; the sprite itself stays sharp.
                    if (!flashCaptureAttempted) {
                        flashCaptureAttempted = true;
                        flashCaptureOk = playerFlashBackdrop.capture(ren, worldTarget, ModalBackdrop::Profile::TouchControls);
                    }
                    if (flashCaptureOk) playerFlashBackdrop.drawFeatheredRegion(ren, bounds, blurStrength);
                };
                bool hairInputUpdated = false;
                auto drawPlayerFrame = [&](const SDL_Rect& out) {
                    if (useCustomCharacter) {
                        auto pose = CharacterCreator::Pose::Idle;
                        switch (player.anim) {
                            case ANIM_WALK: pose = CharacterCreator::Pose::Run; break;
                            case ANIM_SKID: pose = CharacterCreator::Pose::Skid; break;
                            case ANIM_JUMP: pose = CharacterCreator::Pose::Jump; break;
                            case ANIM_FALL: pose = CharacterCreator::Pose::Fall; break;
                            case ANIM_SLIDE: pose = CharacterCreator::Pose::Slide; break;
                            case ANIM_HURT: pose = CharacterCreator::Pose::Hurt; break;
                            case ANIM_DEATH: pose = CharacterCreator::Pose::Death; break;
                            default: break;
                        }
                        const SDL_FRect destination{(float)out.x, (float)out.y, (float)out.w, (float)out.h};
                        if (!hairInputUpdated) {
                            hairInputUpdated = true;
                            float mouseX = 0, mouseY = 0;
                            const auto mouseButtons = SDL_GetMouseState(&mouseX, &mouseY);
                            int winW = 0, winH = 0, gameX = 0, gameY = 0;
                            SDL_GetWindowSize(win, &winW, &winH);
                            const bool mouseActive = !paused && mainWindowFocused && SDL_GetMouseFocus() == win &&
                                windowToGamePoint((int)mouseX, (int)mouseY, winW, winH, kBaseScreenW, kBaseScreenH, gameX, gameY, 1.0f);
                            float x = gameX / kGameplayZoom;
                            float y = gameY / kGameplayZoom;
                            if (renderWrapX && !deathSequenceActive) x -= std::round((x - out.x - out.w * 0.5f) / (map.w * map.tileSize)) * (map.w * map.tileSize);
                            if (renderWrapY && !deathSequenceActive) y -= std::round((y - out.y - out.h * 0.5f) / (map.h * map.tileSize)) * (map.h * map.tileSize);
                            hairMouse.update(characterParts, characterAppearance, pose, player.facing,
                                {(x - out.x) * 16 / out.w, (y - out.y) * 28 / out.h},
                                (mouseButtons & SDL_BUTTON_LMASK) != 0, mouseActive);
                        }
                        // Hair input above is still processed on a truncated frame.
                        if (!renderBudgetOpen()) return;
                        const auto bounds = CharacterCreator::visualBounds(characterAppearance, destination, pose, player.animTime, &characterParts);
                        if (bounds.x + bounds.w <= 0 || bounds.y + bounds.h <= 0 || bounds.x >= worldViewW || bounds.y >= worldViewH) return;
                        // Uncapped procedural hair can extend far offscreen; keep the blur local to the body.
                        blurBehindPlayer(destination);
                        if (!renderBudgetOpen()) return;
                        CharacterCreator::render(ren, characterAppearance, destination,
                            pose, player.animTime, player.facing, playerAlpha, &characterParts);
                    } else {
                        if (!renderBudgetOpen() || out.x + out.w <= 0 || out.y + out.h <= 0 || out.x >= worldViewW || out.y >= worldViewH) return;
                        blurBehindPlayer({float(out.x), float(out.y), float(out.w), float(out.h)});
                        if (!renderBudgetOpen()) return;
                        renderFrameEx(ren, playerTex, *renderFramePtr, out,
                            player.facing < 0 ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
                    }
                };
                SDL_Rect dst{
                    (int)std::lround(pr.x),
                    (int)std::lround(pr.y),
                    (int)pr.w,
                    (int)pr.h
                };
                if (player.slideTime > 0.0f) {
                    // Reuse the low pose, anchored at the feet, for the slide.
                    dst.h = std::max(1, (int)std::lround(pr.h * 0.65f));
                    dst.y += (int)pr.h - dst.h;
                }
                drawPlayerFrame(dst);
                if (renderWrapY && !deathSequenceActive) {
                    const int wrapH = map.h * map.tileSize;
                    SDL_Rect dstTop = dst;
                    SDL_Rect dstBottom = dst;
                    dstTop.y -= wrapH;
                    dstBottom.y += wrapH;
                    drawPlayerFrame(dstTop);
                    drawPlayerFrame(dstBottom);
                }
                if (renderWrapX && !deathSequenceActive) {
                    const int wrapW = map.w * map.tileSize;
                    SDL_Rect dstLeft = dst;
                    SDL_Rect dstRight = dst;
                    dstLeft.x -= wrapW;
                    dstRight.x += wrapW;
                    drawPlayerFrame(dstLeft);
                    drawPlayerFrame(dstRight);
                }
                if (renderWrapY && renderWrapX && !deathSequenceActive) {
                    const int wrapW = map.w * map.tileSize;
                    const int wrapH = map.h * map.tileSize;
                    SDL_Rect dstTL = dst;
                    SDL_Rect dstTR = dst;
                    SDL_Rect dstBL = dst;
                    SDL_Rect dstBR = dst;
                    dstTL.x -= wrapW; dstTL.y -= wrapH;
                    dstTR.x += wrapW; dstTR.y -= wrapH;
                    dstBL.x -= wrapW; dstBL.y += wrapH;
                    dstBR.x += wrapW; dstBR.y += wrapH;
                    drawPlayerFrame(dstTL);
                    drawPlayerFrame(dstTR);
                    drawPlayerFrame(dstBL);
                    drawPlayerFrame(dstBR);
                }
                if (playerTex) SDL_SetTextureAlphaMod(playerTex, 255);
            } else if (renderBudgetOpen()) {
                SDL_SetRenderDrawColor(ren, 200, 200, 230, 255);
                SDL_RenderFillRectF(ren, &pr);
                SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
                SDL_RenderDrawRectF(ren, &pr);
                if (renderWrapY && !deathSequenceActive) {
                    const float wrapH = (float)(map.h * map.tileSize);
                    SDL_FRect prTop{ pr.x, pr.y - wrapH, pr.w, pr.h };
                    SDL_FRect prBottom{ pr.x, pr.y + wrapH, pr.w, pr.h };
                    SDL_RenderFillRectF(ren, &prTop);
                    SDL_RenderFillRectF(ren, &prBottom);
                    SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
                    SDL_RenderDrawRectF(ren, &prTop);
                    SDL_RenderDrawRectF(ren, &prBottom);
                }
                if (renderWrapX && !deathSequenceActive) {
                    const float wrapW = (float)(map.w * map.tileSize);
                    SDL_FRect prLeft{ pr.x - wrapW, pr.y, pr.w, pr.h };
                    SDL_FRect prRight{ pr.x + wrapW, pr.y, pr.w, pr.h };
                    SDL_RenderFillRectF(ren, &prLeft);
                    SDL_RenderFillRectF(ren, &prRight);
                    SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
                    SDL_RenderDrawRectF(ren, &prLeft);
                    SDL_RenderDrawRectF(ren, &prRight);
                }
                if (renderWrapY && renderWrapX && !deathSequenceActive) {
                    const float wrapW = (float)(map.w * map.tileSize);
                    const float wrapH = (float)(map.h * map.tileSize);
                    SDL_FRect prTL{ pr.x - wrapW, pr.y - wrapH, pr.w, pr.h };
                    SDL_FRect prTR{ pr.x + wrapW, pr.y - wrapH, pr.w, pr.h };
                    SDL_FRect prBL{ pr.x - wrapW, pr.y + wrapH, pr.w, pr.h };
                    SDL_FRect prBR{ pr.x + wrapW, pr.y + wrapH, pr.w, pr.h };
                    SDL_RenderFillRectF(ren, &prTL);
                    SDL_RenderFillRectF(ren, &prTR);
                    SDL_RenderFillRectF(ren, &prBL);
                    SDL_RenderFillRectF(ren, &prBR);
                    SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
                    SDL_RenderDrawRectF(ren, &prTL);
                    SDL_RenderDrawRectF(ren, &prTR);
                    SDL_RenderDrawRectF(ren, &prBL);
                    SDL_RenderDrawRectF(ren, &prBR);
                }
            }
        }

        if (renderBudgetOpen() && player.hasShield && fastTravelActiveDir < 0) {
            const float wrapW = (float)(map.w * map.tileSize), wrapH = (float)(map.h * map.tileSize);
            for (int iy = renderWrapY ? -1 : 0; iy <= (renderWrapY ? 1 : 0); ++iy)
                for (int ix = renderWrapX ? -1 : 0; ix <= (renderWrapX ? 1 : 0); ++ix) {
                    const SDL_FRect fieldPlayer{pr.x + ix * wrapW, pr.y + iy * wrapH, pr.w, pr.h};
                    if (fieldPlayer.x + fieldPlayer.w + 10 < 0 || fieldPlayer.x - 10 > worldViewW ||
                        fieldPlayer.y + fieldPlayer.h + 10 < 0 || fieldPlayer.y - 10 > worldViewH) continue;
                    RenderShieldField(ren, fieldPlayer, (float)((double)SDL_GetTicksNS() / 1000000000.0));
                }
        }
        // Water refracts the completed world, including the player, before the HUD.
        if (renderBudgetOpen() && waterEffectsEnabled) {
            waterEffects.render(ren, worldTarget, map, camX, camY, worldViewW, worldViewH,
                renderWrapX, renderWrapY, (float)((double)SDL_GetTicksNS() / 1000000000.0), &frameDeadline);
            if (renderBudgetOpen() && blocksTex && !blocksFrameList.empty()) {
                SDL_BlendMode previousBlend;
                Uint8 previousAlpha, previousRed, previousGreen, previousBlue;
                SDL_GetTextureBlendMode(blocksTex, &previousBlend);
                SDL_GetTextureAlphaMod(blocksTex, &previousAlpha);
                SDL_GetTextureColorMod(blocksTex, &previousRed, &previousGreen, &previousBlue);
                SDL_SetTextureBlendMode(blocksTex, SDL_BLENDMODE_NONE);
                SDL_SetTextureAlphaMod(blocksTex, 85);
                SDL_SetTextureColorMod(blocksTex, 75, 150, 205);
                waterEffects.compositeOverlay(ren, [&]() {
                    TileRenderPass tilePass(ren);
                    for (int y = tileMinY; y <= tileMaxY && renderBudgetOpen(); ++y) {
                        for (int x = tileMinX; x <= tileMaxX && renderBudgetOpen(); ++x) {
                            if (!WaterVisuals::wet(map, x, y, renderWrapX, renderWrapY)) continue;
                            const int mx = (x % map.w + map.w) % map.w;
                            const int my = (y % map.h + map.h) % map.h;
                            const int sourceId = map.tileIds[my * map.w + mx];
                            const int id = sourceId == 29 ? 41 : sourceId;
                            const Frame* frame = nullptr;
                            const auto tile = tileFrameById.find(id);
                            if (tile != tileFrameById.end()) {
                                const auto found = blocksFrameByName.find(tile->second);
                                if (found != blocksFrameByName.end()) frame = &found->second;
                            }
                            if (!frame && id < (int)blocksFrameById.size()) frame = blocksFrameById[id];
                            if (!frame) continue;
                            // Overlap only internal water joins; keep shores and the
                            // exposed surface aligned with the actual water bounds.
                            const float overlapAbove = WaterVisuals::wet(map, x, y - 1, renderWrapX, renderWrapY) ? 2.0f : 0.0f;
                            const float overlapBelow = WaterVisuals::wet(map, x, y + 1, renderWrapX, renderWrapY) ? 2.0f : 0.0f;
                            const SDL_FRect dst{x * (float)map.tileSize - camX, y * (float)map.tileSize - camY - overlapAbove,
                                (float)map.tileSize, (float)map.tileSize + overlapAbove + overlapBelow};
                            tilePass.draw(blocksTex, *frame, dst);
                        }
                    }
                });
                SDL_SetTextureBlendMode(blocksTex, previousBlend);
                SDL_SetTextureAlphaMod(blocksTex, previousAlpha);
                SDL_SetTextureColorMod(blocksTex, previousRed, previousGreen, previousBlue);
            }
        }

        if (renderBudgetOpen() && !bumperSparks.empty()) {
            SDL_BlendMode previousBlend;
            SDL_GetRenderDrawBlendMode(ren, &previousBlend);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);
            const float wrapW = (float)(map.w * map.tileSize);
            const float wrapH = (float)(map.h * map.tileSize);
            for (const auto& spark : bumperSparks) {
                if (!renderBudgetOpen()) break;
                float px = spark.x - camX;
                float py = spark.y - camY;
                if (renderWrapX) px -= std::floor((px + wrapW * 0.5f) / wrapW) * wrapW;
                if (renderWrapY) py -= std::floor((py + wrapH * 0.5f) / wrapH) * wrapH;
                const float fade = std::clamp(spark.life / spark.maxLife, 0.0f, 1.0f);
                const float size = 1.0f + 2.0f * fade;
                for (int iy = renderWrapY ? -1 : 0; iy <= (renderWrapY ? 1 : 0); ++iy) {
                    for (int ix = renderWrapX ? -1 : 0; ix <= (renderWrapX ? 1 : 0); ++ix) {
                        const float x = px + ix * wrapW, y = py + iy * wrapH;
                        if (x < -12 || y < -12 || x > worldViewW + 12 || y > worldViewH + 12) continue;
                        SDL_SetRenderDrawColor(ren, 255, 180, 65, (Uint8)(210.0f * fade));
                        SDL_RenderLine(ren, x, y, x - spark.vx * 0.025f, y - spark.vy * 0.025f);
                        SDL_SetRenderDrawColor(ren, 255, 245, 195, (Uint8)(255.0f * fade));
                        SDL_FRect core{x - size * 0.5f, y - size * 0.5f, size, size};
                        SDL_RenderFillRectF(ren, &core);
                    }
                }
            }
            SDL_SetRenderDrawBlendMode(ren, previousBlend);
        }

        if (renderBudgetOpen() && !waterParticles.empty()) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            const float wrapW = renderWrapX ? (float)(map.w * map.tileSize) : 0.0f;
            const float wrapH = renderWrapY ? (float)(map.h * map.tileSize) : 0.0f;
            auto renderWaterParticleAt = [&](const WaterParticle& p, float x, float y) {
                if (x < -12.0f || y < -12.0f || x > worldViewW + 12.0f || y > worldViewH + 12.0f) return;
                const float t = std::clamp(p.life / std::max(0.01f, p.maxLife), 0.0f, 1.0f);
                const Uint8 alpha = (Uint8)std::clamp((int)std::lround((p.splash ? 150.0f : 185.0f) * t), 0, 210);
                const float sz = std::max(1.0f, p.size * (p.splash ? (0.7f + 0.7f * (1.0f - t)) : (0.75f + 0.45f * t)));
                SDL_FRect r{x - sz * 0.5f, y - sz * 0.5f, sz, sz};
                if (p.splash) {
                    SDL_SetRenderDrawColor(ren, 140, 215, 255, alpha);
                    SDL_RenderFillRectF(ren, &r);
                    SDL_SetRenderDrawColor(ren, 235, 250, 255, alpha);
                    SDL_RenderLine(ren, x, y, x - p.vx * 0.018f, y - p.vy * 0.018f);
                } else {
                    SDL_SetRenderDrawColor(ren, 200, 240, 255, (Uint8)std::clamp((int)alpha / 3, 18, 80));
                    SDL_RenderFillRectF(ren, &r);
                    SDL_SetRenderDrawColor(ren, 230, 250, 255, alpha);
                    SDL_RenderDrawRectF(ren, &r);
                }
            };
            for (const WaterParticle& p : waterParticles) {
                if (!renderBudgetOpen()) break;
                float px = p.x - camX;
                float py = p.y - camY;
                if (renderWrapX) {
                    while (px < -wrapW * 0.5f) px += wrapW;
                    while (px >  wrapW * 0.5f) px -= wrapW;
                }
                if (renderWrapY) {
                    while (py < -wrapH * 0.5f) py += wrapH;
                    while (py >  wrapH * 0.5f) py -= wrapH;
                }
                for (int iy = renderWrapY ? -1 : 0; iy <= (renderWrapY ? 1 : 0); ++iy)
                    for (int ix = renderWrapX ? -1 : 0; ix <= (renderWrapX ? 1 : 0); ++ix)
                        renderWaterParticleAt(p, px + ix * wrapW, py + iy * wrapH);
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        if (renderBudgetOpen() && spikeImpact.remaining > 0) {
            const float fade = spikeImpact.remaining / spikeImpact.duration;
            const float age = 1.0f - fade;
            const float radius = 3.0f + age * (spikeImpact.fatal ? 30.0f : 22.0f);
            const int sparks = spikeImpact.fatal ? 10 : 7;
            const float wrapW = (float)(map.w * map.tileSize);
            const float wrapH = (float)(map.h * map.tileSize);
            float px = spikeImpact.x - camX, py = spikeImpact.y - camY;
            if (renderWrapX) px -= std::floor((px + wrapW * 0.5f) / wrapW) * wrapW;
            if (renderWrapY) py -= std::floor((py + wrapH * 0.5f) / wrapH) * wrapH;
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);
            SDL_SetRenderDrawColor(ren, 255, spikeImpact.fatal ? 170 : 225, 115, (Uint8)(230 * fade));
            for (int iy = renderWrapY ? -1 : 0; iy <= (renderWrapY ? 1 : 0); ++iy)
                for (int ix = renderWrapX ? -1 : 0; ix <= (renderWrapX ? 1 : 0); ++ix) {
                    const float cx = px + ix * wrapW, cy = py + iy * wrapH;
                    for (int spark = 0; spark < sparks; ++spark) {
                        const float angle = spark * 6.2831853f / sparks - 1.5707963f;
                        const float dx = std::cos(angle), dy = std::sin(angle);
                        const float tail = std::max(0.0f, radius - 3.0f - 4.0f * fade);
                        SDL_RenderLine(ren, cx + dx * tail, cy + dy * tail,
                            cx + dx * radius, cy + dy * radius);
                    }
                    if (age < 0.3f) {
                        SDL_FRect flash{cx - 2, cy - 2, 4, 4};
                        SDL_RenderFillRect(ren, &flash);
                    }
                }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        SDL_SetRenderScale(ren, 1.0f, 1.0f);
        SDL_SetRenderTarget(ren, gameTarget);
        if (paused || pauseMenuAnim > 0.001f) CancelNativeTextOverlay(ren);
        else BeginNativeTextOverlay(ren, kBaseScreenW, kBaseScreenH, nativeTextPresentDst);
        SDL_Rect worldDst{0, 0, screenW, screenH};
        // Always composite the cleared world, even if a deadline stopped a pass.
        // Tint the scene in time period 3; HUD and menus stay neutral.
        if (levelManager.timeId() == 3) SDL_SetTextureColorMod(worldTarget, 255, 50, 50);
        SDL_RenderTexture(ren, worldTarget, nullptr, &worldDst);
        SDL_SetTextureColorMod(worldTarget, 255, 255, 255);

        // Only glass touch buttons need a scene blur; text HUD/FPS never
        // allocate or refresh one. Sample before any HUD is painted.
        const bool wantsTouchBackdrop = !paused && (hasTouchScreenDevice || showTouchPauseButton);
        if (wantsTouchBackdrop && renderBudgetOpen())
            touchControlBackdrop.capture(ren,gameTarget,ModalBackdrop::Profile::TouchControls);
        else if (!wantsTouchBackdrop) touchControlBackdrop.reset();

        // Optional HUD: stop at a safe stage boundary when the deadline expires.
        do {
        if (!renderBudgetOpen()) break;
        // HUD: coin/timer/score
        int hudSeconds = levelCompleteActive ? levelCompleteSnapshotSeconds : (int)levelTimerSeconds;
        int mins = hudSeconds / 60;
        int secs = hudSeconds % 60;
        std::ostringstream timerText;
        timerText << mins << "," << std::setw(2) << std::setfill('0') << secs;
        const int hudScale = 4;
        const int uiEdgeOffset = UiScale::clampEdgePadding(uiEdgePadding);
        const int hudLeftX = 32 + uiEdgeOffset;
        const int hudValueX = hudLeftX + std::max({MeasureTextWidth(hudScale,"COINS"),MeasureTextWidth(hudScale,"SCORE"),MeasureTextWidth(hudScale,"LIVES")}) + 24;
        const int hudTopY = 32 + uiEdgeOffset;
        const int hudLineGap = std::max(24,MeasureTextHeight(hudScale)+12);
        const int hudBottomMargin = std::max(32,MeasureTextHeight(hudScale)+16) + uiEdgeOffset;
        const int hudSlideOutX = -(int)std::lround(levelCompleteUiLerp * 520.0f);
        const int hudBottomLimit=hasTouchScreenDevice ? int(touchLeftBtn.y)-16 : screenH-uiEdgeOffset;
        const auto slimHudLayout=SlimGameplay::hudLayout(screenW,screenH,UiScale::preferences,
            Edition::scoresEnabled?3:2,levelCompleteUiLerp,hudBottomLimit);
        if(slimGameplayHud) {
            SlimGameplay::stats(ren,slimHudLayout,levelManager.coinCount(),timerText.str(),
                Edition::scoresEnabled,std::to_string(scoreCount),livesSystemEnabled,livesCount);
        } else {
            DrawGameText(ren, hudLeftX + hudSlideOutX, hudTopY, hudScale, "COINS");
            DrawGameText(ren, hudValueX + hudSlideOutX, hudTopY, hudScale, std::to_string(levelManager.coinCount()));
            DrawGameText(ren, hudLeftX + hudSlideOutX, hudTopY + hudLineGap, hudScale, "TIME");
            DrawGameText(ren, hudValueX + hudSlideOutX, hudTopY + hudLineGap, hudScale, timerText.str());
            if (Edition::scoresEnabled) {
                DrawGameText(ren, hudLeftX + hudSlideOutX, hudTopY + hudLineGap * 2, hudScale, "SCORE");
                DrawGameText(ren, hudValueX + hudSlideOutX, hudTopY + hudLineGap * 2, hudScale, std::to_string(scoreCount));
            }

        } // Original counters

        if (!renderBudgetOpen()) break;
        if ((player.inWater || player.drownTimer > 0.0f) && !player.freeMove &&
            fastTravelActiveDir < 0 && !deathSequenceActive && !levelCompleteActive) {
            const float airSeconds = std::clamp(Player::kUnderwaterAirSeconds - player.drownTimer,
                0.0f, Player::kUnderwaterAirSeconds);
            const float fraction = airSeconds / Player::kUnderwaterAirSeconds;
            const int barWidth = 240, barHeight = 16;
            const int barX = (screenW - barWidth) / 2;
            const int barY = hudTopY + 32;
            const std::string airLabel = "AIR " + std::to_string((int)std::ceil(airSeconds)) + "s";
            const SDL_Color color = airSeconds <= 5 ? SDL_Color{255, 85, 75, 255} :
                airSeconds <= 15 ? SDL_Color{255, 195, 75, 255} : SDL_Color{100, 220, 255, 255};
            if(slimGameplayHud) {
                SlimGameplay::air(ren,slimHudLayout,airLabel,fraction,color);
            } else {
                DrawTextColored(ren, (screenW - MeasureTextWidth(2, airLabel)) / 2, hudTopY, 2, airLabel, color);
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, 12, 22, 36, 220);
                SDL_Rect background{barX - 2, barY - 2, barWidth + 4, barHeight + 4};
                SDL_RenderFillRect(ren, &background);
                SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
                SDL_Rect fill{barX, barY, (int)std::lround(barWidth * fraction), barHeight};
                if (fill.w > 0) SDL_RenderFillRect(ren, &fill);
                SDL_SetRenderDrawColor(ren, 210, 235, 255, 220);
                SDL_RenderDrawRect(ren, &background);
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            } // Original air gauge
        }

        if (!renderBudgetOpen()) break;
        if (!slimGameplayHud && livesSystemEnabled) {
            // HUD: lives counter (bottom-left).
            DrawGameText(ren, hudLeftX + hudSlideOutX, screenH - hudBottomMargin, hudScale, "LIVES");
            DrawGameText(ren, hudValueX + hudSlideOutX, screenH - hudBottomMargin, hudScale, std::to_string(livesCount));
        }
        if (!renderBudgetOpen()) break;
        if (paused || pauseMenuAnim > 0.001f) {
            const float pauseEase = pauseMenuAnim * pauseMenuAnim * (3.0f - 2.0f * pauseMenuAnim);
            const float pauseButtonT = std::clamp((pauseEase - kPauseButtonFadeDelay) / (1.0f - kPauseButtonFadeDelay), 0.0f, 1.0f);
            const Uint8 pauseOverlayAlpha = (Uint8)std::clamp((int)std::lround(180.0f * pauseEase), 0, 180);
            const Uint8 pausePanelAlpha = (Uint8)std::clamp((int)std::lround(255.0f * pauseEase), 0, 255);
            const Uint8 pauseButtonAlpha = (Uint8)std::clamp((int)std::lround(255.0f * pauseButtonT), 0, 255);
            const int pauseSlideY = -(int)std::lround((1.0f - pauseEase) * (float)screenH * 0.55f);
            const float pauseBaseScale=UiScale::menuScreenMultiplier(screenW,screenH);
            const auto pauseWindow=UiScale::fixedWindow(screenW,screenH,400,280,pauseBaseScale,
                UiScale::multiplier(uiScalePercent)*pauseBaseScale,uiEdgePadding+12,uiMenuPadding);
            const float uiButtonScale=pauseWindow.contentScale;
            ScopedTextScale pauseText(uiButtonScale);
            auto scaleRectCentered = [&](const SDL_Rect& in) -> SDL_Rect {
                return UiScale::scaleRectCentered(in, uiButtonScale);
            };
            const bool transparentPause=UnifiedMenu::enabled();
            if (pauseBackdrop.capture(ren,gameTarget,transparentPause?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal,transparentPause) && !transparentPause)
                pauseBackdrop.draw(ren,pausePanelAlpha);
            BeginNativeTextOverlay(ren, kBaseScreenW, kBaseScreenH, nativeTextPresentDst);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            if (!transparentPause) {
                SDL_SetRenderDrawColor(ren, 10, 10, 14, pauseOverlayAlpha);
                SDL_Rect overlay{0, 0, screenW, screenH};
                SDL_RenderFillRect(ren, &overlay);
            }

            UnifiedMenu::ScopedSkin pauseSkin(ren,&pauseBackdrop);
            bool hasPanel = pauseTex && pauseFrames.count(pauseMenuScript.text("panel_sprite")) != 0;
            bool hasContinue = pauseTex && pauseFrames.count(pauseMenuScript.control("resume").sprite) != 0;
            bool hasRestart = pauseTex && pauseFrames.count(pauseMenuScript.control("restart").sprite) != 0;
            bool hasExit = pauseTex && pauseFrames.count(pauseMenuScript.control("quit").sprite) != 0;

            if (hasPanel && hasContinue && hasRestart && hasExit) {
                const Frame& panelFrame = pauseFrames[pauseMenuScript.text("panel_sprite")];
                const int panelWidth=(int)pauseMenuScript.number("panel_width");
                const int panelHeight=(int)pauseMenuScript.number("panel_height");
                SDL_Rect panelDst = scaleRectCentered(SDL_Rect{
                    screenW / 2 - panelWidth / 2,
                    screenH / 2 - panelHeight / 2,
                    panelWidth,
                    panelHeight
                });
                panelDst.y += pauseSlideY;
                SDL_SetTextureAlphaMod(pauseTex, pausePanelAlpha);
                auto fixedPanel=UiScale::fixedWindow(screenW,screenH,panelWidth,panelHeight,pauseBaseScale,uiButtonScale,uiEdgePadding+12,uiMenuPadding).frame;
                fixedPanel.y+=pauseSlideY;
                if (UnifiedMenu::enabled()) {
                    UnifiedMenu::window(ren,fixedPanel,pausePanelAlpha);
                    DrawTextColored(ren,screenW/2-MeasureTextWidth(3,pauseMenuScript.title)/2,
                        panelDst.y+std::max(1,(int)std::lround(22.f*uiButtonScale)),3,pauseMenuScript.title,
                        UnifiedMenu::faded(UnifiedMenu::textColor,pausePanelAlpha));
                } else renderFrame(ren,pauseTex,panelFrame,fixedPanel);
                SDL_SetTextureAlphaMod(pauseTex, pauseButtonAlpha);

                const Frame& continueFrame = pauseFrames[pauseMenuScript.control("resume").sprite];
                const Frame& restartFrame = pauseFrames[pauseMenuScript.control("restart").sprite];
                const Frame& exitFrame = pauseFrames[pauseMenuScript.control("quit").sprite];

                const float actionButtonScale = uiButtonScale * pauseMenuScript.number("button_scale");
                int contW = std::max(1, (int)std::lround((continueFrame.rotated ? continueFrame.rect.h : continueFrame.rect.w) * actionButtonScale));
                int contH = std::max(1, (int)std::lround((continueFrame.rotated ? continueFrame.rect.w : continueFrame.rect.h) * actionButtonScale));
                int restartW = std::max(1, (int)std::lround((restartFrame.rotated ? restartFrame.rect.h : restartFrame.rect.w) * actionButtonScale));
                int restartH = std::max(1, (int)std::lround((restartFrame.rotated ? restartFrame.rect.w : restartFrame.rect.h) * actionButtonScale));
                int exitW = std::max(1, (int)std::lround((exitFrame.rotated ? exitFrame.rect.h : exitFrame.rect.w) * actionButtonScale));
                int exitH = std::max(1, (int)std::lround((exitFrame.rotated ? exitFrame.rect.w : exitFrame.rect.h) * actionButtonScale));

                int spacing = std::max(8, (int)std::lround(18.0f * actionButtonScale));
                const int settingsSize = std::max({contH, restartH, exitH});
                int totalW = settingsSize + contW + restartW + exitW + spacing * 3;
                int startX = screenW / 2 - totalW / 2;
                int centerY = panelDst.y + (int)std::lround(pauseMenuScript.number("controls_top") * uiButtonScale) + settingsSize / 2;

                pauseBtnSettings = {startX, centerY - settingsSize / 2, settingsSize, settingsSize};
                startX += settingsSize + spacing;
                SDL_Rect contDst{startX, centerY - contH / 2, contW, contH};
                SDL_Rect restartDst{startX + contW + spacing, centerY - restartH / 2, restartW, restartH};
                SDL_Rect exitDst{startX + contW + spacing + restartW + spacing, centerY - exitH / 2, exitW, exitH};
                pauseBtnContinue = contDst;
                pauseBtnRestart = restartDst;
                pauseBtnExit = exitDst;

                contDst = pauseButtonAnimations.drawRect(0, contDst, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0), win, screenW, screenH);
                restartDst = pauseButtonAnimations.drawRect(1, restartDst, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1), win, screenW, screenH);
                exitDst = pauseButtonAnimations.drawRect(2, exitDst, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2), win, screenW, screenH);
                if (UnifiedMenu::enabled()) {
                    UnifiedMenu::tile(ren,contDst,UnifiedMenu::Icon::Play,pauseMenuScript.control("resume").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0),pauseButtonAlpha);
                    UnifiedMenu::tile(ren,restartDst,UnifiedMenu::Icon::Refresh,pauseMenuScript.control("restart").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1),pauseButtonAlpha);
                    UnifiedMenu::tile(ren,exitDst,UnifiedMenu::Icon::Close,pauseMenuScript.control("quit").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2),pauseButtonAlpha);
                    SDL_SetTextureAlphaMod(pauseTex,255);
                } else {
                renderFrame(ren, pauseTex, continueFrame, contDst);
                renderFrame(ren, pauseTex, restartFrame, restartDst);
                renderFrame(ren, pauseTex, exitFrame, exitDst);

                SDL_SetTextureAlphaMod(pauseTex, 255);

                SDL_SetRenderDrawColor(ren, 255, 255, 255, (Uint8)std::clamp((int)std::lround(200.0f * pauseButtonT), 0, 200));
                SDL_Rect highlight = ((UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0)) ? contDst : ((UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1) ? restartDst : exitDst);
                if (UiHoverInput::allowsKeyboardSelection() && pauseSelection < 3) SDL_RenderDrawRect(ren, &highlight);
                }
            } else {
                SDL_Rect panel = scaleRectCentered(SDL_Rect{screenW / 2 - (int)pauseMenuScript.number("fallback_width") / 2, screenH / 2 - (int)pauseMenuScript.number("fallback_height") / 2, (int)pauseMenuScript.number("fallback_width"), (int)pauseMenuScript.number("fallback_height")});
                panel.y += pauseSlideY;
                auto outerPause=UiScale::fixedWindow(screenW,screenH,int(pauseMenuScript.number("fallback_width")),int(pauseMenuScript.number("fallback_height")),pauseBaseScale,uiButtonScale,uiEdgePadding+12,uiMenuPadding).frame;
                outerPause.y+=pauseSlideY;
                if (UnifiedMenu::enabled()) UnifiedMenu::window(ren,outerPause,pausePanelAlpha);
                else {
                SDL_SetRenderDrawColor(ren, 30, 30, 38, (Uint8)std::clamp((int)std::lround(230.0f * pauseEase), 0, 230));
                SDL_RenderFillRect(ren, &outerPause);
                SDL_SetRenderDrawColor(ren, 80, 90, 110, pausePanelAlpha);
                SDL_RenderDrawRect(ren, &outerPause);
                }

                SDL_SetRenderDrawColor(ren, 230, 230, 230, pausePanelAlpha);
                DrawTextColored(ren, screenW / 2 - MeasureTextWidth(3, pauseMenuScript.title) / 2, panel.y + (int)std::lround(22.0f * uiButtonScale), 3, pauseMenuScript.title, SDL_Color{255, 255, 255, pausePanelAlpha});

                const int buttonW = std::max(1, (int)std::lround(pauseMenuScript.number("fallback_button_width") * uiButtonScale));
                const int buttonH = std::max(1, (int)std::lround(pauseMenuScript.number("fallback_button_height") * uiButtonScale));
                const int gap = std::max(4, (int)std::lround(pauseMenuScript.number("fallback_button_gap") * uiButtonScale));
                const int startX = screenW / 2 - (buttonH + 3 * buttonW + 3 * gap) / 2;
                const int buttonY = panel.y + (int)std::lround(pauseMenuScript.number("fallback_controls_top") * uiButtonScale);
                pauseBtnSettings = {startX, buttonY, buttonH, buttonH};
                SDL_Rect resumeBtn{startX + buttonH + gap, buttonY, buttonW, buttonH};
                SDL_Rect restartBtn{resumeBtn.x + buttonW + gap, buttonY, buttonW, buttonH};
                SDL_Rect quitBtn{restartBtn.x + buttonW + gap, buttonY, buttonW, buttonH};
                const int labelLineH = MeasureTextHeight(1);
                pauseBtnContinue = resumeBtn;
                pauseBtnRestart = restartBtn;
                pauseBtnExit = quitBtn;
                resumeBtn = pauseButtonAnimations.drawRect(0, resumeBtn, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0), win, screenW, screenH);
                restartBtn = pauseButtonAnimations.drawRect(1, restartBtn, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1), win, screenW, screenH);
                quitBtn = pauseButtonAnimations.drawRect(2, quitBtn, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2), win, screenW, screenH);

                if (UnifiedMenu::enabled()) {
                    UnifiedMenu::tile(ren,resumeBtn,UnifiedMenu::Icon::Play,pauseMenuScript.control("resume").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0),pauseButtonAlpha);
                    UnifiedMenu::tile(ren,restartBtn,UnifiedMenu::Icon::Refresh,pauseMenuScript.control("restart").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1),pauseButtonAlpha);
                    UnifiedMenu::tile(ren,quitBtn,UnifiedMenu::Icon::Close,pauseMenuScript.control("quit").label,(UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2),pauseButtonAlpha);
                } else {
                SDL_SetRenderDrawColor(ren, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0) ? 70 : 45, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0) ? 120 : 70, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 0) ? 170 : 90, pauseButtonAlpha);
                SDL_RenderFillRect(ren, &resumeBtn);
                SDL_SetRenderDrawColor(ren, 200, 200, 200, pauseButtonAlpha);
                DrawTextColored(ren, resumeBtn.x + (resumeBtn.w - MeasureTextWidth(1, pauseMenuScript.control("resume").label)) / 2, resumeBtn.y + (resumeBtn.h - labelLineH) / 2, 1, pauseMenuScript.control("resume").label, SDL_Color{255, 255, 255, pauseButtonAlpha});

                SDL_SetRenderDrawColor(ren, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1) ? 70 : 45, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1) ? 120 : 70, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 1) ? 170 : 90, pauseButtonAlpha);
                SDL_RenderFillRect(ren, &restartBtn);
                SDL_SetRenderDrawColor(ren, 200, 200, 200, pauseButtonAlpha);
                DrawTextColored(ren, restartBtn.x + (restartBtn.w - MeasureTextWidth(1, pauseMenuScript.control("restart").label)) / 2, restartBtn.y + (restartBtn.h - labelLineH) / 2, 1, pauseMenuScript.control("restart").label, SDL_Color{255, 255, 255, pauseButtonAlpha});

                SDL_SetRenderDrawColor(ren, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2) ? 120 : 70, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2) ? 70 : 50, (UiHoverInput::allowsKeyboardSelection() && pauseSelection == 2) ? 70 : 60, pauseButtonAlpha);
                SDL_RenderFillRect(ren, &quitBtn);
                SDL_SetRenderDrawColor(ren, 200, 200, 200, pauseButtonAlpha);
                DrawTextColored(ren, quitBtn.x + (quitBtn.w - MeasureTextWidth(1, pauseMenuScript.control("quit").label)) / 2, quitBtn.y + (quitBtn.h - labelLineH) / 2, 1, pauseMenuScript.control("quit").label, SDL_Color{255, 255, 255, pauseButtonAlpha});
                }
            }

            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            const auto settingsDraw = pauseButtonAnimations.drawRect(3, pauseBtnSettings, UiHoverInput::allowsKeyboardSelection() && pauseSelection == 3, win, screenW, screenH);
            auto buttonFrame = pauseFrames.find(pauseMenuScript.control("settings").sprite);
            if (buttonFrame == pauseFrames.end()) buttonFrame = pauseFrames.find(pauseMenuScript.control("settings").sprite + ".png");
            if (UnifiedMenu::enabled()) {
                UnifiedMenu::tile(ren,settingsDraw,UnifiedMenu::Icon::Settings,"SETTINGS",UiHoverInput::allowsKeyboardSelection()&&pauseSelection==3,pauseButtonAlpha);
            } else if (pauseTex && buttonFrame != pauseFrames.end()) {
                SDL_SetTextureAlphaMod(pauseTex, pauseButtonAlpha);
                renderFrame(ren, pauseTex, buttonFrame->second, settingsDraw);
                SDL_SetTextureAlphaMod(pauseTex, 255);
            } else {
                SDL_SetRenderDrawColor(ren, 75, 85, 110, pauseButtonAlpha);
                SDL_RenderFillRect(ren, &settingsDraw);
                DrawTextColored(ren, settingsDraw.x + (settingsDraw.w - MeasureTextWidth(2, pauseMenuScript.control("settings").label)) / 2,
                    settingsDraw.y + (settingsDraw.h - MeasureTextHeight(2)) / 2, 2, pauseMenuScript.control("settings").label, SDL_Color{255,255,255,pauseButtonAlpha});
            }
            const int audioBottom=std::max({pauseBtnContinue.y+pauseBtnContinue.h,pauseBtnRestart.y+pauseBtnRestart.h,
                                            pauseBtnExit.y+pauseBtnExit.h,pauseBtnSettings.y+pauseBtnSettings.h});
            pauseAudioSliders.layout(screenW,screenH,audioBottom-pauseSlideY,std::clamp(uiButtonScale,0.5f,1.5f),pauseSlideY);
            pauseAudioSliders.draw(ren,pauseButtonAnimations,win,screenW,screenH,musicVolume,sfxVolume,
                                   UiHoverInput::allowsKeyboardSelection()?pauseSelection:-1,pauseButtonAlpha);
        } else pauseBackdrop.reset();
        if (!renderBudgetOpen()) break;
        if (levelCompleteUiLerp > 0.001f) {
            const int centerY = screenH / 2;
            auto completeSlideInXForY = [&](int y) -> int {
                const float yBias = std::abs((float)(y - centerY)) * 0.45f;
                const float base = (float)screenW + 120.0f + yBias;
                return (int)std::lround((1.0f - levelCompleteUiLerp) * base);
            };
            const std::string titleTop = "DIRK HAS";
            std::string titleBottom = std::string("PASSED AREA ") + std::to_string(levelCompleteAreaId);
            const int titleScale = 6;
            int topW = MeasureTextWidth(titleScale, titleTop);
            int bottomW = MeasureTextWidth(titleScale, titleBottom);
            const int titleTopY = std::max(uiEdgeOffset+uiMenuPadding,centerY - 260);
            const int titleBottomY = titleTopY + MeasureTextHeight(titleScale)+8;
            DrawGameText(ren, screenW / 2 - topW / 2 + completeSlideInXForY(titleTopY), titleTopY, titleScale, titleTop);
            DrawGameText(ren, screenW / 2 - bottomW / 2 + completeSlideInXForY(titleBottomY), titleBottomY, titleScale, titleBottom);

            if (Edition::scoresEnabled) {
                const int bonusScale = 4;
                const int bonusLineGap = MeasureTextHeight(bonusScale)+8;
                const int bonusStartY = std::max(centerY - 100,titleBottomY+MeasureTextHeight(titleScale)+16);
                const std::string bonusLine1 = std::string("COIN BONUS: ") + std::to_string(completionTally.remainingCoins());
                const std::string bonusLine2 = std::string("TIME BONUS: ") + std::to_string(completionTally.remainingTime());
                const std::string bonusLine3 = std::string("TOTAL SCORE: ") + std::to_string(completionTally.totalAwarded());
                DrawGameText(ren, screenW / 2 - MeasureTextWidth(bonusScale, bonusLine1) / 2 + completeSlideInXForY(bonusStartY), bonusStartY, bonusScale, bonusLine1);
                DrawGameText(ren, screenW / 2 - MeasureTextWidth(bonusScale, bonusLine2) / 2 + completeSlideInXForY(bonusStartY + bonusLineGap), bonusStartY + bonusLineGap, bonusScale, bonusLine2);
                DrawGameText(ren, screenW / 2 - MeasureTextWidth(bonusScale, bonusLine3) / 2 + completeSlideInXForY(bonusStartY + bonusLineGap * 2), bonusStartY + bonusLineGap * 2, bonusScale, bonusLine3);
            }
        }
        if (!renderBudgetOpen()) break;
        if (showFpsCounter) {
            const int edge=UiScale::safePadding(screenW,screenH,20+uiEdgeOffset);
            const int top=showTouchPauseButton&&!paused ?
                std::max(edge,int(std::ceil(touchPauseButton.y+touchPauseButton.h))+8):edge;
            const int width=std::max(0,(screenW-2*edge)/3);
            // Do not cover the center air meter or mobile controls.
            const int bottom=std::min(screenH-edge,hudBottomLimit);
            const auto card=FpsCounter::layout({screenW-edge-width,top,width,std::max(0,bottom-top)},
                UiScale::menuScreenMultiplier(screenW,screenH)*UiScale::multiplier(uiScalePercent),
                uiMenuPadding,FpsCounter::rows(fpsCounterMode,true));
            FpsCounter::draw(ren,card,fpsCounterMode,updateFpsDisplayValue,renderFpsDisplayValue,true);
        }
        if (!renderBudgetOpen()) break;
        if (demoState.enabled) {
            DrawGameText(ren, 12, 10, 2, "DEMO");
        }
        if (replayRecorder.enabled) {
            DrawGameText(ren, 12, 34, 2, "REC");
        }
        if (replayPlayback.active) {
            DrawGameText(ren, 12, 58, 2, "PBK");
        }
        if (!renderBudgetOpen()) break;
        if (replayRecorder.enabled && replayRecorder.out.is_open()) {
            try {
                const bool* keys = SDL_GetKeyboardState(nullptr);
                nlohmann::json frame;
                frame["type"] = "frame";
                frame["i"] = replayRecorder.frameIndex++;
                frame["ticks_ns"] = (uint64_t)SDL_GetTicksNS();
                frame["dt"] = dt;
                frame["paused"] = paused;
                frame["level_timer"] = levelTimerSeconds;
                frame["level_path"] = levelManager.levelPath();
                frame["world"] = levelManager.worldId();
                frame["area"] = levelManager.levelPartId();
                frame["cam"] = {{"x", camX}, {"y", camY}};
                frame["player"] = {
                    {"x", player.x}, {"y", player.y},
                    {"w", player.w}, {"h", player.h},
                    {"vx", player.vx}, {"vy", player.vy},
                    {"on_ground", player.onGround},
                    {"in_water", player.inWater},
                    {"has_shield", player.hasShield},
                    {"facing", player.facing},
                    {"free_move", player.freeMove},
                    {"anim", player.anim},
                    {"anim_name", debugAnimName},
                    {"anim_time", player.animTime},
                    {"frame_index", renderAnimFrameIndex},
                    {"frame_name", renderFrameName},
                    {"jump_held", player.jumpHeld},
                    {"jump_ascent", player.jumpAscent},
                    {"jump_hold_time", player.jumpHoldTime},
                    {"jump_was_down", player.jumpWasDown},
                    {"jump_buffer_time", player.jumpBufferTime},
                    {"slide_time", player.slideTime},
                    {"slide_direction", player.slideDirection},
                    {"slide_was_down", player.slideWasDown}
                };
                frame["input_map"] = {
                    {"touch_move", replayInput.touchMove},
                    {"touch_down", replayInput.touchDown},
                    {"touch_jump", replayInput.touchJump},
                    {"gamepad_move", replayInput.gamepadMove},
                    {"gamepad_down", replayInput.gamepadDown},
                    {"gamepad_jump", replayInput.gamepadJump},
                    {"gamepad_free_move", replayInput.gamepadFreeMove},
                    {"input_move", replayInput.inputMove},
                    {"input_down", replayInput.inputDown},
                    {"force_right_movement", replayInput.forceRightMovement},
                    {"fast_travel_enabled", replayInput.fastTravelEnabled},
                    {"demo_enabled", replayInput.demoEnabled},
                    {"keyboard", {
                        {"left", keys[keybinds.moveLeft] || keys[SDL_SCANCODE_LEFT]},
                        {"right", keys[keybinds.moveRight] || keys[SDL_SCANCODE_RIGHT]},
                        {"up", keys[keybinds.jump] || keys[SDL_SCANCODE_UP]},
                        {"down", keys[keybinds.moveDown] || keys[SDL_SCANCODE_DOWN]},
                        {"jump", keys[keybinds.jump]},
                        {"shift", keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]}
                    }}
                };
                replayRecorder.out << frame.dump() << "\n";
                if ((replayRecorder.frameIndex % 120) == 0) replayRecorder.out.flush();
            } catch (...) {
                replayRecorder.enabled = false;
            }
        }

        if (!renderBudgetOpen()) break;
        if (showDebugView) {
            // Debug UI (highest render priority)
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 200);
            SDL_Rect dbgPanel{10, 10, 340, 196};
            SDL_RenderFillRect(ren, &dbgPanel);
            SDL_SetRenderDrawColor(ren, 80, 90, 110, 220);
            SDL_RenderDrawRect(ren, &dbgPanel);

            SDL_SetRenderDrawColor(ren, 230, 230, 230, 255);
            DrawGameText(ren, 18, 18, 2, "DEBUG");
            DrawDebugNumber(ren, 18, 36, 2, "PX", (int)player.x);
            DrawDebugNumber(ren, 18, 50, 2, "PY", (int)player.y);
            DrawDebugNumber(ren, 18, 64, 2, "VX", (int)player.vx);
            DrawDebugNumber(ren, 18, 78, 2, "VY", (int)player.vy);
            DrawDebugNumber(ren, 140, 36, 2, "CAMX", (int)camX);
            DrawDebugNumber(ren, 140, 50, 2, "CAMY", (int)camY);
            DrawDebugNumber(ren, 140, 64, 2, "WTR", player.inWater ? 1 : 0);
            DrawDebugNumber(ren, 140, 78, 2, "DRN", (int)(Player::kUnderwaterAirSeconds - player.drownTimer));
            float maxCamX = std::max(0.0f, (float)(map.h * map.tileSize - screenW));
            float maxCamY = std::max(0.0f, (float)(map.w * map.tileSize - screenH));
            DrawDebugNumber(ren, 18, 92, 2, "BW", map.w);
            DrawDebugNumber(ren, 140, 92, 2, "BH", map.h);
            DrawDebugNumber(ren, 18, 106, 2, "CMINX", 0);
            DrawDebugNumber(ren, 140, 106, 2, "CMAXX", (int)maxCamX);
            DrawDebugNumber(ren, 18, 120, 2, "CMINY", 0);
            DrawDebugNumber(ren, 140, 120, 2, "CMAXY", (int)maxCamY);
            DrawDebugNumber(ren, 18, 134, 2, "UFPS", updateFpsDisplay);
            DrawDebugNumber(ren, 140, 134, 2, "RFPS", renderFpsDisplay);
            DrawGameText(ren, 18, 148, 2, std::string("ANIM ") + debugAnimName);
            if (!renderFrameName.empty()) {
                std::string id = renderFrameName;
                if (id.size() > 4 && id.substr(id.size() - 4) == ".png") id.resize(id.size() - 4);
                DrawGameText(ren, 18, 162, 2, std::string("ID ") + id);
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

            // World overlays are drawn on the HUD target, after gameplay zoom.
            SDL_SetRenderDrawColor(ren, 40, 200, 140, 255);
            SDL_FRect bounds{
                -camX * kGameplayZoom,
                -camY * kGameplayZoom,
                (float)(map.w * map.tileSize) * kGameplayZoom,
                (float)(map.h * map.tileSize) * kGameplayZoom
            };
            SDL_RenderDrawRectF(ren, &bounds);

            // Keep tile IDs centered on their displayed blocks at every resolution.
            const float displayedTileSize = map.tileSize * kGameplayZoom;
            const int fitSize = std::max(1, (int)std::floor(displayedTileSize - 4.0f));
            const float textMultiplier = std::clamp(GetTextScaleMultiplier(), 0.5f, 2.0f);
            for (int y = tileMinY; y <= tileMaxY; ++y) {
                for (int x = tileMinX; x <= tileMaxX; ++x) {
                    const int mapX = renderWrapX ? (x % map.w + map.w) % map.w : x;
                    const int mapY = renderWrapY ? (y % map.h + map.h) % map.h : y;
                    if (mapX < 0 || mapX >= map.w || mapY < 0 || mapY >= map.h) continue;
                    const float screenX = (x * map.tileSize - camX) * kGameplayZoom;
                    const float screenY = (y * map.tileSize - camY) * kGameplayZoom;
                    if (screenX + displayedTileSize <= 0 || screenY + displayedTileSize <= 0 ||
                        screenX >= screenW || screenY >= screenH) continue;
                    const std::string idText = std::to_string(map.tileIds[mapY * map.w + mapX]);
                    int idScale = std::max(1, (int)std::floor(displayedTileSize / (14.0f * textMultiplier)));
                    auto textHeight = [&]() {
                        return 10 * std::max(1, (int)std::lround(idScale * textMultiplier));
                    };
                    while (idScale > 1 &&
                           (MeasureTextWidth(idScale, idText) > fitSize || textHeight() > fitSize)) {
                        --idScale;
                    }
                    const int textW = MeasureTextWidth(idScale, idText);
                    const int textX = (int)std::lround(screenX + (displayedTileSize - textW) * 0.5f);
                    const int textY = (int)std::lround(screenY + (displayedTileSize - textHeight()) * 0.5f);
                    DrawGameText(ren, textX, textY, idScale, idText);
                }
            }
        }

        } while (false);

        // The small touch overlay and final target copy are mandatory. Never
        // sample or blur a partially drawn scene after the cutoff.
        ModalBackdrop* touchFrameBackdrop = renderBudgetOpen() ? &touchControlBackdrop : nullptr;
        if (frameDeadline.truncated()) pauseBackdrop.reset();
        if (!paused) {
            const bool showMobileUi = hasTouchScreenDevice;
            if (showMobileUi) {
                auto drawTouchBtn = [&](const SDL_FRect& r, bool active) {
                    if(slimGameplayHud) {
                        UnifiedMenu::ScopedSkin skin(ren,touchFrameBackdrop);
                        UnifiedMenu::button(ren,r,active);
                    } else TouchControlStyle::draw(ren, r, touchFrameBackdrop, active);
                };
                drawTouchBtn(touchLeftBtn, touchLeft);
                drawTouchBtn(touchRightBtn, touchRight);
                drawTouchBtn(touchDownBtn, touchDown);
                drawTouchBtn(touchJumpBtn, touchJump);
                SDL_SetRenderDrawColor(ren, 240, 240, 240, 220);
                int touchLabelScale = std::clamp((int)std::lround(uiSize / 44.0f), 2, 4);
                auto drawBtnLabel = [&](const SDL_FRect& btn, const std::string& text) {
                    if(slimGameplayHud) {
                        const SDL_Rect box{int(btn.x)+6,int(btn.y)+6,std::max(1,int(btn.w)-12),std::max(1,int(btn.h)-12)};
                        SlimGameplay::centered(ren,box,text,touchLabelScale,1.f);
                        return;
                    }
                    int tw = MeasureTextWidth(touchLabelScale, text);
                    int tx = (int)std::lround(btn.x + (btn.w - tw) * 0.5f);
                    int ty = (int)std::lround(btn.y + (btn.h * 0.5f) - (10.0f * touchLabelScale));
                    DrawGameText(ren, tx, ty, touchLabelScale, text);
                };
                drawBtnLabel(touchLeftBtn, "L");
                drawBtnLabel(touchRightBtn, "R");
                drawBtnLabel(touchDownBtn, debugFreeCamera.active ? "DN" : "SLIDE");
                drawBtnLabel(touchJumpBtn, debugFreeCamera.active ? "UP" : "JMP");
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            }
        }

        if (embeddedDetailedDebugger) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_Rect panel{8, 6, kBaseScreenW - 16, std::min(360, kBaseScreenH - 12)};
            SDL_SetRenderDrawColor(ren, 10, 12, 16, 210);
            SDL_RenderFillRect(ren, &panel);
            SDL_SetRenderDrawColor(ren, 180, 200, 230, 220);
            SDL_RenderDrawRect(ren, &panel);

            DrawGameText(ren, 12, 10, 2, "DETAILED DEBUGGER (F5)");
            SDL_Rect tab0{12, 38, 104, 36};
            SDL_Rect tab1{120, 38, 104, 36};
            SDL_Rect tab2{228, 38, 104, 36};
            SDL_Rect tab3{336, 38, 104, 36};
            SDL_Rect tab4{444, 38, 104, 36};
            SDL_Rect tabs[kDetailedDebugTabCount] = {tab0, tab1, tab2, tab3, tab4};
            const char* tabNames[kDetailedDebugTabCount] = {"OVERVIEW", "OBJECTS", "PERF", "PLAYER", "TEXTURES"};
            for (int i = 0; i < kDetailedDebugTabCount; ++i) {
                SDL_SetRenderDrawColor(ren, i == detailedDebugSubmenu ? 70 : 45, 85, 120, i == detailedDebugSubmenu ? 180 : 120);
                SDL_RenderFillRect(ren, &tabs[i]);
                SDL_SetRenderDrawColor(ren, 180, 200, 230, 255);
                SDL_RenderDrawRect(ren, &tabs[i]);
                DrawGameText(ren, tabs[i].x + 8, tabs[i].y + 8, 2, tabNames[i]);
            }
            SDL_Rect closeBtn{500, 8, 52, 24};
            SDL_SetRenderDrawColor(ren, 85, 55, 55, 210);
            SDL_RenderFillRect(ren, &closeBtn);
            SDL_SetRenderDrawColor(ren, 220, 180, 180, 255);
            SDL_RenderDrawRect(ren, &closeBtn);
            DrawGameText(ren, 514, 12, 2, "X");

            int y = 88;
            if (detailedDebugSubmenu == 0) {
                DrawGameText(ren, 12, y, 2, std::string("UFPS/RFPS: ") + FpsCounter::format(updateFpsDisplayValue) + "/" + FpsCounter::format(renderFpsDisplayValue)); y += 20;
                {
                    std::ostringstream frameMs;
                    frameMs << std::fixed << std::setprecision(3) << (dtPrecise * 1000.0);
                    DrawGameText(ren, 12, y, 2, std::string("Frame ms: ") + frameMs.str()); y += 20;
                }
                DrawGameText(ren, 12, y, 2, std::string("Player X/Y: ") + std::to_string((int)player.x) + ", " + std::to_string((int)player.y)); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("Player VX/VY: ") + std::to_string((int)player.vx) + ", " + std::to_string((int)player.vy)); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("OnGround/InWater: ") + (player.onGround ? "1" : "0") + "/" + (player.inWater ? "1" : "0")); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("Objects: ") + std::to_string((int)objects.size())); y += 20;
            } else if (detailedDebugSubmenu == 1) {
                if (objects.empty()) {
                    detailedDebugObjectIndex = 0;
                    DrawGameText(ren, 12, y, 2, "No objects in current level");
                } else {
                    detailedDebugObjectIndex = std::clamp(detailedDebugObjectIndex, 0, (int)objects.size() - 1);
                    SDL_Rect prevBtn{12, 92, 120, 34};
                    SDL_Rect nextBtn{142, 92, 120, 34};
                    SDL_SetRenderDrawColor(ren, 55, 70, 95, 180);
                    SDL_RenderFillRect(ren, &prevBtn);
                    SDL_RenderFillRect(ren, &nextBtn);
                    SDL_SetRenderDrawColor(ren, 180, 200, 230, 255);
                    SDL_RenderDrawRect(ren, &prevBtn);
                    SDL_RenderDrawRect(ren, &nextBtn);
                    DrawGameText(ren, prevBtn.x + 12, prevBtn.y + 7, 2, "PREV");
                    DrawGameText(ren, nextBtn.x + 12, nextBtn.y + 7, 2, "NEXT");
                    y = 134;
                    const ObjectInstance& sel = objects[detailedDebugObjectIndex];
                    DrawGameText(ren, 12, y, 2, std::string("Selected: ") + std::to_string(detailedDebugObjectIndex)); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("ID: ") + sel.id); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("Pos: ") + std::to_string((int)sel.x) + ", " + std::to_string((int)sel.y)); y += 20;
                }
            } else if (detailedDebugSubmenu == 2) {
                {
                    std::ostringstream frameMs;
                    frameMs << std::fixed << std::setprecision(3) << (dtPrecise * 1000.0);
                    DrawGameText(ren, 12, y, 2, std::string("Frame ms: ") + frameMs.str()); y += 20;
                }
                DrawGameText(ren, 12, y, 2, "Target: <16ms (60 FPS)"); y += 20;
                DrawGameText(ren, 12, y, 2, "Use submenu for full perf details on desktop"); y += 20;
            } else if (detailedDebugSubmenu == 3) {
                DrawGameText(ren, 12, y, 2, std::string("Position: ") + std::to_string((int)player.x) + ", " + std::to_string((int)player.y)); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("Velocity: ") + std::to_string((int)player.vx) + ", " + std::to_string((int)player.vy)); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("Facing: ") + (player.facing < 0 ? "LEFT" : "RIGHT")); y += 20;
                DrawGameText(ren, 12, y, 2, std::string("Anim: ") + std::to_string(player.anim)); y += 20;
            } else {
                auto entries = makeTextureInspectorEntries();
                if (entries.empty()) {
                    detailedDebugTextureIndex = 0;
                    DrawGameText(ren, 12, y, 2, "No texture entries");
                } else {
                    detailedDebugTextureIndex = std::clamp(detailedDebugTextureIndex, 0, (int)entries.size() - 1);
                    SDL_Rect prevBtn{12, 92, 120, 34};
                    SDL_Rect nextBtn{142, 92, 120, 34};
                    SDL_SetRenderDrawColor(ren, 55, 70, 95, 180);
                    SDL_RenderFillRect(ren, &prevBtn);
                    SDL_RenderFillRect(ren, &nextBtn);
                    SDL_SetRenderDrawColor(ren, 180, 200, 230, 255);
                    SDL_RenderDrawRect(ren, &prevBtn);
                    SDL_RenderDrawRect(ren, &nextBtn);
                    DrawGameText(ren, prevBtn.x + 12, prevBtn.y + 7, 2, "PREV");
                    DrawGameText(ren, nextBtn.x + 12, nextBtn.y + 7, 2, "NEXT");
                    y = 134;
                    const DebugTextureEntry& sel = entries[detailedDebugTextureIndex];
                    DrawGameText(ren, 12, y, 2, std::string("Selected: ") + std::to_string(detailedDebugTextureIndex + 1) + "/" + std::to_string((int)entries.size())); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("Name: ") + sel.name); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("Loaded: ") + (sel.tex ? "1" : "0")); y += 20;
                    float tw = 0.0f, th = 0.0f;
                    if (sel.tex) SDL_GetTextureSize(sel.tex, &tw, &th);
                    DrawGameText(ren, 12, y, 2, std::string("Texture Size: ") + std::to_string((int)std::lround(tw)) + "x" + std::to_string((int)std::lround(th))); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("Frames: ") + std::to_string(sel.frameCount)); y += 20;
                    DrawGameText(ren, 12, y, 2, std::string("Sample Frame: ") + std::to_string(sel.sampleW) + "x" + std::to_string(sel.sampleH)); y += 20;

                    SDL_Rect previewRect{350, 92, 196, 196};
                    SDL_SetRenderDrawColor(ren, 36, 44, 58, 255);
                    SDL_RenderDrawRect(ren, &previewRect);
                    if (sel.tex && tw > 0.0f && th > 0.0f) {
                        const float fit = std::min((previewRect.w - 8) / tw, (previewRect.h - 8) / th);
                        SDL_Rect dst{
                            previewRect.x + (previewRect.w - (int)std::lround(tw * fit)) / 2,
                            previewRect.y + (previewRect.h - (int)std::lround(th * fit)) / 2,
                            std::max(1, (int)std::lround(tw * fit)),
                            std::max(1, (int)std::lround(th * fit))
                        };
                        SDL_RenderCopy(ren, sel.tex, nullptr, &dst);
                    }
                }
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        if (showTouchPauseButton && !paused && !deathSequenceActive && !levelCompleteActive)
            TouchPauseButton::draw(ren, touchPauseButton, pauseMenuScript.control("pause").label,
                pauseAudioSliders.pauseIcon(), touchFrameBackdrop, slimGameplayHud);

        if (hasTouchScreenDevice && !paused && debugToolsEnabled()) {
            TouchControlStyle::draw(ren, touchCameraBtn, touchFrameBackdrop, debugFreeCamera.active);
            const std::string label=debugFreeCamera.active ? "CAMERA: ON" : "FREE CAMERA";
            const int scale=MeasureTextWidth(2,label)<touchCameraBtn.w-12 ? 2 : 1;
            DrawTextColored(ren,static_cast<int>(touchCameraBtn.x+(touchCameraBtn.w-MeasureTextWidth(scale,label))/2),
                static_cast<int>(touchCameraBtn.y+(touchCameraBtn.h-scale*10)/2),scale,label,{245,250,255,255});
            SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_NONE);
        }
        if (debugFreeCamera.active)
            DrawTextColored(ren,16,16,1,hasTouchScreenDevice ? "FREECAM | Touch L/R/DN/UP to pan | Tap CAMERA to exit" :
                "FREECAM | Ctrl+F10 exit | WASD/arrows pan | Shift fast | Home recenter",{255,230,130,255});
        processAchievementToast(kBaseScreenW, kBaseScreenH, renderBudgetOpen());

        SDL_SetRenderTarget(ren, nullptr);
        SDL_SetRenderDrawColor(ren, 118, 225, 255, 255); // #76e1ff
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, gameTarget, nullptr, &nativeTextPresentDst);
        FlushNativeTextOverlay(ren);
        SDL_RenderPresent(ren);
        IosAppSleep::framePresented();
        {
            const Uint32 presentedAt = SDL_GetTicks();
            const Uint64 presentedAtNs = SDL_GetTicksNS();
            const double presentDeltaSec = (double)(presentedAtNs - lastPresentTicksNs) / 1000000000.0;
            lastPresentTicksNs = presentedAtNs;
            lastPresentTicks = presentedAt;
            renderFpsAccumSec += presentDeltaSec;
            ++renderFpsAccumFrames;
            if (renderFpsAccumSec >= kFpsDisplayUpdatePeriodSec) {
                renderFpsDisplayValue = (renderFpsAccumSec > 0.0) ? (double)renderFpsAccumFrames / renderFpsAccumSec : 0.0;
                if (renderFpsSmoothed <= 0.0) renderFpsSmoothed = renderFpsDisplayValue;
                else renderFpsSmoothed += (renderFpsDisplayValue - renderFpsSmoothed) * 0.35;
                renderFpsDisplayValue = std::max(0.0, renderFpsSmoothed);
                renderFpsDisplay = (int)std::lround(renderFpsDisplayValue);
                renderFpsAccumSec = std::fmod(renderFpsAccumSec, kFpsDisplayUpdatePeriodSec);
                renderFpsAccumFrames = 0;
            }
            // Rendering is independent from the gameplay update cap.
            nextPresentNs = renderFrameStartedNs + FrameRateCaps::renderPeriod(renderFpsCap,powerManagementEnabled,
                                                                       !mainWindowFocused || paused,mainWindowMinimized);
        }
        if (showDetailedDebugger && debugRen && debugWin && !embeddedDetailedDebugger) {
            int dbgW = 0, dbgH = 0;
            SDL_GetWindowSize(debugWin, &dbgW, &dbgH);
            SDL_SetRenderDrawColor(debugRen, 10, 12, 16, 255);
            SDL_RenderClear(debugRen);

            int y = 10;
            DrawGameText(debugRen, 12, y, 2, "DETAILED DEBUGGER (F5)"); y += 24;
            SDL_Rect tab0{12, 38, 104, 36};
            SDL_Rect tab1{120, 38, 104, 36};
            SDL_Rect tab2{228, 38, 104, 36};
            SDL_Rect tab3{336, 38, 104, 36};
            SDL_Rect tab4{444, 38, 104, 36};
            SDL_Rect tabs[kDetailedDebugTabCount] = {tab0, tab1, tab2, tab3, tab4};
            const char* tabNames[kDetailedDebugTabCount] = {"OVERVIEW", "OBJECTS", "PERF", "PLAYER", "TEXTURES"};
            for (int i = 0; i < kDetailedDebugTabCount; ++i) {
                SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(debugRen, i == detailedDebugSubmenu ? 70 : 45, 85, 120, i == detailedDebugSubmenu ? 180 : 120);
                SDL_RenderFillRect(debugRen, &tabs[i]);
                SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(debugRen, 180, 200, 230, 255);
                SDL_RenderDrawRect(debugRen, &tabs[i]);
                DrawGameText(debugRen, tabs[i].x + (tabs[i].w - MeasureTextWidth(2, tabNames[i])) / 2, tabs[i].y + 8, 2, tabNames[i]);
            }
            y = 84;
            const char* submenuNames[kDetailedDebugTabCount] = {"OVERVIEW", "OBJECT INDEX", "PERFORMANCE", "PLAYER STATUS", "TEXTURE INSPECTOR"};
            DrawGameText(debugRen, 12, y, 2, std::string("SUBMENU (F4): ") + submenuNames[detailedDebugSubmenu]); y += 20;
            if (detailedDebugSubmenu == 0) {
                long rssKB = -1, vmKB = -1;
                readProcessMemoryKB(rssKB, vmKB);
                DrawGameText(debugRen, 12, y, 2, std::string("UFPS: ") + FpsCounter::format(updateFpsDisplayValue)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("RFPS: ") + FpsCounter::format(renderFpsDisplayValue)); y += 20;
                {
                    std::ostringstream frameMs;
                    frameMs << std::fixed << std::setprecision(3) << (dtPrecise * 1000.0);
                    DrawGameText(debugRen, 12, y, 2, std::string("Frame ms: ") + frameMs.str()); y += 20;
                }
                DrawGameText(debugRen, 12, y, 2, std::string("Memory RSS MB: ") + (rssKB >= 0 ? std::to_string((int)(rssKB / 1024)) : "N/A")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Memory VM MB: ") + (vmKB >= 0 ? std::to_string((int)(vmKB / 1024)) : "N/A")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Player X/Y: ") + std::to_string((int)player.x) + ", " + std::to_string((int)player.y)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Player VX/VY: ") + std::to_string((int)player.vx) + ", " + std::to_string((int)player.vy)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("OnGround/InWater: ") + (player.onGround ? "1" : "0") + "/" + (player.inWater ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Cam X/Y: ") + std::to_string((int)camX) + ", " + std::to_string((int)camY)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Map W/H: ") + std::to_string(map.w) + " x " + std::to_string(map.h)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("TileSize: ") + std::to_string(map.tileSize)); y += 20;
                const std::string totals = Edition::scoresEnabled
                    ? std::string("Coins/Score/Lives: ") + std::to_string(levelManager.coinCount()) + "/" + std::to_string(scoreCount) + "/" + std::to_string(livesCount)
                    : std::string("Coins/Lives: ") + std::to_string(levelManager.coinCount()) + "/" + std::to_string(livesCount);
                DrawGameText(debugRen, 12, y, 2, totals); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Objects: ") + std::to_string((int)objects.size())); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Level IDs (W/P/T): ") + std::to_string(levelManager.worldId()) + "/" + std::to_string(levelManager.levelPartId()) + "/" + std::to_string(levelManager.timeId())); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("TimeWarpId: ") + std::string(1, levelManager.timeWarpId())); y += 20;
                {
                    const std::vector<int> activeButtons = levelManager.activeButtonWorldAreas();
                    std::string line = "Buttons Active: ";
                    if (activeButtons.empty()) {
                        line += "(none)";
                    } else {
                        for (size_t i = 0; i < activeButtons.size(); ++i) {
                            const int key = activeButtons[i];
                            const int w = key / 10;
                            const int a = key % 10;
                            if (i > 0) line += ", ";
                            line += std::to_string(w) + "." + std::to_string(a);
                        }
                    }
                    DrawGameText(debugRen, 12, y, 2, line); y += 20;
                }
                DrawGameText(debugRen, 12, y, 2, "Button Editor (U/O=World J/L=Area +=Add -=Remove 0=Clear)"); y += 18;
                SDL_Rect worldMinusBtn{};
                SDL_Rect worldPlusBtn{};
                SDL_Rect areaMinusBtn{};
                SDL_Rect areaPlusBtn{};
                SDL_Rect addBtn{};
                SDL_Rect removeBtn{};
                SDL_Rect clearBtn{};
                SDL_Rect worldValueBox{58, kDebugButtonEditorAnchorY, 120, 28};
                SDL_Rect areaValueBox{58, kDebugButtonEditorAnchorY + 34, 120, 28};
                buildDebugButtonEditorRects(
                    kDebugButtonEditorAnchorY,
                    worldMinusBtn, worldPlusBtn,
                    areaMinusBtn, areaPlusBtn,
                    addBtn, removeBtn, clearBtn);
                SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(debugRen, 55, 70, 95, 180);
                SDL_RenderFillRect(debugRen, &worldMinusBtn);
                SDL_RenderFillRect(debugRen, &worldPlusBtn);
                SDL_RenderFillRect(debugRen, &areaMinusBtn);
                SDL_RenderFillRect(debugRen, &areaPlusBtn);
                SDL_RenderFillRect(debugRen, &addBtn);
                SDL_RenderFillRect(debugRen, &removeBtn);
                SDL_RenderFillRect(debugRen, &clearBtn);
                SDL_RenderFillRect(debugRen, &worldValueBox);
                SDL_RenderFillRect(debugRen, &areaValueBox);
                SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(debugRen, 180, 200, 230, 255);
                SDL_RenderDrawRect(debugRen, &worldMinusBtn);
                SDL_RenderDrawRect(debugRen, &worldPlusBtn);
                SDL_RenderDrawRect(debugRen, &areaMinusBtn);
                SDL_RenderDrawRect(debugRen, &areaPlusBtn);
                SDL_RenderDrawRect(debugRen, &addBtn);
                SDL_RenderDrawRect(debugRen, &removeBtn);
                SDL_RenderDrawRect(debugRen, &clearBtn);
                SDL_RenderDrawRect(debugRen, &worldValueBox);
                SDL_RenderDrawRect(debugRen, &areaValueBox);
                DrawGameText(debugRen, worldMinusBtn.x + 14, worldMinusBtn.y + 6, 2, "-");
                DrawGameText(debugRen, worldPlusBtn.x + 14, worldPlusBtn.y + 6, 2, "+");
                DrawGameText(debugRen, areaMinusBtn.x + 14, areaMinusBtn.y + 6, 2, "-");
                DrawGameText(debugRen, areaPlusBtn.x + 14, areaPlusBtn.y + 6, 2, "+");
                DrawGameText(debugRen, addBtn.x + 14, addBtn.y + 8, 2, "ADD");
                DrawGameText(debugRen, removeBtn.x + 6, removeBtn.y + 8, 2, "REMOVE");
                DrawGameText(debugRen, clearBtn.x + 12, clearBtn.y + 8, 2, "CLEAR");
                const std::string worldText = (debugButtonEditField == DebugButtonEditField::World)
                    ? std::string("WORLD: ") + debugButtonEditBuffer + "_"
                    : std::string("WORLD: ") + std::to_string(detailedDebugButtonWorld);
                const std::string areaText = (debugButtonEditField == DebugButtonEditField::Area)
                    ? std::string("AREA: ") + debugButtonEditBuffer + "_"
                    : std::string("AREA: ") + std::to_string(detailedDebugButtonArea);
                DrawGameText(debugRen, worldValueBox.x + 6, worldValueBox.y + 6, 2, worldText);
                DrawGameText(debugRen, areaValueBox.x + 6, areaValueBox.y + 6, 2, areaText);
                y += 104;
                DrawGameText(debugRen, 12, y, 2, std::string("Flags H/P/D/FPS: ") +
                                            (showHitboxes ? "1" : "0") + "/" +
                                            (showPlayerHitbox ? "1" : "0") + "/" +
                                            (showDebugView ? "1" : "0") + "/" +
                                            (showFpsCounter ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Paused/Death/Complete: ") +
                                            (paused ? "1" : "0") + "/" +
                                            (deathSequenceActive ? "1" : "0") + "/" +
                                            (levelCompleteActive ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, "Guideline: target <16ms for 60 FPS"); y += 20;
                DrawGameText(debugRen, 12, y, 2, "Guideline: keep RSS stable during play"); y += 20;
            } else if (detailedDebugSubmenu == 1) {
                if (objects.empty()) {
                    detailedDebugObjectIndex = 0;
                    DrawGameText(debugRen, 12, y, 2, "No objects in current level");
                } else {
                    if (detailedDebugObjectIndex < 0) detailedDebugObjectIndex = 0;
                    if (detailedDebugObjectIndex >= (int)objects.size()) detailedDebugObjectIndex = (int)objects.size() - 1;
                    SDL_Rect prevBtn{12, 92, 120, 34};
                    SDL_Rect nextBtn{142, 92, 120, 34};
                    SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_BLEND);
                    SDL_SetRenderDrawColor(debugRen, 55, 70, 95, 180);
                    SDL_RenderFillRect(debugRen, &prevBtn);
                    SDL_RenderFillRect(debugRen, &nextBtn);
                    SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_NONE);
                    SDL_SetRenderDrawColor(debugRen, 180, 200, 230, 255);
                    SDL_RenderDrawRect(debugRen, &prevBtn);
                    SDL_RenderDrawRect(debugRen, &nextBtn);
                    DrawGameText(debugRen, prevBtn.x + 12, prevBtn.y + 7, 2, "PREV");
                    DrawGameText(debugRen, nextBtn.x + 12, nextBtn.y + 7, 2, "NEXT");
                    y = 134;
                    DrawGameText(debugRen, 12, y, 2, "Use UP/DOWN to select object index"); y += 20;
                    const ObjectInstance& sel = objects[detailedDebugObjectIndex];
                    DrawGameText(debugRen, 12, y, 2, std::string("Selected Index: ") + std::to_string(detailedDebugObjectIndex)); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("ID: ") + sel.id); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Pos X/Y: ") + std::to_string((int)sel.x) + ", " + std::to_string((int)sel.y)); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Screen X/Y: ") + std::to_string((int)(sel.x - camX)) + ", " + std::to_string((int)(sel.y - camY))); y += 24;

                    // Decoded object map from level data.
                    const int mapPanelX = 360;
                    const int mapPanelY = 92;
                    const int mapPanelW = std::max(180, dbgW - mapPanelX - 12);
                    const int mapPanelH = std::max(150, dbgH - mapPanelY - 12);
                    SDL_Rect objMapRect{mapPanelX, mapPanelY, mapPanelW, mapPanelH};
                    SDL_SetRenderDrawColor(debugRen, 36, 44, 58, 255);
                    SDL_RenderDrawRect(debugRen, &objMapRect);
                    DrawGameText(debugRen, mapPanelX + 8, mapPanelY + 8, 2, "OBJECT MAP (DECODED)");

                    const float worldW = std::max(1.0f, (float)(map.w * map.tileSize));
                    const float worldH = std::max(1.0f, (float)(map.h * map.tileSize));
                    const float plotW = (float)(mapPanelW - 16);
                    const float plotH = (float)(mapPanelH - 28);
                    const int plotX = mapPanelX + 8;
                    const int plotY = mapPanelY + 20;

                    SDL_Rect plotRect{plotX, plotY, (int)plotW, (int)plotH};
                    SDL_SetRenderDrawColor(debugRen, 26, 32, 42, 255);
                    SDL_RenderFillRect(debugRen, &plotRect);
                    SDL_SetRenderDrawColor(debugRen, 70, 90, 120, 255);
                    SDL_RenderDrawRect(debugRen, &plotRect);

                    for (int i = 0; i < (int)objects.size(); ++i) {
                        const ObjectInstance& o = objects[i];
                        int px = plotX + (int)std::lround((std::clamp(o.x, 0.0f, worldW) / worldW) * (plotW - 1.0f));
                        int py = plotY + (int)std::lround((std::clamp(o.y, 0.0f, worldH) / worldH) * (plotH - 1.0f));
                        bool selected = (i == detailedDebugObjectIndex);
                        SDL_SetRenderDrawColor(debugRen, selected ? 255 : 130, selected ? 230 : 190, selected ? 90 : 140, 255);
                        SDL_Rect dot{px - (selected ? 2 : 1), py - (selected ? 2 : 1), selected ? 5 : 3, selected ? 5 : 3};
                        SDL_RenderFillRect(debugRen, &dot);
                    }

                    int ppx = plotX + (int)std::lround((std::clamp(player.x, 0.0f, worldW) / worldW) * (plotW - 1.0f));
                    int ppy = plotY + (int)std::lround((std::clamp(player.y, 0.0f, worldH) / worldH) * (plotH - 1.0f));
                    SDL_SetRenderDrawColor(debugRen, 80, 180, 255, 255);
                    SDL_RenderDrawLine(debugRen, ppx - 3, ppy, ppx + 3, ppy);
                    SDL_RenderDrawLine(debugRen, ppx, ppy - 3, ppx, ppy + 3);

                    int typeY = mapPanelY + mapPanelH - 82;
                    DrawGameText(debugRen, mapPanelX + 8, typeY, 2, "ENTITY SPAWN POS:");
                    typeY += 18;
                    std::string posLine;
                    const int maxShowPos = std::min((int)meta.entitySpawnPos.size(), 12);
                    for (int i = 0; i < maxShowPos; ++i) {
                        if (i > 0) posLine += ",";
                        posLine += std::to_string(meta.entitySpawnPos[i]);
                    }
                    if ((int)meta.entitySpawnPos.size() > maxShowPos) posLine += "...";
                    if (posLine.empty()) posLine = "(empty)";
                    DrawGameText(debugRen, mapPanelX + 8, typeY, 2, posLine);

                    typeY += 18;
                    DrawGameText(debugRen, mapPanelX + 8, typeY, 2, "ENTITY SPAWN TYPE:");
                    typeY += 18;
                    std::string typesLine;
                    const int maxShow = std::min((int)meta.entitySpawnType.size(), 12);
                    for (int i = 0; i < maxShow; ++i) {
                        if (i > 0) typesLine += ",";
                        typesLine += std::to_string(meta.entitySpawnType[i]);
                    }
                    if ((int)meta.entitySpawnType.size() > maxShow) typesLine += "...";
                    if (typesLine.empty()) typesLine = "(empty)";
                    DrawGameText(debugRen, mapPanelX + 8, typeY, 2, typesLine);

                    int start = std::max(0, detailedDebugObjectIndex - 10);
                    int end = std::min((int)objects.size(), start + 20);
                    for (int i = start; i < end; ++i) {
                        const ObjectInstance& o = objects[i];
                        std::string line = (i == detailedDebugObjectIndex ? "> " : "  ")
                                           + std::to_string(i) + " id=" + o.id
                                           + " x=" + std::to_string((int)o.x)
                                           + " y=" + std::to_string((int)o.y);
                        DrawGameText(debugRen, 12, y, 2, line);
                        y += 18;
                    }
                }
            } else if (detailedDebugSubmenu == 2) {
                long rssKB = -1, vmKB = -1;
                readProcessMemoryKB(rssKB, vmKB);
                const int panelX = 12;
                const int panelY = std::max(120, y + 8);
                const int panelW = 210;
                const int panelH = std::max(140, dbgH - panelY - 12);
                SDL_Rect guideRect{panelX, panelY, panelW, panelH};
                SDL_SetRenderDrawColor(debugRen, 36, 44, 58, 255);
                SDL_RenderDrawRect(debugRen, &guideRect);
                int gy = panelY + 10;
                DrawGameText(debugRen, panelX + 8, gy, 2, "GUIDELINES"); gy += 22;
                DrawGameText(debugRen, panelX + 8, gy, 2, "- target <16ms @60fps"); gy += 18;
                DrawGameText(debugRen, panelX + 8, gy, 2, "- >33ms causes drops"); gy += 18;
                DrawGameText(debugRen, panelX + 8, gy, 2, "- keep RSS stable"); gy += 18;
                DrawGameText(debugRen, panelX + 8, gy, 2, "- rising RSS => leaks"); gy += 22;
                DrawGameText(debugRen, panelX + 8, gy, 2, std::string("RSS MB: ") + (rssKB >= 0 ? std::to_string((int)(rssKB / 1024)) : "N/A")); gy += 18;
                DrawGameText(debugRen, panelX + 8, gy, 2, std::string("VM MB: ") + (vmKB >= 0 ? std::to_string((int)(vmKB / 1024)) : "N/A"));

                const int graphX = panelX + panelW + 12;
                const int graphY = panelY;
                const int graphW = std::max(180, dbgW - graphX - 12);
                const int graphH = std::max(120, (dbgH - graphY - 24) / 2);
                SDL_Rect graphRect{graphX, graphY, graphW, graphH};
                SDL_SetRenderDrawColor(debugRen, 40, 50, 65, 255);
                SDL_RenderDrawRect(debugRen, &graphRect);
                SDL_SetRenderDrawColor(debugRen, 80, 160, 255, 255);
                for (int i = 0; i < graphW; ++i) {
                    int idx = (frameMsHistoryHead + i * (int)frameMsHistory.size() / std::max(1, graphW)) % (int)frameMsHistory.size();
                    float ms = frameMsHistory[idx];
                    float norm = std::clamp(ms / 50.0f, 0.0f, 1.0f);
                    int hPx = (int)std::lround(norm * (graphH - 2));
                    SDL_RenderDrawLine(debugRen, graphX + i, graphY + graphH - 1, graphX + i, graphY + graphH - 1 - hPx);
                }
                DrawGameText(debugRen, graphX + 8, graphY + 8, 2, "Frame Time History (0-50ms)");
                DrawGameText(debugRen, graphX + 8, graphY + 28, 2, std::string("Samples: ") + std::to_string((int)frameMsHistory.size()));
                {
                    std::ostringstream currentMs;
                    currentMs << std::fixed << std::setprecision(3) << (dtPrecise * 1000.0);
                    DrawGameText(debugRen, graphX + 8, graphY + 48, 2, std::string("Current ms: ") + currentMs.str());
                }

                const int memGraphY = graphY + graphH + 12;
                const int memGraphH = std::max(90, dbgH - memGraphY - 12);
                SDL_Rect memGraphRect{graphX, memGraphY, graphW, memGraphH};
                SDL_SetRenderDrawColor(debugRen, 40, 50, 65, 255);
                SDL_RenderDrawRect(debugRen, &memGraphRect);
                float maxMem = 1.0f;
                for (float v : memRssHistory) maxMem = std::max(maxMem, v);
                SDL_SetRenderDrawColor(debugRen, 110, 220, 120, 255);
                for (int i = 0; i < graphW; ++i) {
                    int idx = (frameMsHistoryHead + i * (int)memRssHistory.size() / std::max(1, graphW)) % (int)memRssHistory.size();
                    float mem = memRssHistory[idx];
                    float norm = std::clamp(mem / maxMem, 0.0f, 1.0f);
                    int hPx = (int)std::lround(norm * (memGraphH - 2));
                    SDL_RenderDrawLine(debugRen, graphX + i, memGraphY + memGraphH - 1, graphX + i, memGraphY + memGraphH - 1 - hPx);
                }
                DrawGameText(debugRen, graphX + 8, memGraphY + 8, 2, "Memory RSS History");
                DrawGameText(debugRen, graphX + 8, memGraphY + 28, 2, std::string("Peak MB: ") + std::to_string((int)std::lround(maxMem)));
            } else if (detailedDebugSubmenu == 3) {
                DrawGameText(debugRen, 12, y, 2, "PLAYER STATUS"); y += 24;
                DrawGameText(debugRen, 12, y, 2, std::string("Position: ") + std::to_string((int)player.x) + ", " + std::to_string((int)player.y)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Velocity: ") + std::to_string((int)player.vx) + ", " + std::to_string((int)player.vy)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Facing: ") + (player.facing < 0 ? "LEFT" : "RIGHT")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Anim: ") + std::to_string(player.anim) + " (" + debugAnimName + ")"); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("Hitbox W/H: ") + std::to_string(player.w) + "/" + std::to_string(player.h)); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("OnGround: ") + (player.onGround ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("InWater: ") + (player.inWater ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("FreeMove: ") + (player.freeMove ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("JumpHeld/WasDown: ") + (player.jumpHeld ? "1" : "0") + "/" + (player.jumpWasDown ? "1" : "0")); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("JumpHoldTime: ") + std::to_string((int)std::lround(player.jumpHoldTime * 1000.0f)) + "ms"); y += 20;
                DrawGameText(debugRen, 12, y, 2, std::string("DrownTimer: ") + std::to_string((int)std::lround(player.drownTimer * 1000.0f)) + "ms"); y += 20;
            } else {
                auto entries = makeTextureInspectorEntries();
                if (entries.empty()) {
                    detailedDebugTextureIndex = 0;
                    DrawGameText(debugRen, 12, y, 2, "No texture entries");
                } else {
                    detailedDebugTextureIndex = std::clamp(detailedDebugTextureIndex, 0, (int)entries.size() - 1);
                    SDL_Rect prevBtn{12, 92, 120, 34};
                    SDL_Rect nextBtn{142, 92, 120, 34};
                    SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_BLEND);
                    SDL_SetRenderDrawColor(debugRen, 55, 70, 95, 180);
                    SDL_RenderFillRect(debugRen, &prevBtn);
                    SDL_RenderFillRect(debugRen, &nextBtn);
                    SDL_SetRenderDrawBlendMode(debugRen, SDL_BLENDMODE_NONE);
                    SDL_SetRenderDrawColor(debugRen, 180, 200, 230, 255);
                    SDL_RenderDrawRect(debugRen, &prevBtn);
                    SDL_RenderDrawRect(debugRen, &nextBtn);
                    DrawGameText(debugRen, prevBtn.x + 12, prevBtn.y + 7, 2, "PREV");
                    DrawGameText(debugRen, nextBtn.x + 12, nextBtn.y + 7, 2, "NEXT");
                    y = 134;
                    const DebugTextureEntry& sel = entries[detailedDebugTextureIndex];
                    DrawGameText(debugRen, 12, y, 2, std::string("Selected: ") + std::to_string(detailedDebugTextureIndex + 1) + "/" + std::to_string((int)entries.size())); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Name: ") + sel.name); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Loaded: ") + (sel.tex ? "1" : "0")); y += 20;
                    float tw = 0.0f, th = 0.0f;
                    if (sel.tex) SDL_GetTextureSize(sel.tex, &tw, &th);
                    DrawGameText(debugRen, 12, y, 2, std::string("Texture Size: ") + std::to_string((int)std::lround(tw)) + "x" + std::to_string((int)std::lround(th))); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Frames: ") + std::to_string(sel.frameCount)); y += 20;
                    DrawGameText(debugRen, 12, y, 2, std::string("Sample Frame: ") + std::to_string(sel.sampleW) + "x" + std::to_string(sel.sampleH)); y += 20;
                    DrawGameText(debugRen, 12, y, 2, "Keys: UP/DOWN or LEFT/RIGHT"); y += 20;

                    const int previewX = 320;
                    const int previewY = 98;
                    const int previewW = std::max(180, dbgW - previewX - 12);
                    const int previewH = std::max(180, dbgH - previewY - 12);
                    SDL_Rect previewRect{previewX, previewY, previewW, previewH};
                    SDL_SetRenderDrawColor(debugRen, 36, 44, 58, 255);
                    SDL_RenderDrawRect(debugRen, &previewRect);
                    if (sel.tex && tw > 0.0f && th > 0.0f) {
                        const float fit = std::min((previewRect.w - 8) / tw, (previewRect.h - 8) / th);
                        SDL_Rect dst{
                            previewRect.x + (previewRect.w - (int)std::lround(tw * fit)) / 2,
                            previewRect.y + (previewRect.h - (int)std::lround(th * fit)) / 2,
                            std::max(1, (int)std::lround(tw * fit)),
                            std::max(1, (int)std::lround(th * fit))
                        };
                        SDL_RenderCopy(debugRen, sel.tex, nullptr, &dst);
                    }
                }
            }

            SDL_RenderPresent(debugRen);
        }
        }
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
        SDL_ShowCursor();
#endif
        if(pauseVolumeDirty) saveClientSettings();
        if (PLATFORMER_IOS && running && (returnToSelect || !levelRunning)) quickResume.clear();
        if (restartRequested && saveGameToDisk) (void)saveGameToDisk();
        clearCheckpoint();
        if (!running) break;
        stopReplayRecording(returnToSelect ? "return_to_select" : "level_end");
        flushPendingAchievements(true);
        audio.unloadLevelMusic();
        audio.resetGameplayPause();
        // Every way out of a custom level returns to its originating browser.
        if (returnToSelect) {
            continue;
        }
    }

    flushPendingAchievements(true);
    gameplayAssetLoader.shutdown();
    waterEffects.reset();
    if (playerTex) SDL_DestroyTexture(playerTex);
    generatedTerrain.reset();
    if (blocksTex) SDL_DestroyTexture(blocksTex);
    if (entitiesTex) SDL_DestroyTexture(entitiesTex);
    if (bossesTex) SDL_DestroyTexture(bossesTex);
    if (endSignTex) SDL_DestroyTexture(endSignTex);
    if (pauseTex) SDL_DestroyTexture(pauseTex);
    if (introCardTex) SDL_DestroyTexture(introCardTex);
    if (bgTexWorld1) SDL_DestroyTexture(bgTexWorld1);
    if (bgTexWorld2) SDL_DestroyTexture(bgTexWorld2);
    if (bgTexWorld4) SDL_DestroyTexture(bgTexWorld4);
    if (bgTexWorld5) SDL_DestroyTexture(bgTexWorld5);
    if (bgTexWorld6) SDL_DestroyTexture(bgTexWorld6);
    if (worldTarget) SDL_DestroyTexture(worldTarget);
    if (gameTarget) SDL_DestroyTexture(gameTarget);
    if (debugRen && debugRen != ren) SDL_DestroyRenderer(debugRen);
    if (debugWin && debugWin != win) SDL_DestroyWindow(debugWin);
    ShutdownTextRenderer();
    nativeMods.shutdown();
#if !defined(_WIN32)
    SandboxUpdates::shutdown();
#endif
    audio.shutdown();
    sendDiscordTelemetry("shutdown", {
        {"build_uuid", buildUuid},
        {"version", appVersion},
        {"uptime_ms", (long long)SDL_GetTicks()}
    });
    networkRuntime.shutdown();
    networkRuntime.setWindow(nullptr, nullptr);
    SDL_DestroyRenderer(ren);
    graphics.release();
    SDL_DestroyWindow(win);
    SDL_Log("Shutting down");
    CrashReporter::stop();
    input.shutdown();
    SDL_Quit();
    return updateRequested ? GameSandbox::updateExitCode : (restartRequested ? kGameRestartExitCode : 0);
}


