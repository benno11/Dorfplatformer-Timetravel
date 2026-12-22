#include "UnifiedMenuStyle.h"
#include "IosAppSleep.h"
#include "NetworkTransport.h"
#include "ClientVersionNotice.h"
#include "AndroidRetirement.h"
#include "NetworkTls.h"
#include "SoundEvents.h"
#include "AudioSystem.h"
#include "TextRenderer.h"
#include "UiScale.h"

#include <algorithm>
#include <memory>
#include <nlohmann/json.hpp>
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#endif

namespace {
// Accessed on the main thread. Workers do not depend on the UI's lifetime.
thread_local NetworkRuntime* currentRuntime = nullptr;

struct RenderState {
    SDL_Renderer* ren;
    SDL_Texture* target;
    SDL_Rect viewport{}, clip{};
    float scaleX = 1.0f, scaleY = 1.0f;
    int logicalW = 0, logicalH = 0;
    SDL_RendererLogicalPresentation presentation{};
    SDL_BlendMode blend{};
    Uint8 r = 0, g = 0, b = 0, a = 255;
    bool clipped = false;

    explicit RenderState(SDL_Renderer* renderer) : ren(renderer), target(SDL_GetRenderTarget(ren)) {
        SDL_GetRenderScale(ren, &scaleX, &scaleY);
        SDL_GetRenderViewport(ren, &viewport);
        SDL_GetRenderClipRect(ren, &clip);
        clipped = SDL_RenderClipEnabled(ren);
        SDL_GetRenderLogicalPresentation(ren, &logicalW, &logicalH, &presentation);
        SDL_GetRenderDrawBlendMode(ren, &blend);
        SDL_GetRenderDrawColor(ren, &r, &g, &b, &a);
    }
    ~RenderState() {
        SDL_SetRenderTarget(ren, target);
        SDL_SetRenderLogicalPresentation(ren, logicalW, logicalH, presentation);
        SDL_SetRenderScale(ren, scaleX, scaleY);
        SDL_SetRenderViewport(ren, &viewport);
        SDL_SetRenderClipRect(ren, clipped ? &clip : nullptr);
        SDL_SetRenderDrawBlendMode(ren, blend);
        SDL_SetRenderDrawColor(ren, r, g, b, a);
    }
};
}

NetworkRuntime::NetworkRuntime() { currentRuntime = this; }
NetworkRuntime::~NetworkRuntime() {
    shutdown();
    currentRuntime = nullptr;
}
void NetworkRuntime::setWindow(SDL_Window* win, SDL_Renderer* ren) {
    window = win;
    renderer = ren;
}
void NetworkRuntime::shutdown() { executor.shutdown(); }
NetworkRuntime* GetNetworkRuntime() { return currentRuntime; }

void NetworkRuntime::showClientVersionNotice(const ClientVersionNotice::Notice& notice) {
    auto& last = notice.kind == ClientVersionNotice::Kind::Blacklisted ? lastBlacklistNotice : lastUpdateNotice;
    const std::string message = notice.message();
    if (last == message) return; // Avoid repeated dialogs from retries/fallback requests.
    last = message;
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, notice.title(), message.c_str(), window)) {
        last.clear();
        SDL_Log("Could not display client version notice: %s", SDL_GetError());
    }
}

namespace {
void reportClientVersionResponse(long status, const std::string& body) {
    auto notice = ClientVersionNotice::fromResponse(status, body);
    if (!notice) return;
    if (SDL_IsMainThread()) {
        if (auto* runtime = GetNetworkRuntime()) runtime->showClientVersionNotice(*notice);
        return;
    }
    // Background HTTP operations must not open modal dialogs on their workers.
    // Never wait on the main thread: it may be waiting for this request.
    auto* pending = new ClientVersionNotice::Notice(std::move(*notice));
    if (!SDL_RunOnMainThread(+[](void* data) {
        std::unique_ptr<ClientVersionNotice::Notice> notice(static_cast<ClientVersionNotice::Notice*>(data));
        if (auto* runtime = GetNetworkRuntime()) runtime->showClientVersionNotice(*notice);
    }, pending, false)) delete pending;
}
}

NetworkBusyScreen::NetworkBusyScreen(NetworkRuntime& owner) : runtime(owner), started(SDL_GetTicks()) {}
NetworkBusyScreen::~NetworkBusyScreen() {
    if (snapshot) SDL_DestroyTexture(snapshot);
}

void NetworkBusyScreen::frame(std::atomic<bool>& cancelled) {
    SDL_PumpEvents();
#if PLATFORMER_IOS
    SDL_Event lifecycle{};
    if (SDL_PeepEvents(&lifecycle, 1, SDL_GETEVENT, SDL_EVENT_WILL_ENTER_BACKGROUND, SDL_EVENT_DID_ENTER_BACKGROUND) > 0) {
        IosAppSleep::observe(lifecycle);
        if (IosAppSleep::sleeping) IosAppSleep::waitForForeground(&lifecycle);
        if (lifecycle.type == SDL_EVENT_QUIT || lifecycle.type == SDL_EVENT_TERMINATING) {
            cancelled.store(true);
            SDL_PushEvent(&lifecycle);
        }
    }
#endif
    SDL_Event event;
    if (SDL_PeepEvents(&event, 1, SDL_PEEKEVENT, SDL_EVENT_QUIT, SDL_EVENT_QUIT) > 0) {
        cancelled.store(true);
    }
    SDL_Event closeEvents[16];
    const int closeCount = SDL_PeepEvents(closeEvents, 16, SDL_PEEKEVENT,
        SDL_EVENT_WINDOW_CLOSE_REQUESTED, SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    for (int i = 0; i < closeCount; ++i) {
        if (runtime.window && closeEvents[i].window.windowID == SDL_GetWindowID(runtime.window)) {
            cancelled.store(true);
        }
    }
    SDL_Event keys[32];
    const int keyCount = SDL_PeepEvents(keys, 32, SDL_PEEKEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_DOWN);
    for (int i = 0; i < keyCount; ++i) {
        if (keys[i].key.key == SDLK_ESCAPE || keys[i].key.key == SDLK_AC_BACK) cancelled.store(true);
    }
    // Preserve releases so held gameplay/touch controls cannot get stuck.
    // Keep Escape queued to cancel any fallback request and reach the owner loop.
    SDL_FilterEvents(+[](void*, SDL_Event* queued) -> bool {
        if (queued->type == SDL_EVENT_KEY_DOWN) {
            return queued->key.key == SDLK_ESCAPE || queued->key.key == SDLK_AC_BACK;
        }
        return queued->type != SDL_EVENT_MOUSE_BUTTON_DOWN && queued->type != SDL_EVENT_FINGER_DOWN;
    }, nullptr);
    // Leave quit events queued for the owning game/menu loop.
    if (!runtime.renderer || SDL_GetTicks() - started < 100) return;
    SDL_Renderer* ren = runtime.renderer;
    if (!captured) {
        captured = true;
        SDL_Surface* surface = SDL_RenderReadPixels(ren, nullptr);
        if (surface) {
            snapshot = SDL_CreateTextureFromSurface(ren, surface);
            SDL_DestroySurface(surface);
            if(UnifiedMenu::enabled()&&snapshot)snapshotBlur.capture(ren,snapshot);
        }
    }
    const RenderState original(ren);
    SDL_SetRenderTarget(ren, nullptr);
    const RenderState windowState(ren);
    SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderViewport(ren, nullptr);
    SDL_SetRenderClipRect(ren, nullptr);
    SDL_SetRenderScale(ren, 1.0f, 1.0f);
    int width = 0, height = 0;
    SDL_GetCurrentRenderOutputSize(ren, &width, &height);
    SDL_SetRenderDrawColor(ren, 20, 26, 34, 255);
    SDL_RenderClear(ren);
    if(UnifiedMenu::enabled()&&snapshotBlur.texture())snapshotBlur.draw(ren);
    else if (snapshot) {
        const SDL_FRect dst{0, 0, (float)width, (float)height};
        SDL_RenderTexture(ren, snapshot, nullptr, &dst);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 180);
    const auto prefs=UiScale::preferences;
    const int edge=UiScale::safePadding(width,height,prefs.edge);
    const float scale=UiScale::fitScale(width,std::min(height,64+2*prefs.menu+2*edge),UiScale::multiplier(prefs.percent),320+2*prefs.menu,64+2*prefs.menu,edge);
    ScopedTextScale networkText(scale);
    UnifiedMenu::ScopedSkin networkSkin(ren,{},&snapshotBlur);
    const float pad=(8+prefs.menu)*scale;
    const SDL_FRect strip{float(edge),float(height-edge-std::min(height-2*edge,64+2*prefs.menu)),float(width-2*edge),float(std::min(height-2*edge,64+2*prefs.menu))};
    if (UnifiedMenu::enabled()) {
        UnifiedMenu::panel(ren,strip);
        UnifiedMenu::icon(ren,UnifiedMenu::Icon::Globe,SDL_Rect{int(strip.x+pad),int(strip.y+pad),int(28*scale),int(28*scale)});
    } else SDL_RenderFillRect(ren, &strip);
    const std::string label = cancelled.load() ? runtime.cancellingLabel :
        runtime.connectingLabel + std::string((SDL_GetTicks() / 250) % 4, '.') + runtime.cancelHint;
    const int x=int(strip.x+pad+(UnifiedMenu::enabled()?38*scale:0));
    ScopedTextScale fitted(FitTextMultiplier(2,label,int(strip.x+strip.w-pad-x),int(strip.h-2*pad)));
    DrawGameText(ren,x,int(strip.y+(strip.h-MeasureTextHeight(2))/2),2,label);
    AudioSystem::pumpEventSfx();
    SDL_RenderPresent(ren);

}

#if defined(HAVE_CURL) && HAVE_CURL
CURLcode PerformNetworkRequest(CURL* curl, const std::string* responseBody) {
    if(AndroidRetirement::active())return CURLE_ABORTED_BY_CALLBACK;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    const auto result = RunNetworkOperation([curl, cancelled] {
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION,
            +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
                return static_cast<std::atomic<bool>*>(data)->load() ? 1 : 0;
            });
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, cancelled.get());
        ConfigureNetworkTls(curl);
        const CURLcode result = curl_easy_perform(curl);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, nullptr);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, nullptr);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);
        return result;
    }, cancelled);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    if (!cancelled->load() && result == CURLE_OK && responseBody)
        reportClientVersionResponse(status, *responseBody);
    if (!cancelled->load() && (result != CURLE_OK || status >= 400)) {
        SDL_Log("NET: request failed: %s (curl=%d, HTTP=%ld)", curl_easy_strerror(result), (int)result, status);
        SoundEvents::emit(SoundEvents::Event::Error);
    }
    return result;
}
#endif

#if defined(__ANDROID__)
namespace {
// Called on the same worker as the Java HTTP request. Taking the stored
// 426 body preserves the Java APIs' existing result and error semantics.
std::string takeJavaVersionError(JNIEnv* env, jclass cls) {
    const auto method = env->GetStaticMethodID(cls, "takeClientVersionError", "()Ljava/lang/String;");
    if (!method || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return {};
    }
    auto value = static_cast<jstring>(env->CallStaticObjectMethod(cls, method));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    std::string body = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(value, chars);
    env->DeleteLocalRef(value);
    if (env->ExceptionCheck()) env->ExceptionClear();
    return body;
}

struct JavaNetworkArgs {
    JNIEnv* owner;
    jclass cls;
    std::vector<jvalue> args;
    JavaNetworkArgs(JNIEnv* env, jclass source, std::initializer_list<jstring> strings, jint timeout)
        : owner(env), cls(static_cast<jclass>(env->NewGlobalRef(source))) {
        for (auto string : strings) {
            jvalue value{};
            value.l = env->NewGlobalRef(string);
            args.push_back(value);
        }
        jvalue value{};
        value.i = timeout;
        args.push_back(value);
    }
    ~JavaNetworkArgs() {
        for (size_t i = 0; i + 1 < args.size(); ++i) owner->DeleteGlobalRef(args[i].l);
        owner->DeleteGlobalRef(cls);
    }
};
}

jobject PerformJavaNetworkObject(JNIEnv* env, jclass cls, jmethodID method,
                                 std::initializer_list<jstring> strings, jint timeout) {
    if(AndroidRetirement::active())return nullptr;
    JavaNetworkArgs inputs(env, cls, strings, timeout);
    if (env->ExceptionCheck()) return nullptr;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    std::string versionError;
    jobject global = RunNetworkOperation([&inputs, method, &versionError]() -> jobject {
        auto* worker = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!worker) return nullptr;
        jobject local = worker->CallStaticObjectMethodA(inputs.cls, method, inputs.args.data());
        if (worker->ExceptionCheck()) {
            worker->ExceptionClear();
            if (local) worker->DeleteLocalRef(local);
            return nullptr;
        }
        versionError = takeJavaVersionError(worker, inputs.cls);
        jobject result = local ? worker->NewGlobalRef(local) : nullptr;
        if (worker->ExceptionCheck()) worker->ExceptionClear();
        if (local) worker->DeleteLocalRef(local);
        return result;
    }, cancelled);
    jobject result = global && !cancelled->load() ? env->NewLocalRef(global) : nullptr;
    if (global) env->DeleteGlobalRef(global);
    if (!cancelled->load()) {
        reportClientVersionResponse(426, versionError);
        bool failed = !result;
        if (result) {
            auto text = static_cast<jstring>(result);
            const char* value = env->GetStringUTFChars(text,nullptr);
            failed = !value || !*value;
            if (value && *value) {
                const auto response=nlohmann::json::parse(value,nullptr,false);
                if (response.is_object()) {
                    const auto error=response.find("error");
                    failed=(error!=response.end() && !error->is_null() && *error!=false && *error!="") ||
                        (response.contains("ok") && response["ok"]==false);
                }
            }
            if (value) env->ReleaseStringUTFChars(text,value);
        }
        if (failed) SoundEvents::emit(SoundEvents::Event::Error);
    }
    return result;
}

jint PerformJavaNetworkInt(JNIEnv* env, jclass cls, jmethodID method,
                          std::initializer_list<jstring> strings, jint timeout) {
    if(AndroidRetirement::active())return -1;
    JavaNetworkArgs inputs(env, cls, strings, timeout);
    if (env->ExceptionCheck()) return -1;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    std::string versionError;
    const jint result = RunNetworkOperation([&inputs, method, &versionError]() -> jint {
        auto* worker = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!worker) return -1;
        const jint result = worker->CallStaticIntMethodA(inputs.cls, method, inputs.args.data());
        if (worker->ExceptionCheck()) {
            worker->ExceptionClear();
            return -1;
        }
        versionError = takeJavaVersionError(worker, inputs.cls);
        return result;
    }, cancelled);
    if (!cancelled->load()) reportClientVersionResponse(result, versionError);
    if (!cancelled->load() && (result < 0 || result >= 400)) SoundEvents::emit(SoundEvents::Event::Error);
    return cancelled->load() ? -1 : result;
}
#endif
