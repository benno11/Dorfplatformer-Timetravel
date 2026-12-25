#include "FrameRateCaps.h"
#include "IosAppSleep.h"
#include "EditionPolicy.h"
#include "BuildInfo.h"
#include "BuildVersionDisplay.h"
#include "FrontendMenu.h"
#include "ModalBackdrop.h"
#include "AndroidRetirement.h"
#include "MenuScriptTemplate.h"
#include "MenuImage.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif
#if defined(HAVE_CURL) && HAVE_CURL
#include <curl/curl.h>
#endif

#include "AssetPath.h"
#include "NetworkTransport.h"
#include "GameSupport.h"
#include "InputSystem.h"
#include "LevelSelect.h"
#include "Platform.h"
#include "SlimMenuSystem.h"
#include "TextRenderer.h"
#include "UiScale.h"
#include "TitleMenuLayout.h"
#include "TitleMenuText.h"
#include "FeatureExperiments.h"
#include "UnifiedMenuStyle.h"
#include "ButtonAnimation.h"
#include "QuickLaunch.h"

FrontendAction runFrontendMenu(FrontendMenuContext& ctx, bool settingsOnly, bool welcomeOnly) {
    bool& running = *ctx.running;
    bool& fullscreen = *ctx.fullscreen;
    bool& vsyncEnabled = *ctx.vsyncEnabled;
    int& uiScalePercent = *ctx.uiScalePercent;
    bool& defaultShowFpsCounter = *ctx.defaultShowFpsCounter;
    int uiEdgePaddingLocal = 0;
    int& uiEdgePadding = ctx.uiEdgePadding ? *ctx.uiEdgePadding : uiEdgePaddingLocal;
    auto menuPadding = [&](){return ctx.uiMenuPadding?*ctx.uiMenuPadding:0;};
    // The title uses real output pixels, independent of fixed gameplay canvas
    // resolution, DPI, and any stretch used when presenting that canvas.
    auto titleOutput=TitleMenuLayout::presentation(ctx.baseScreenW,ctx.baseScreenH,0,0);
    auto refreshTitleOutput=[&]() {
        int w=0,h=0;
        if(!getWindowSizeInPixelsCompat(ctx.win,w,h))return false;
        const auto next=TitleMenuLayout::presentation(ctx.baseScreenW,ctx.baseScreenH,w,h);
        const bool changed=next.width!=titleOutput.width || next.height!=titleOutput.height ||
            next.toCanvasX!=titleOutput.toCanvasX || next.toCanvasY!=titleOutput.toCanvasY;
        titleOutput=next;
        return changed;
    };
    (void)refreshTitleOutput();
    auto safeInset = [&](){return titleOutput.padding(uiEdgePadding+menuPadding());};
    bool levelSelectEnabledLocal = true;
    bool& levelSelectEnabled = ctx.levelSelectEnabled ? *ctx.levelSelectEnabled : levelSelectEnabledLocal;
    if (Edition::lite || AndroidRetirement::active()) levelSelectEnabled = false;
    std::string networkServerUrlLocal, networkAuthTokenLocal, networkUsernameLocal;
    std::string& levelServerUrl = ctx.levelServerUrl ? *ctx.levelServerUrl : networkServerUrlLocal;
    std::string& levelServerAuthToken = ctx.levelServerAuthToken ? *ctx.levelServerAuthToken : networkAuthTokenLocal;
    std::string& levelServerAccountUsername = ctx.levelServerAccountUsername ? *ctx.levelServerAccountUsername : networkUsernameLocal;
    auto uiButtonScale = [&]() { return UiScale::multiplier(uiScalePercent) * titleOutput.screenScale; };
    auto menuCanvasScale = [&]() {
        return std::min(std::max(1,ctx.baseScreenW)/960.0f,std::max(1,ctx.baseScreenH)/540.0f);
    };
    auto menuCanvasOriginY = [&]() {
        return (ctx.baseScreenH-540.0f*menuCanvasScale())*.5f;
    };

    auto applyRenderVsync = [&]() {
#if SDL_VERSION_ATLEAST(2, 0, 18)
        if (SDL_RenderSetVSync(ctx.ren, vsyncEnabled ? 1 : 0) != 0) {
            SDL_Log("Could not set renderer VSync=%d: %s", vsyncEnabled ? 1 : 0, SDL_GetError());
        }
#endif
    };
    auto applyFullscreen = [&](bool enabled) -> bool {
#if PLATFORMER_MOBILE
        (void)enabled;
        return false;
#else
        static int restoreX = SDL_WINDOWPOS_CENTERED;
        static int restoreY = SDL_WINDOWPOS_CENTERED;
        static int restoreW = 1280;
        static int restoreH = 720;
        const bool currentlyFullscreen = (SDL_GetWindowFlags(ctx.win) & SDL_WINDOW_FULLSCREEN) != 0;
        if (enabled && !currentlyFullscreen) {
            SDL_GetWindowPosition(ctx.win, &restoreX, &restoreY);
            SDL_GetWindowSize(ctx.win, &restoreW, &restoreH);
        }
        if (!SDL_SetWindowFullscreen(ctx.win, enabled)) {
            SDL_Log("Could not set menu fullscreen=%d: %s", enabled ? 1 : 0, SDL_GetError());
            return false;
        }
        if (!enabled) {
            if (restoreW <= 0 || restoreH <= 0) {
                restoreW = std::max(960, ctx.baseScreenW / 2);
                restoreH = std::max(540, ctx.baseScreenH / 2);
            }
            SDL_SetWindowSize(ctx.win, restoreW, restoreH);
            SDL_SetWindowPosition(ctx.win, restoreX, restoreY);
        }
        fullscreen = enabled;
        return true;
#endif
    };

    bool closeMenuOpen = false;
    ModalBackdrop quitBackdrop,titleControlBlur;
    Uint64 lastTitleControlBlur=0;
    bool titleFrameReady=false;
    int closeMenuSel = 0;
    const bool useNewTitleMenu = !settingsOnly && !welcomeOnly &&
        FeatureExperiments::enabled(FeatureExperiments::mainMenu);
    int menuSel = useNewTitleMenu ? 1 : -1;
    ButtonAnimations buttonAnimations;
    Uint64 inputBlockUntilTicks = 0;
    auto blockMenuInput = [&]() { inputBlockUntilTicks = SDL_GetTicks() + 250; };
    auto sanitizeAccountUsername = [](const std::string& in) -> std::string {
        std::string out;
        out.reserve(in.size());
        for (char ch : in) {
            const bool alphaNum = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
            if (alphaNum || ch == '_' || ch == '-') out.push_back(ch);
        }
        if (out.size() > 48) out.resize(48);
        return out;
    };    auto loginWithGameServer = [&](const std::string& email, const std::string& password, const std::string& authenticatorCode, std::string& errOut) -> bool {
        if(GetLocalServerPreferences().enabled) { errOut="Local guest mode does not require login."; return false; }
        errOut.clear();
        if (Edition::lite) { errOut = "Accounts are unavailable in Lite."; return false; }
        SDL_Log("ACCOUNT: sign-in requested email=%s", email.c_str());
        if (email.empty() || password.empty()) {
            errOut = "Email/password required.";
            SDL_Log("ACCOUNT: sign-in rejected (missing email/password)");
            return false;
        }
        std::string serverBase = levelServerUrl;
        while (!serverBase.empty() && serverBase.back() == '/') serverBase.pop_back();
        if (serverBase.empty()) {
            errOut = "Game server URL is missing.";
            return false;
        }
        if (!authenticatorCode.empty() && serverBase.rfind("https://",0)!=0) {
            errOut = "Authenticator sign-in requires an HTTPS game server.";
            return false;
        }
#if defined(__ANDROID__)
        {
            JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
            if (env) {
                jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
                if (!cls) {
                    if (env->ExceptionCheck()) env->ExceptionClear();
                } else {
                    jmethodID mid = env->GetStaticMethodID(
                        cls, "gameServerSignIn",
                        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/String;");
                    if (mid) {
                        jstring jApi = env->NewStringUTF(serverBase.c_str());
                        jstring jEmail = env->NewStringUTF(email.c_str());
                        jstring jPass = env->NewStringUTF(password.c_str());
                        jstring jCode = env->NewStringUTF(authenticatorCode.c_str());
                        if (env->ExceptionCheck()) {
                            env->ExceptionClear();
                        }
                        jobject jRespObj = PerformJavaNetworkObject(env, cls, mid, {jApi, jEmail, jPass, jCode}, (jint)12000);
                        if (env->ExceptionCheck()) {
                            env->ExceptionClear();
                        }
                        if (jApi) env->DeleteLocalRef(jApi);
                        if (jEmail) env->DeleteLocalRef(jEmail);
                        if (jPass) env->DeleteLocalRef(jPass);
                        if (jCode) env->DeleteLocalRef(jCode);
                        std::string respBody;
                        if (jRespObj) {
                            jstring jResp = static_cast<jstring>(jRespObj);
                            const char* cResp = env->GetStringUTFChars(jResp, nullptr);
                            if (cResp) {
                                respBody = cResp;
                                env->ReleaseStringUTFChars(jResp, cResp);
                            }
                            if (env->ExceptionCheck()) {
                                env->ExceptionClear();
                            }
                            env->DeleteLocalRef(jRespObj);
                        }
                        env->DeleteLocalRef(cls);
                        if (!respBody.empty()) {
                            nlohmann::json resp;
                            try { resp = nlohmann::json::parse(respBody); } catch (...) { resp = nlohmann::json(); }
                            if (resp.is_object() && resp.contains("idToken") && resp["idToken"].is_string()) {
                                levelServerAuthToken = resp["idToken"].get<std::string>();
                                if (resp.contains("displayName") && resp["displayName"].is_string()) {
                                    levelServerAccountUsername = sanitizeAccountUsername(resp["displayName"].get<std::string>());
                                }
                                if (levelServerAccountUsername.empty()) {
                                    const std::size_t atPos = email.find('@');
                                    const std::string localName = (atPos == std::string::npos) ? email : email.substr(0, atPos);
                                    levelServerAccountUsername = sanitizeAccountUsername(localName);
                                }
                                SDL_Log("ACCOUNT: sign-in ok (Java) email=%s username=%s",
                                        email.c_str(), levelServerAccountUsername.c_str());
                                return true;
                            }
                            if (resp.is_object() && resp.contains("error") && resp["error"].is_object() &&
                                resp["error"].contains("message") && resp["error"]["message"].is_string()) {
                                errOut = resp["error"]["message"].get<std::string>();
                                SDL_Log("ACCOUNT: sign-in failed (Java) email=%s reason=%s", email.c_str(), errOut.c_str());
                                return false;
                            }
                        }
                    } else {
                        if (env->ExceptionCheck()) env->ExceptionClear();
                        env->DeleteLocalRef(cls);
                    }
                }
            }
        }
#endif
#if defined(HAVE_CURL) && HAVE_CURL
        CURL* curl = curl_easy_init();
        if (!curl) {
            errOut = "curl init failed.";
            return false;
        }
        const std::string url = serverBase + "/api/auth/login";
        nlohmann::json req;
        req["email"] = email;
        req["password"] = password;
        if (!authenticatorCode.empty()) req["code"] = authenticatorCode;
        req["returnSecureToken"] = true;
        const std::string body = req.dump();
        struct curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        std::string respBody;
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, PLATFORMER_CLIENT_USER_AGENT);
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
        if (rc != CURLE_OK || code < 200 || code >= 300) {
            if (!respBody.empty()) {
                try {
                    const nlohmann::json errJson = nlohmann::json::parse(respBody);
                    if (errJson.is_object() && errJson.contains("error") && errJson["error"].is_object() &&
                        errJson["error"].contains("message") && errJson["error"]["message"].is_string()) {
                        errOut = errJson["error"]["message"].get<std::string>();
                    }
                } catch (...) {}
            }
            if (errOut.empty()) errOut = "Login failed.";
            SDL_Log("ACCOUNT: sign-in failed email=%s http=%ld curl=%d reason=%s",
                    email.c_str(), code, (int)rc, errOut.c_str());
            return false;
        }
        nlohmann::json resp;
        try { resp = nlohmann::json::parse(respBody); } catch (...) { resp = nlohmann::json(); }
        if (!resp.is_object() || !resp.contains("idToken") || !resp["idToken"].is_string()) {
            errOut = "Invalid login response.";
            SDL_Log("ACCOUNT: sign-in failed email=%s reason=%s", email.c_str(), errOut.c_str());
            return false;
        }
        levelServerAuthToken = resp["idToken"].get<std::string>();
        if (resp.contains("displayName") && resp["displayName"].is_string()) {
            levelServerAccountUsername = sanitizeAccountUsername(resp["displayName"].get<std::string>());
        }
        if (levelServerAccountUsername.empty()) {
            const std::size_t atPos = email.find('@');
            const std::string localName = (atPos == std::string::npos) ? email : email.substr(0, atPos);
            levelServerAccountUsername = sanitizeAccountUsername(localName);
        }
        SDL_Log("ACCOUNT: sign-in ok email=%s username=%s", email.c_str(), levelServerAccountUsername.c_str());
        return true;
#else
        errOut = "curl disabled in this build.";
        SDL_Log("ACCOUNT: sign-in unavailable (curl disabled)");
        return false;
#endif
    };
    MenuImage::Cache titleImages;
    const auto titleMenu = MenuScript::view(ReadTextFile("assets/menus/title.menu"));
    const auto quitMenu = MenuScript::view(ReadTextFile("assets/menus/quitconfirm.menu"));
    const char* titleControls[] = {"settings", "play", "editor"};
    auto titleLayout = [&]() {
        if(!useNewTitleMenu) {
            return TitleMenuLayout::buildClassic(titleOutput.width,titleOutput.height,UiScale::multiplier(uiScalePercent),
                levelSelectEnabled && !AndroidRetirement::active(),112,44,266,480,safeInset());
        }
        return TitleMenuLayout::build(titleOutput.width,titleOutput.height,UiScale::multiplier(uiScalePercent),
            levelSelectEnabled && !AndroidRetirement::active(),titleMenu.number("button_size"),
            titleMenu.number("button_gap"),titleMenu.number("button_center_y"),titleMenu.number("canvas_center_x"),
            titleMenu.number("settings_size"),titleMenu.number("settings_margin"),titleMenu.number("footer_y"),
            titleMenu.number("quick_width"),titleMenu.number("quick_height"),titleMenu.number("quick_y"),safeInset());
    };
    auto mainMenuBtnRect = [&](int idx) -> SDL_Rect {
        const auto layout=titleLayout();
        const auto rect=idx==layout.count?layout.quickLaunch:layout.buttons[idx];
        return SDL_Rect{rect.x,rect.y,rect.w,rect.h};
    };
    auto mainMenuButtonCount = [&]() -> int {
        return titleLayout().count+(useNewTitleMenu?1:0);
    };
#if defined(__ANDROID__)
    auto androidInfoRect = [&]() {
        const int maxSize=std::max(1,std::min(titleOutput.width,titleOutput.height)/4);
        const int size=std::clamp(int(std::lround(48*uiButtonScale())),std::min(maxSize,24),maxSize);
        const int pad=std::max(2,int(std::lround(12*titleOutput.screenScale)))+safeInset();
        return SDL_Rect{titleOutput.width-pad-size,titleOutput.height-pad-size,size,size};
    };
#endif
    auto quitLayout=[&](){
        // The modal frame scales with the window only; the slider still
        // controls its contents independently. Padding is in authored units.
        return UiScale::fixedWindow(titleOutput.width,titleOutput.height,int(quitMenu.number("width")),int(quitMenu.number("height")),
            titleOutput.screenScale,uiButtonScale(),titleOutput.padding(uiEdgePadding+12),menuPadding());
    };
    auto quitScale=[&](){return quitLayout().contentScale;};
    auto quitModalRect=[&](){return quitLayout().frame;};
    auto quitResumeBtnRect = [&](const SDL_Rect&) -> SDL_Rect {
        const auto layout=quitLayout(); const float s=layout.contentScale; const auto modal=layout.content;
        return SDL_Rect{
            modal.x + (int)std::lround(quitMenu.number("resume_x") * s),
            modal.y + (int)std::lround(quitMenu.number("button_y") * s),
            std::max(1, (int)std::lround(quitMenu.number("button_width") * s)),
            std::max(1, (int)std::lround(quitMenu.number("button_height") * s))
        };
    };
    auto quitCloseBtnRect = [&](const SDL_Rect&) -> SDL_Rect {
        const auto layout=quitLayout(); const float s=layout.contentScale; const auto modal=layout.content;
        return SDL_Rect{
            modal.x + (int)std::lround(quitMenu.number("close_x") * s),
            modal.y + (int)std::lround(quitMenu.number("button_y") * s),
            std::max(1, (int)std::lround(quitMenu.number("button_width") * s)),
            std::max(1, (int)std::lround(quitMenu.number("button_height") * s))
        };
    };
    SDL_Texture* mainMenuTex = loadTextureSafe(ctx.ren, "assets/Sheets/DF_Main_menu-uhd.png", nullptr);
    if (mainMenuTex) SDL_SetTextureScaleMode(mainMenuTex, SDL_SCALEMODE_NEAREST);
    auto mainMenuFrames = loadPlistFrames("assets/Sheets/DF_Main_menu-uhd.plist");
    SDL_Texture* menuFallbackTex = loadTextureSafe(ctx.ren, "assets/Sheets/DF_Menus-uhd.png", nullptr);
    if (menuFallbackTex) SDL_SetTextureScaleMode(menuFallbackTex, SDL_SCALEMODE_NEAREST);
    auto menuFallbackFrames = loadPlistFrames("assets/Sheets/DF_Menus-uhd.plist");
    const auto rowButtonArt=UnifiedMenu::artwork(menuFallbackTex,menuFallbackFrames);

    std::string menuBgErr;
    SDL_Texture* menuBgTex = loadTextureSafe(ctx.ren, "assets/Sheets/DF_Back_1-uhd.png", &menuBgErr);
    auto menuBgFrames = loadPlistFrames("assets/Sheets/DF_Back_1-uhd.plist");
    if (!menuBgTex || menuBgFrames.empty()) {
        SDL_Log("Menu background load incomplete: texture=assets/Sheets/DF_Back_1-uhd.png loaded=%d plist frames=%d sdl_error='%s'",
                menuBgTex ? 1 : 0, (int)menuBgFrames.size(), menuBgErr.c_str());
    }
    auto getMenuFrame = [&](const char* name, SDL_Texture*& outTex) -> const Frame* {
        auto it = mainMenuFrames.find(name);
        if (it != mainMenuFrames.end()) {
            outTex = mainMenuTex;
            return &it->second;
        }
        auto itFallback = menuFallbackFrames.find(name);
        if (itFallback != menuFallbackFrames.end()) {
            outTex = menuFallbackTex;
            return &itFallback->second;
        }
        outTex = nullptr;
        return nullptr;
    };
    auto renderCenterLoopedFrame = [&](SDL_Texture* tex, const Frame& f, const SDL_Rect& dst) {
        if (!tex) return;
        if (f.rotated || f.rect.w < 3 || f.rect.h < 3 || dst.w <= 0 || dst.h <= 0) {
            renderFrame(ctx.ren, tex, f, dst);
            return;
        }
        // Large UI atlas frames (e.g. window/button panels) are authored as 3x3 regions.
        // Decide per-axis so tall/narrow or wide/short frames still avoid stretch on the long axis.
        const bool useThirdSplitX = (f.rect.w >= 48);
        const bool useThirdSplitY = (f.rect.h >= 48);
        const int srcLeft = useThirdSplitX ? std::max(1, f.rect.w / 3) : (f.rect.w - 1) / 2;
        const int srcRight = useThirdSplitX ? std::max(1, f.rect.w / 3) : (f.rect.w - srcLeft - 1);
        const int srcTop = useThirdSplitY ? std::max(1, f.rect.h / 3) : (f.rect.h - 1) / 2;
        const int srcBottom = useThirdSplitY ? std::max(1, f.rect.h / 3) : (f.rect.h - srcTop - 1);
        if (srcLeft < 1 || srcRight < 1 || srcTop < 1 || srcBottom < 1) {
            renderFrame(ctx.ren, tex, f, dst);
            return;
        }

        int dstLeft = std::min(srcLeft, std::max(0, dst.w / 2));
        int dstRight = std::min(srcRight, std::max(0, dst.w - dstLeft - 1));
        int dstTop = std::min(srcTop, std::max(0, dst.h / 2));
        int dstBottom = std::min(srcBottom, std::max(0, dst.h - dstTop - 1));
        int dstMidW = dst.w - dstLeft - dstRight;
        int dstMidH = dst.h - dstTop - dstBottom;
        if (dstMidW <= 0 || dstMidH <= 0) {
            renderFrame(ctx.ren, tex, f, dst);
            return;
        }

        const int srcMidW = f.rect.w - srcLeft - srcRight;
        const int srcMidH = f.rect.h - srcTop - srcBottom;
        if (srcMidW <= 0 || srcMidH <= 0) {
            renderFrame(ctx.ren, tex, f, dst);
            return;
        }

        auto blit = [&](const SDL_Rect& src, const SDL_Rect& out) {
            if (src.w <= 0 || src.h <= 0 || out.w <= 0 || out.h <= 0) return;
            SDL_RenderTexture(ctx.ren, tex, &src, &out);
        };
        auto blitTiled = [&](const SDL_Rect& src, const SDL_Rect& out, bool tileX, bool tileY) {
            if (src.w <= 0 || src.h <= 0 || out.w <= 0 || out.h <= 0) return;
            const int stepX = tileX ? src.w : out.w;
            const int stepY = tileY ? src.h : out.h;
            for (int y = out.y; y < out.y + out.h; y += std::max(1, stepY)) {
                const int remH = out.y + out.h - y;
                const int h = tileY ? std::min(src.h, remH) : out.h;
                for (int x = out.x; x < out.x + out.w; x += std::max(1, stepX)) {
                    const int remW = out.x + out.w - x;
                    const int w = tileX ? std::min(src.w, remW) : out.w;
                    SDL_Rect s{src.x, src.y, w, h};
                    SDL_Rect d{x, y, w, h};
                    SDL_RenderTexture(ctx.ren, tex, &s, &d);
                    if (!tileX) break;
                }
                if (!tileY) break;
            }
        };

        const int cx = f.rect.x + srcLeft;
        const int cy = f.rect.y + srcTop;
        SDL_Rect sTL{f.rect.x, f.rect.y, srcLeft, srcTop};
        SDL_Rect sT{cx, f.rect.y, srcMidW, srcTop};
        SDL_Rect sTR{cx + srcMidW, f.rect.y, srcRight, srcTop};
        SDL_Rect sL{f.rect.x, cy, srcLeft, srcMidH};
        SDL_Rect sC{cx, cy, srcMidW, srcMidH};
        SDL_Rect sR{cx + srcMidW, cy, srcRight, srcMidH};
        SDL_Rect sBL{f.rect.x, cy + srcMidH, srcLeft, srcBottom};
        SDL_Rect sB{cx, cy + srcMidH, srcMidW, srcBottom};
        SDL_Rect sBR{cx + srcMidW, cy + srcMidH, srcRight, srcBottom};

        SDL_Rect dTL{dst.x, dst.y, dstLeft, dstTop};
        SDL_Rect dT{dst.x + dstLeft, dst.y, dstMidW, dstTop};
        SDL_Rect dTR{dst.x + dst.w - dstRight, dst.y, dstRight, dstTop};
        SDL_Rect dL{dst.x, dst.y + dstTop, dstLeft, dstMidH};
        SDL_Rect dC{dst.x + dstLeft, dst.y + dstTop, dstMidW, dstMidH};
        SDL_Rect dR{dst.x + dst.w - dstRight, dst.y + dstTop, dstRight, dstMidH};
        SDL_Rect dBL{dst.x, dst.y + dst.h - dstBottom, dstLeft, dstBottom};
        SDL_Rect dB{dst.x + dstLeft, dst.y + dst.h - dstBottom, dstMidW, dstBottom};
        SDL_Rect dBR{dst.x + dst.w - dstRight, dst.y + dst.h - dstBottom, dstRight, dstBottom};

        blit(sTL, dTL);
        blitTiled(sT, dT, true, false);
        blit(sTR, dTR);
        blitTiled(sL, dL, false, true);
        blitTiled(sC, dC, true, true);
        blitTiled(sR, dR, false, true);
        blit(sBL, dBL);
        blitTiled(sB, dB, true, false);
        blit(sBR, dBR);
    };
    auto renderOpaqueCenterLoopedFrame = [&](SDL_Texture* tex, const Frame& f, const SDL_Rect& dst) {
        if (!tex) return;
        SDL_SetTextureAlphaMod(tex, 255);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
        renderCenterLoopedFrame(tex, f, dst);
    };
    auto cleanupMenuAssets = [&]() {
        if (mainMenuTex) {
            SDL_DestroyTexture(mainMenuTex);
            mainMenuTex = nullptr;
        }
        if (menuFallbackTex) {
            SDL_DestroyTexture(menuFallbackTex);
            menuFallbackTex = nullptr;
        }
        if (menuBgTex) {
            SDL_DestroyTexture(menuBgTex);
            menuBgTex = nullptr;
        }
    };
    // Shared by the actual title screen and title-origin SlimMenu sessions.
    // Only scenery is rendered here, never the logo or title buttons.
    auto renderTitleBackground = [&]() {
        SDL_SetRenderDrawColor(ctx.ren, 118, 225, 255, 255); // #76e1ff
        SDL_RenderClear(ctx.ren);
        if (menuBgTex && !menuBgFrames.empty()) {
            auto getBgFrame = [&](const char* name) -> const Frame* {
                auto it = menuBgFrames.find(name);
                if (it != menuBgFrames.end()) return &it->second;
                std::string withPng = std::string(name) + ".png";
                auto itPng = menuBgFrames.find(withPng);
                if (itPng != menuBgFrames.end()) return &itPng->second;
                return nullptr;
            };
            const Frame* bgBack = getBgFrame("far");
            const Frame* bgMiddle = getBgFrame("middle");
            if (!bgMiddle) bgMiddle = getBgFrame("mid");
            const Frame* bgFront = getBgFrame("front");

            struct MenuParallaxLayer {
                const Frame* frame;
                float speed;
                float yBias;
                float alpha;
                float scaleMul;
            };
            MenuParallaxLayer layers[] = {
                {bgBack, 0.015f, 0.0f, 255.0f, 1.0f},
                {bgMiddle, 0.045f, 10.0f, 255.0f, 1.0f},
                {bgFront ? bgFront : bgMiddle, 0.075f, 20.0f, 255.0f, 1.0f},
            };
            const Uint64 ticks = SDL_GetTicks();
            const Frame* canvas = bgMiddle ? bgMiddle : (bgBack ? bgBack : bgFront);
            const int canvasW = canvas ? (canvas->rotated ? canvas->rect.h : canvas->rect.w) : 1;
            const int canvasH = canvas ? (canvas->rotated ? canvas->rect.w : canvas->rect.h) : 1;
            const float bgScale = 0.80f * std::min(ctx.baseScreenW * 0.75f / std::max(1, canvasW),
                                                 ctx.baseScreenH * 0.75f / std::max(1, canvasH));
            const float canvasScale = menuCanvasScale();
            const float canvasBottomY = ctx.baseScreenH - menuCanvasOriginY();
            for (const auto& layer : layers) {
                if (!layer.frame) continue;
                const float layerScale = std::max(0.01f, bgScale * layer.scaleMul);
                int fw = std::max(1, (int)std::lround((float)canvasW * layerScale));
                int fh = std::max(1, (int)std::lround((float)canvasH * layerScale));
                float ox = std::fmod((float)ticks * layer.speed * layerScale, (float)fw);
                if (ox < 0.0f) ox += (float)fw;
                int y = (int)std::lround(canvasBottomY - (float)fh + layer.yBias * canvasScale);
                SDL_SetTextureAlphaMod(menuBgTex, (Uint8)std::clamp((int)std::lround(layer.alpha), 0, 255));
                for (int x = -1; x <= ctx.baseScreenW / fw + 1; ++x) {
                    SDL_Rect dst{(int)std::lround((float)(x * fw) - ox), y, fw, fh};
                    renderFrame(ctx.ren, menuBgTex, *layer.frame, dst);
                }
            }
            SDL_SetTextureAlphaMod(menuBgTex, 255);
        }
    };
    auto runScriptMenu = [&](const std::string& menuName) -> bool {
        if(!AndroidRetirement::menuAllowed(menuName))return false;
        if (!ctx.menuSession) ctx.menuSession = CreateSlimMenuSession();
        SlimMenuContext slim{};
        slim.mods = ctx.mods;
        slim.win = ctx.win;
        slim.ren = ctx.ren;
        slim.menuTexture = menuFallbackTex;
        slim.menuFrames = &menuFallbackFrames;
        slim.gameTarget = (ctx.gameTargetRef && *ctx.gameTargetRef) ? *ctx.gameTargetRef : ctx.gameTarget;
        ModalBackdrop quickBackdrop;
        if (settingsOnly) slim.pausedGameplayBackdrop = ctx.pausedGameplayBackdrop;
        else if(menuName=="quicklaunch" && titleFrameReady && quickBackdrop.capture(ctx.ren,slim.gameTarget))
            slim.pausedGameplayBackdrop=&quickBackdrop;
        else slim.renderTitleBackground = renderTitleBackground;
        slim.baseScreenW = ctx.baseScreenW;
        slim.baseScreenH = ctx.baseScreenH;
        slim.buildUuid = ctx.buildUuid;
        slim.buildTimestamp = ctx.buildTimestamp;
        slim.buildTimezone = ctx.buildTimezone;
        slim.versionString = ctx.versionString;
        slim.versionIdString = ctx.versionIdString;
        slim.running = ctx.running;
        slim.fullscreen = ctx.fullscreen;
        slim.vsyncEnabled = ctx.vsyncEnabled;
        slim.gameplayFpsCap = ctx.gameplayFpsCap;
        slim.renderFpsCap = ctx.renderFpsCap;
        slim.clampCamX = ctx.clampCamX;
        slim.defaultShowFpsCounter = ctx.defaultShowFpsCounter;
        slim.defaultShowDetailedDebugger = ctx.defaultShowDetailedDebugger;
        slim.defaultShowHitboxes = ctx.defaultShowHitboxes;
        slim.defaultShowPlayerHitbox = ctx.defaultShowPlayerHitbox;
        slim.defaultShowDebugView = ctx.defaultShowDebugView;
        slim.defaultHideUnknownObjectTypes = ctx.defaultHideUnknownObjectTypes;
        slim.powerManagementEnabled = ctx.powerManagementEnabled;
        slim.lowPowerModeEnabled = ctx.lowPowerModeEnabled;
        slim.showExperimentalFeatures = ctx.showExperimentalFeatures;
        slim.menuMusicEnabled = ctx.menuMusicEnabled;
        slim.muteAllAudio = ctx.muteAllAudio;
        slim.levelSelectEnabled = ctx.levelSelectEnabled;
        slim.nativeTextResolutionEnabled = ctx.nativeTextResolutionEnabled;
        slim.waterEffectsEnabled = ctx.waterEffectsEnabled;
        slim.androidPauseButtonEnabled = ctx.androidPauseButtonEnabled;
        slim.fixJumpCancellation = ctx.fixJumpCancellation;
        slim.graphics = ctx.graphics;
        slim.musicVolume = ctx.musicVolume;
        slim.sfxVolume = ctx.sfxVolume;
        slim.iosBackgroundAudio = ctx.iosBackgroundAudio;
        slim.uiScalePercent = ctx.uiScalePercent;
        slim.uiEdgePadding = ctx.uiEdgePadding;
        slim.uiMenuPadding = ctx.uiMenuPadding;
        slim.levelListPageSize = ctx.levelListPageSize;
        slim.activeSaveSlotIndex = ctx.activeSaveSlotIndex;
        slim.extraSettings = ctx.extraSettings;
        slim.extraSettingsCount = ctx.extraSettingsCount;
        slim.keyMoveLeft = ctx.keyMoveLeft;
        slim.keyMoveRight = ctx.keyMoveRight;
        slim.keyMoveDown = ctx.keyMoveDown;
        slim.keyJump = ctx.keyJump;
        slim.keyPause = ctx.keyPause;
        slim.levelServerUrl = ctx.levelServerUrl;
        slim.accountManagerUrl = ctx.accountManagerUrl;
        slim.levelServerAuthToken = ctx.levelServerAuthToken;
        slim.levelServerAccountUsername = ctx.levelServerAccountUsername;
        slim.selectedLevelPath = ctx.selectedLevelPath;
        slim.progression = ctx.progression;
        slim.characterAppearance = ctx.characterAppearance;
        slim.selectedLevelName = ctx.selectedLevelName;
        slim.session = ctx.menuSession;
        slim.debuggerAttached = ctx.debuggerAttached;
        slim.applyAudioVolumes = ctx.applyAudioVolumes;
        slim.applyMenuMusicToggle = ctx.applyMenuMusicToggle;
        slim.applyFullscreen = [&](bool enabled) { return applyFullscreen(enabled); };
        slim.applyRenderVsync = [&]() { applyRenderVsync(); };
        slim.updateDynamicResolution = ctx.updateDynamicResolution;
        slim.saveClientSettings = ctx.saveClientSettings;
        slim.restartGame = ctx.restartGame;
        slim.localBackupPath = ctx.localBackupPath;
        slim.localBackup = ctx.localBackup;
        slim.gameLogEnabled = ctx.gameLogEnabled; slim.saveLogcatToFile = ctx.saveLogcatToFile;
        slim.applyLoggingSettings = ctx.applyLoggingSettings;
        slim.getLogLines = ctx.getLogLines; slim.getLogPath = ctx.getLogPath; slim.getLogcatStatus = ctx.getLogcatStatus;
        slim.drawNotifications = ctx.drawNotifications;
        slim.achievements = ctx.achievements;
        slim.campaignCoinCatalog = ctx.campaignCoinCatalog;
        slim.signIn = [&](const std::string& email, const std::string& password, std::string& error) {
            bool success = false;
            try {
                success = loginWithGameServer(email, password, "", error);
                if (!success && error == "Authenticator code required.") {
                    auto code = PromptAuthenticatorCode(ctx.win, ctx.ren);
                    if (code.empty()) error = "Authenticator sign-in cancelled.";
                    else {
                        success = loginWithGameServer(email, password, code, error);
                        std::fill(code.begin(),code.end(),'\0');
                    }
                }
            }
            catch (...) { error = "Sign-in was interrupted. Please try again."; }
            if (success) {
                SetLevelServerAuthToken(levelServerAuthToken);
                SetLevelServerAccountUsername(levelServerAccountUsername);
                if (ctx.saveClientSettings) ctx.saveClientSettings();
            }
            return success;
        };
        slim.getUpdaterStatusText = ctx.getUpdaterStatusText;
        slim.launchUpdater = ctx.launchUpdater;
        slim.getUpdateChannel = ctx.getUpdateChannel;
        slim.selectUpdateChannel = ctx.selectUpdateChannel;
        slim.getUpdaterStatusDetail = ctx.getUpdaterStatusDetail;
        slim.getUpdaterLatestVersionText = ctx.getUpdaterLatestVersionText;
        slim.getUpdaterNotesText = ctx.getUpdaterNotesText;
        slim.getUpdaterProgress01 = ctx.getUpdaterProgress01;
        slim.pollUpdaterAutoRelaunch = ctx.pollUpdaterAutoRelaunch;
        const SlimMenuExit result = RunSlimMenu(slim, menuName);
        titleFrameReady=false;
        if (result == SlimMenuExit::Quit) {
            cleanupMenuAssets();
            return false;
        }
        if (result == SlimMenuExit::StartGame) {
            cleanupMenuAssets();
            return true;
        }
        blockMenuInput();
        return false;
    };
    auto mainMenuSelectionAction = [&](int selection) {
        const auto primaryCount=titleLayout().count;
        if (selection < 0 || selection >= primaryCount+(useNewTitleMenu?1:0)) return false;
        const auto& control = titleMenu.control(selection==primaryCount?"quicklaunch":titleControls[selection]);
        if (control.action == "quit") { running = false; return false; }
        return control.action == "menu" && runScriptMenu(control.target);
    };
    auto mainMenuLabelForIndex = [&](int index) -> std::string {
        if(!useNewTitleMenu && index==2) return "EDITOR";
        return index >= 0 && index < 3 ? titleMenu.control(titleControls[index]).label : std::string();
    };
    bool retirementGateShown=false;
    while(AndroidRetirement::required() && running){
        retirementGateShown=true;
        ctx.menuSession=CreateSlimMenuSession();
        runScriptMenu(AndroidRetirement::ended()?"androidended":"androidretirement");
    }
    if(retirementGateShown)ctx.menuSession=CreateSlimMenuSession();
    if(!running){cleanupMenuAssets();return FrontendAction::Quit;}
    if(AndroidRetirement::active())levelSelectEnabled=false;
    if (settingsOnly) {
        ctx.menuSession = CreateSlimMenuSession();
        const auto pauseView = MenuScript::view(ReadTextFile("assets/menus/pause.menu"));
        runScriptMenu(pauseView.control("settings").target);
        cleanupMenuAssets();
        return running ? FrontendAction::StartGame : FrontendAction::Quit;
    }
    if (ctx.applyAudioVolumes) ctx.applyAudioVolumes();
    if (ctx.applyMenuMusicToggle) ctx.applyMenuMusicToggle();
    if (ctx.showWelcome3 && *ctx.showWelcome3) {
        auto previousSession = ctx.menuSession;
        ctx.menuSession = CreateSlimMenuSession();
        runScriptMenu("update3welcome");
        ctx.menuSession = std::move(previousSession);
        if (!running) return FrontendAction::Quit;
        if (ctx.dismissWelcome3) ctx.dismissWelcome3();
    }
    if (welcomeOnly) { cleanupMenuAssets(); return FrontendAction::StartGame; }
    const std::string resumeMenu = PendingSlimMenu(ctx.menuSession);
    if (!resumeMenu.empty()) {
        if (runScriptMenu(resumeMenu)) return FrontendAction::StartGame;
        if (!running) return FrontendAction::Quit;
    }
    InputSystem menuInput;
    menuInput.scanConnected();
    Uint64 fpsLastSampleTicks = SDL_GetTicks();
    int fpsFramesSinceSample = 0;
    int menuFps = 0;
    bool quickGesture=false;
    SDL_FingerID quickFinger=0;
    SDL_Point quickStart{};
    while (running) {
        if(AndroidRetirement::active())levelSelectEnabled=false;
        const Uint64 frameStartNs=SDL_GetTicksNS();
        const Uint64 frameTicks = SDL_GetTicks();
        ++fpsFramesSinceSample;
        const Uint64 sampleElapsed = frameTicks - fpsLastSampleTicks;
        if (sampleElapsed >= 250) {
            menuFps = (int)std::lround((double)fpsFramesSinceSample * 1000.0 / std::max<Uint64>(1, sampleElapsed));
            fpsFramesSinceSample = 0;
            fpsLastSampleTicks = frameTicks;
        }
        if (ctx.pollUpdaterAutoRelaunch) ctx.pollUpdaterAutoRelaunch();
        if (!running) break;
        if (PLATFORMER_IOS && ctx.updateDynamicResolution) ctx.updateDynamicResolution();
        if(refreshTitleOutput()) {
            quickGesture=false;
            titleControlBlur.reset();
        }
        SDL_Texture* gameTarget = ctx.gameTargetRef && *ctx.gameTargetRef ? *ctx.gameTargetRef : ctx.gameTarget;
        if (!gameTarget) { SDL_Delay(1); continue; }
        SetTextScaleMultiplier(1.0f);
        if (ctx.applyMenuMusicToggle) ctx.applyMenuMusicToggle();
        SDL_Event e;
        int eventsProcessed = 0;
        while (eventsProcessed++ < 256 && IosAppSleep::pollEvent(&e)) {
            menuInput.handleEvent(e);
            if (e.type == SDL_QUIT) { running = false; break; }
            if ((e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
                e.window.windowID == SDL_GetWindowID(ctx.win)) {
                if (ctx.updateDynamicResolution) ctx.updateDynamicResolution();
                if(refreshTitleOutput()) {quickGesture=false;titleControlBlur.reset();}
            }
            if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST || e.type==SDL_EVENT_FINGER_CANCELED)quickGesture=false;
            if (SDL_GetTicks() < inputBlockUntilTicks) continue;
            int direction = 0;
            bool accept = false, back = false;
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                if (e.key.key == SDLK_F11) {
                    (void)applyFullscreen(!fullscreen);
                    if(refreshTitleOutput()) {quickGesture=false;titleControlBlur.reset();}
                    continue;
                }
                const bool left = e.key.key == SDLK_LEFT || (ctx.keyMoveLeft && e.key.scancode == *ctx.keyMoveLeft);
                const bool right = e.key.key == SDLK_RIGHT || (ctx.keyMoveRight && e.key.scancode == *ctx.keyMoveRight);
                const bool up = e.key.key == SDLK_UP || (ctx.keyJump && e.key.scancode == *ctx.keyJump);
                const bool down = e.key.key == SDLK_DOWN || (ctx.keyMoveDown && e.key.scancode == *ctx.keyMoveDown);
                direction = left || up ? -1 : right || down ? 1 : 0;
                accept = e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER;
                back = e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK;
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                direction = e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 :
                    e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : 0;
                accept = e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || e.gbutton.button == SDL_GAMEPAD_BUTTON_START;
                back = e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK;
            }
            SDL_Point point{};
            bool clicked = false;
            if ((e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID) ||
                e.type == SDL_EVENT_FINGER_UP) {
                int width = 0, height = 0;
                // SDL mouse events use window coordinates, not backing pixels.
                SDL_GetWindowSize(ctx.win, &width, &height);
                const bool touch = e.type == SDL_EVENT_FINGER_UP;
                const int x = touch ? (int)(e.tfinger.x * width) : e.button.x;
                const int y = touch ? (int)(e.tfinger.y * height) : e.button.y;
                clicked = windowToGamePoint(x, y, width, height, titleOutput.width, titleOutput.height, point.x, point.y, 1.0f);
            }
            // A swipe starting on the handle opens the same sheet as a tap.
            // Track the originating finger so a release over Play cannot trigger it.
            if(useNewTitleMenu && !closeMenuOpen && e.type==SDL_EVENT_FINGER_DOWN && !quickGesture) {
                int w=0,h=0;SDL_GetWindowSize(ctx.win,&w,&h);
                const auto handle=mainMenuBtnRect(mainMenuButtonCount()-1);
                if(windowToGamePoint(int(e.tfinger.x*w),int(e.tfinger.y*h),w,h,titleOutput.width,titleOutput.height,quickStart.x,quickStart.y,1.0f)
                    && (SDL_PointInRect(&quickStart,&handle) ||
                        (quickStart.y>=titleOutput.height-std::max(28,int(60*titleLayout().canvas)) &&
                         std::abs(quickStart.x-titleOutput.width/2)<=handle.w/2))){
                    quickGesture=true;quickFinger=e.tfinger.fingerID;
                }
            }
            if(quickGesture && e.type==SDL_EVENT_FINGER_UP && e.tfinger.fingerID!=quickFinger)continue;
            if(quickGesture && e.type==SDL_EVENT_FINGER_UP && e.tfinger.fingerID==quickFinger) {
                quickGesture=false;
                const auto handle=mainMenuBtnRect(mainMenuButtonCount()-1);
                if(clicked && (SDL_PointInRect(&point,&handle) ||
                    QuickLaunch::swipeUp(float(point.x-quickStart.x),float(point.y-quickStart.y),std::max(12.f,28.f*titleLayout().canvas)))) {
                    menuSel=mainMenuButtonCount()-1;accept=true;clicked=false;
                } else continue;
            }
            if (closeMenuOpen) {
                if (direction) closeMenuSel = 1 - closeMenuSel;
                if (back) { UiClickRelease::request(); closeMenuOpen = false; blockMenuInput(); }
                if (clicked) {
                    const auto modal = quitModalRect();
                    const auto resume = quitResumeBtnRect(modal), close = quitCloseBtnRect(modal);
                    if (SDL_PointInRect(&point, &resume)) { closeMenuSel = 0; accept = true; }
                    if (SDL_PointInRect(&point, &close)) { closeMenuSel = 1; accept = true; }
                }
                if (accept) {
                    buttonAnimations.activate(closeMenuSel==1?11:10);
                    if (quitMenu.control(closeMenuSel == 1 ? "close" : "resume").action == "quit") running = false;
                    closeMenuOpen = false;
                    blockMenuInput();
                }
                continue;
            }
#if defined(__ANDROID__)
            if(clicked) {
                const auto info=androidInfoRect();
                if(SDL_PointInRect(&point,&info)) {
                    buttonAnimations.activate(20);
                    if(runScriptMenu(titleMenu.control("android_info").target))return FrontendAction::StartGame;
                    continue;
                }
            }
#endif
            const int count = mainMenuButtonCount();
            if (direction) menuSel = (std::clamp(menuSel, 0, count - 1) + direction + count) % count;
            if (back) { UiClickRelease::request(); closeMenuOpen = true; closeMenuSel = 0; blockMenuInput(); continue; }
            if (clicked) {
                for (int i = 0; i < count; ++i) {
                    const auto rect = mainMenuBtnRect(i);
                    if (SDL_PointInRect(&point, &rect)) { menuSel = i; accept = true; break; }
                }
            }
            if (accept) {
                buttonAnimations.activate(std::clamp(menuSel, 0, count - 1));
                if (mainMenuSelectionAction(std::clamp(menuSel, 0, count - 1))) return FrontendAction::StartGame;
            }
            if (!running) break;
        }
        if (!running) break;
        gameTarget = ctx.gameTargetRef && *ctx.gameTargetRef ? *ctx.gameTargetRef : ctx.gameTarget;
        if (!gameTarget) continue;
        if(refreshTitleOutput()) {quickGesture=false;titleControlBlur.reset();}
        SDL_Rect presentDst = computePresentRect(titleOutput.width,titleOutput.height,ctx.baseScreenW,ctx.baseScreenH,1.0f);
        // Background labels must remain below the quit dialog's dimming layer.
        if (!closeMenuOpen) quitBackdrop.reset();
        if (closeMenuOpen) CancelNativeTextOverlay(ctx.ren);
        else BeginNativeTextOverlay(ctx.ren, ctx.baseScreenW, ctx.baseScreenH, presentDst);
        SDL_SetRenderTarget(ctx.ren, gameTarget);
        SDL_SetRenderLogicalPresentation(ctx.ren,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderViewport(ctx.ren,nullptr);
        SDL_SetRenderClipRect(ctx.ren,nullptr);
        SDL_SetRenderScale(ctx.ren,1,1);
        renderTitleBackground();
        if(UnifiedMenu::enabled() && (!titleControlBlur.texture()||SDL_GetTicks()-lastTitleControlBlur>=100)) {
            titleControlBlur.capture(ctx.ren,gameTarget,ModalBackdrop::Profile::SlimButtons);
            lastTitleControlBlur=SDL_GetTicks();
        }
        // Draw in output-pixel coordinates. Native text overlay stores this
        // transform and cancels it against the final canvas-to-window scale,
        // so glyphs have the same X/Y scale even on a portrait or wide window.
        SDL_SetRenderScale(ctx.ren,titleOutput.toCanvasX,titleOutput.toCanvasY);
        UnifiedMenu::ScopedSkin titleSkin(ctx.ren,rowButtonArt,&titleControlBlur);
        {
            SDL_Texture* btnSpriteTex = nullptr;
            SDL_Texture* playLogoTex = nullptr;
            SDL_Texture* settingsLogoTex = nullptr;
            SDL_Texture* editorLogoTex = nullptr;
            const Frame* btnSprite = getMenuFrame("btn_sprite", btnSpriteTex);
            bool btnSpriteIsGeneric = false;
            if (!btnSprite) {
                btnSprite = getMenuFrame("button_generic", btnSpriteTex);
                btnSpriteIsGeneric = (btnSprite != nullptr);
            }
            const Frame* playLogo = getMenuFrame(titleMenu.control("play").sprite.c_str(), playLogoTex);
            const Frame* settingsLogo = getMenuFrame(titleMenu.control("settings").sprite.c_str(), settingsLogoTex);
            const Frame* editorLogo = getMenuFrame(titleMenu.control("editor").sprite.c_str(), editorLogoTex);
            const auto titleLayoutNow = titleLayout();
            const float titleTextScale=titleLayoutNow.textScale;
            const auto fallbackTitle=[&](TitleMenuLayout::Rect box) {
                const std::string title=Edition::lite?"Dorfplatformer Timetravel Lite":"Dorfplatformer Timetravel";
                TitleMenuText::centered(ctx.ren,TitleMenuLayout::inset(box,TitleMenuLayout::gap(titleLayoutNow)),
                    3.f*titleTextScale,title);
            };
            if(useNewTitleMenu) {
                const auto& logo=titleMenu.image("logo");
                const auto logoRect=TitleMenuLayout::logoBounds(titleLayoutNow,logo.width,logo.height,titleMenu.number("logo_y"));
                if(!MenuImage::draw(ctx.ren,logo,Edition::lite,TitleMenuText::sdl(logoRect),titleImages,
                    [&](const std::string& name,SDL_Texture*& texture){return getMenuFrame(name.c_str(),texture);}))
                    fallbackTitle(logoRect.w>0?logoRect:TitleMenuLayout::logoBounds(titleLayoutNow,720,124,82));
            } else {
                SDL_Texture* mainLogoTex=nullptr;
                const Frame* mainLogo=getMenuFrame(Edition::lite?"lite_logo":"Main_logo",mainLogoTex);
                if (mainLogoTex && mainLogo) {
                    const auto box=titleLayoutNow.logo;
                    // Keep the entire logo inside the fitted title area, without
                    // stretching it or upscaling beyond the source artwork.
                    const float sourceW=float(mainLogo->rotated?mainLogo->rect.h:mainLogo->rect.w);
                    const float sourceH=float(mainLogo->rotated?mainLogo->rect.w:mainLogo->rect.h);
                    if(sourceW>0 && sourceH>0) {
                        const float fit=std::min({1.0f,box.w/sourceW,box.h/sourceH});
                        const auto fitted=TitleMenuLayout::centered(box.x+box.w*.5f,box.y+box.h*.5f,sourceW*fit,sourceH*fit);
                        SDL_Rect dst{fitted.x,fitted.y,fitted.w,fitted.h};
                        renderFrame(ctx.ren,mainLogoTex,*mainLogo,dst);
                    }
                } else {
                    fallbackTitle(titleLayoutNow.logo);
                }
            }
            const int menubuttoncount=titleLayoutNow.count;
            SDL_Rect menuBtns[3]{};
            for(int i=0;i<menubuttoncount;++i) {
                const auto rect=titleLayoutNow.buttons[i];
                menuBtns[i]=SDL_Rect{rect.x,rect.y,rect.w,rect.h};
            }
            for (int i = 0; i < menubuttoncount; ++i)
                menuBtns[i] = buttonAnimations.drawRect(i, menuBtns[i], i == menuSel, ctx.win,
                    titleOutput.width, titleOutput.height);
            if(UnifiedMenu::enabled()) {
                constexpr UnifiedMenu::Icon glyphs[]{UnifiedMenu::Icon::Settings,UnifiedMenu::Icon::Play,UnifiedMenu::Icon::Edit};
                for(int i=0;i<menubuttoncount;++i) {
                    const auto b=menuBtns[i];
                    UnifiedMenu::button(ctx.ren,b,i==menuSel,false,255,false,rowButtonArt);
                    const int pad=std::max(2,b.h/12);
                    const int labelY=b.y+int(b.h*.63f);
                    const TitleMenuLayout::Rect labelBox{b.x+pad,labelY,std::max(1,b.w-2*pad),std::max(1,b.y+b.h-pad-labelY)};
                    const auto label=mainMenuLabelForIndex(i);
                    const auto fitted=TitleMenuText::fit(labelBox,2.f*titleTextScale,label);
                    // Reserve an actual label slot, even on smaller Settings tiles.
                    // If the whole tile is only a few pixels high, keep its icon.
                    const int size=std::max(1,std::min(b.w-2*pad,fitted.units>0?labelY-b.y-2*pad:b.h-2*pad));
                    UnifiedMenu::icon(ctx.ren,glyphs[i],SDL_Rect{b.x+(b.w-size)/2,
                        fitted.units>0?b.y+pad:b.y+(b.h-size)/2,size,size},UnifiedMenu::buttonInk(glyphs[i]));
                    TitleMenuText::draw(ctx.ren,labelBox,label,fitted);
                }
            } else {
            if (btnSpriteTex && btnSprite) {
                for (int i = 0; i < menubuttoncount; ++i) {
                    if (btnSpriteIsGeneric) renderOpaqueCenterLoopedFrame(btnSpriteTex, *btnSprite, menuBtns[i]);
                    else renderFrame(ctx.ren, btnSpriteTex, *btnSprite, menuBtns[i]);
                }
            }
            for (int i = 0; i < menubuttoncount; ++i) {
                if (i == menuSel) {
                    SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_ADD);
                    SDL_SetRenderDrawColor(ctx.ren, 45, 45, 45, 255);
                    SDL_RenderFillRect(ctx.ren, &menuBtns[i]);
                    SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_NONE);
                    SDL_SetRenderDrawColor(ctx.ren, 180, 200, 230, 255);
                    SDL_RenderRect(ctx.ren, &menuBtns[i]);
                    }
            }
            if (settingsLogoTex && settingsLogo) {
                SDL_Rect b = menuBtns[0];
                SDL_Rect dst{
                    b.x + (int)std::lround((float)b.w * 0.18f),
                    b.y + (int)std::lround((float)b.h * 0.14f),
                    (int)std::lround((float)b.w * 0.64f),
                    (int)std::lround((float)b.h * 0.64f)
                };
                renderFrame(ctx.ren, settingsLogoTex, *settingsLogo, dst);
            }
            const int playButtonIndex = 1;
            const int editorButtonIndex = 2;
            if (playLogoTex && playLogo) {
                SDL_Rect b = menuBtns[playButtonIndex];
                SDL_Rect dst{
                    b.x + (int)std::lround((float)b.w * 0.27f),
                    b.y + (int)std::lround((float)b.h * 0.11f),
                    (int)std::lround((float)b.w * 0.46f),
                    (int)std::lround((float)b.h * 0.79f)
                };
                renderFrame(ctx.ren, playLogoTex, *playLogo, dst);
            }
            if (editorLogoTex && editorLogo && menubuttoncount == 3) {
                SDL_Rect b = menuBtns[editorButtonIndex];
                SDL_Rect dst{
                    b.x + (int)std::lround((float)b.w * 0.30f),
                    b.y + (int)std::lround((float)b.h * 0.14f),
                    (int)std::lround((float)b.w * 0.39f),
                    (int)std::lround((float)b.h * 0.71f)
                };
                if (levelSelectEnabled){
                    renderFrame(ctx.ren, editorLogoTex, *editorLogo, dst);
                }
            }
            const bool missingLogo[]{!settingsLogoTex||!settingsLogo,!playLogoTex||!playLogo,!editorLogoTex||!editorLogo};
            for(int i=0;i<menubuttoncount;++i) {
                // A missing icon should not add text over another intact icon.
                if(missingLogo[i]) {
                    const auto b=menuBtns[i];
                    TitleMenuText::centered(ctx.ren,TitleMenuLayout::inset(TitleMenuText::bounds(b),std::max(2,b.h/10)),
                        2.f*titleTextScale,mainMenuLabelForIndex(i));
                }
            }
            }
            const MenuScript::Row versionFields{
                {"client_version", ctx.versionString.empty() ? "dev" : ctx.versionString},
                {"client_version_id", ctx.versionIdString.empty() ? "dev" : ctx.versionIdString},
                {"edition_label", Edition::lite ? " | Lite" : ""}
            };
            const std::string versionText=PLATFORMER_BUILD_NIGHTLY||!useNewTitleMenu
                ? BuildVersionDisplay::title(ctx.versionString,ctx.versionIdString,PLATFORMER_BUILD_NIGHTLY!=0)
                : MenuScript::substitute(titleMenu.text("version_label"),versionFields);
            const std::string copyrightText=titleMenu.text("copyright_label");
            if(useNewTitleMenu) {
                // The handle remains above the version footer at every aspect ratio.
                const auto handle=titleLayoutNow.quickLaunch;
                SDL_Rect quickRect=buttonAnimations.drawRect(titleLayoutNow.count,{handle.x,handle.y,handle.w,handle.h},
                    menuSel==titleLayoutNow.count,ctx.win,titleOutput.width,titleOutput.height);
                if(UnifiedMenu::enabled()) {
                    UnifiedMenu::button(ctx.ren,quickRect,menuSel==titleLayoutNow.count,false,255,false,rowButtonArt);
                    const int pad=std::max(2,quickRect.h/8);
                    const int iconSize=std::max(1,std::min(quickRect.h-2*pad,quickRect.w/5));
                    UnifiedMenu::icon(ctx.ren,UnifiedMenu::Icon::Up,
                        SDL_Rect{quickRect.x+pad,quickRect.y+(quickRect.h-iconSize)/2,iconSize,iconSize});
                    TitleMenuText::centered(ctx.ren,{quickRect.x+2*pad+iconSize,quickRect.y+pad,
                        std::max(1,quickRect.w-3*pad-iconSize),std::max(1,quickRect.h-2*pad)},
                        2.f*titleTextScale,titleMenu.control("quicklaunch").label);
                } else {
                SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ctx.ren,26,38,50,menuSel==titleLayoutNow.count?242:213);
                SDL_RenderFillRect(ctx.ren,&quickRect);
                SDL_SetRenderDrawColor(ctx.ren,220,232,245,240);
                SDL_RenderRect(ctx.ren,&quickRect);
                const auto quickLabel=titleMenu.control("quicklaunch").label;
                const float qcx=quickRect.x+quickRect.w*.5f,qcy=quickRect.y+quickRect.h*.23f;
                const float qsize=std::max(3.f,quickRect.h*.11f);
                SDL_RenderLine(ctx.ren,qcx-qsize,qcy+qsize*.4f,qcx,qcy-qsize*.5f);
                SDL_RenderLine(ctx.ren,qcx,qcy-qsize*.5f,qcx+qsize,qcy+qsize*.4f);
                const int pad=std::max(2,quickRect.h/12), labelY=quickRect.y+int(quickRect.h*.40f);
                TitleMenuText::centered(ctx.ren,{quickRect.x+pad,labelY,std::max(1,quickRect.w-2*pad),
                    std::max(1,quickRect.y+quickRect.h-pad-labelY)},2.f*titleTextScale,quickLabel);
                SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_NONE);
                }
            }
            TitleMenuLayout::Rect footerObstruction{};
#if defined(__ANDROID__)
            footerObstruction=TitleMenuText::bounds(androidInfoRect());
#endif
            const auto footerBox=TitleMenuLayout::footerBounds(titleLayoutNow,titleOutput.width,titleOutput.height,safeInset(),footerObstruction);
            TitleMenuText::footer(ctx.ren,footerBox,1.5f*titleTextScale,
                2*TitleMenuLayout::gap(titleLayoutNow),versionText,copyrightText);
            if (closeMenuOpen) {
                if (quitBackdrop.capture(ctx.ren,gameTarget)) quitBackdrop.draw(ctx.ren);
                UnifiedMenu::ScopedSkin quitSkin(ctx.ren,rowButtonArt,&quitBackdrop);
                constexpr Uint8 kQuitDimAlpha = 150;
                constexpr Uint8 kQuitWindowAlpha = 236;
                constexpr Uint8 kQuitButtonAlpha = 228;
                constexpr Uint8 kQuitSelectAlpha = 56;
                SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ctx.ren, 0, 0, 0, kQuitDimAlpha);
                SDL_Rect dim{0, 0, titleOutput.width, titleOutput.height};
                SDL_RenderFillRect(ctx.ren, &dim);

                ScopedTextScale quitText(quitScale());
                SDL_Rect modal = quitModalRect();
                SDL_Texture* popupWindowTex = nullptr;
                const Frame* popupWindow = getMenuFrame("window", popupWindowTex);
                if (!popupWindow) popupWindow = getMenuFrame("window.png", popupWindowTex);
                if(UnifiedMenu::enabled())UnifiedMenu::panel(ctx.ren,modal);
                else if (popupWindow && popupWindowTex) {
                    SDL_SetTextureBlendMode(popupWindowTex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureAlphaMod(popupWindowTex, kQuitWindowAlpha);
                    renderFrame(ctx.ren, popupWindowTex, *popupWindow, modal);
                    SDL_SetTextureAlphaMod(popupWindowTex, 255);
                } else {
                    SDL_SetRenderDrawColor(ctx.ren, 26, 32, 42, kQuitWindowAlpha);
                    SDL_RenderFillRect(ctx.ren, &modal);
                    SDL_SetRenderDrawColor(ctx.ren, 170, 190, 220, 255);
                    SDL_RenderDrawRect(ctx.ren, &modal);
                }
                BeginNativeTextOverlay(ctx.ren, ctx.baseScreenW, ctx.baseScreenH, presentDst);
                const auto content=quitLayout().content;
                const int titlePad=std::max(2,int(std::lround(12*quitScale())));
                const int titleBottom=quitResumeBtnRect(modal).y-titlePad;
                TitleMenuText::centered(ctx.ren,{content.x+titlePad,content.y+titlePad,
                    std::max(1,content.w-2*titlePad),std::max(1,titleBottom-content.y-titlePad)},2.f*quitScale(),quitMenu.title);

                SDL_Rect resumeBtn = buttonAnimations.drawRect(10, quitResumeBtnRect(modal), closeMenuSel == 0,
                    ctx.win, titleOutput.width, titleOutput.height);
                SDL_Rect closeBtn = buttonAnimations.drawRect(11, quitCloseBtnRect(modal), closeMenuSel == 1,
                    ctx.win, titleOutput.width, titleOutput.height);
                if(UnifiedMenu::enabled()) {
                    UnifiedMenu::button(ctx.ren,resumeBtn,closeMenuSel==0,false,255,false,rowButtonArt);
                    UnifiedMenu::label(ctx.ren,resumeBtn,UnifiedMenu::Icon::Back,quitMenu.control("resume").label);
                    UnifiedMenu::button(ctx.ren,closeBtn,closeMenuSel==1,true,255,false,rowButtonArt);
                    UnifiedMenu::label(ctx.ren,closeBtn,UnifiedMenu::Icon::Close,quitMenu.control("close").label);
                } else {
                SDL_Texture* popupBtnTex = nullptr;
                const Frame* popupBtnFrame = getMenuFrame("button_genreaic", popupBtnTex);
                if (!popupBtnFrame) popupBtnFrame = getMenuFrame("button_genreaic.png", popupBtnTex);
                if (popupBtnFrame && popupBtnTex) {
                    SDL_SetTextureBlendMode(popupBtnTex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureAlphaMod(popupBtnTex, kQuitButtonAlpha);
                    renderFrame(ctx.ren, popupBtnTex, *popupBtnFrame, resumeBtn);
                    renderFrame(ctx.ren, popupBtnTex, *popupBtnFrame, closeBtn);
                    SDL_SetTextureAlphaMod(popupBtnTex, 255);
                } else {
                    SDL_SetRenderDrawColor(ctx.ren, closeMenuSel == 0 ? 120 : 70, 95, 85, kQuitButtonAlpha);
                    SDL_RenderFillRect(ctx.ren, &resumeBtn);
                    SDL_SetRenderDrawColor(ctx.ren, closeMenuSel == 1 ? 120 : 70, 70, 75, kQuitButtonAlpha);
                    SDL_RenderFillRect(ctx.ren, &closeBtn);
                }
                // Keep selection opacity consistent regardless of textured/fallback button path.
                SDL_SetRenderDrawColor(ctx.ren, 255, 255, 255, kQuitSelectAlpha);
                SDL_Rect selectedBtn = (closeMenuSel == 0) ? resumeBtn : closeBtn;
                SDL_RenderFillRect(ctx.ren, &selectedBtn);
                SDL_SetRenderDrawBlendMode(ctx.ren, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(ctx.ren, 190, 200, 220, 255);
                SDL_RenderRect(ctx.ren, &resumeBtn);
                SDL_RenderRect(ctx.ren, &closeBtn);
                TitleMenuText::centered(ctx.ren,TitleMenuLayout::inset(TitleMenuText::bounds(resumeBtn),2),
                    2.f*quitScale(),quitMenu.control("resume").label);
                TitleMenuText::centered(ctx.ren,TitleMenuLayout::inset(TitleMenuText::bounds(closeBtn),2),
                    2.f*quitScale(),quitMenu.control("close").label);
                }
            }
        }
#if defined(__ANDROID__)
        if(!closeMenuOpen) {
            auto info=buttonAnimations.drawRect(20,androidInfoRect(),false,ctx.win,
                titleOutput.width,titleOutput.height,1.0f);
            if(UnifiedMenu::enabled()) {
                UnifiedMenu::button(ctx.ren,info,false,false,255,false,rowButtonArt);
                UnifiedMenu::icon(ctx.ren,UnifiedMenu::Icon::Info,SDL_Rect{info.x+5,info.y+5,info.w-10,info.h-10},UnifiedMenu::buttonInk(UnifiedMenu::Icon::Info));
            } else {
            SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ctx.ren,26,38,50,220);
            const SDL_FRect background{(float)info.x,(float)info.y,(float)info.w,(float)info.h};
            SDL_RenderFillRect(ctx.ren,&background);
            SDL_SetRenderDrawColor(ctx.ren,255,255,255,255);
            const float cx=info.x+info.w/2.0f,cy=info.y+info.h/2.0f,r=info.w*0.36f;
            for(int segment=0;segment<32;++segment){
                const float a=segment*6.2831853f/32,b=(segment+1)*6.2831853f/32;
                SDL_RenderLine(ctx.ren,cx+std::cos(a)*r,cy+std::sin(a)*r,cx+std::cos(b)*r,cy+std::sin(b)*r);
            }
            SDL_FRect dot{cx-info.w*0.035f,cy-info.h*0.23f,info.w*0.07f,info.h*0.07f};
            SDL_FRect stem{dot.x,cy-info.h*0.07f,dot.w,info.h*0.3f};
            SDL_RenderFillRect(ctx.ren,&dot);SDL_RenderFillRect(ctx.ren,&stem);
            SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_NONE);
            }
        }
#endif
        if (defaultShowFpsCounter) {
            const std::string fpsText = std::string("FPS: ") + std::to_string(menuFps);
            const auto layout=titleLayout();
            const int gap=TitleMenuLayout::gap(layout), right=titleOutput.width-safeInset()-gap;
            const int pad=std::max(2,int(std::lround(5.f*layout.canvas)));
            const auto logo=useNewTitleMenu?TitleMenuLayout::logoBounds(layout,titleMenu.image("logo").width,
                titleMenu.image("logo").height,titleMenu.number("logo_y")):layout.logo;
            const int maxH=std::max(1,int(std::lround(44.f*layout.canvas)));
            int maxW=std::max(1,std::min((titleOutput.width-2*safeInset())/4,right-safeInset()));
            if(logo.w>0 && safeInset()+gap+maxH>logo.y && safeInset()+gap<logo.y+logo.h)
                maxW=std::min(maxW,std::max(1,right-logo.x-logo.w-gap));

            const auto fitted=TitleMenuText::fit({0,0,std::max(1,maxW-2*pad),std::max(1,maxH-2*pad)},
                1.5f*layout.textScale,fpsText);
            if(fitted.units>0) {
                SDL_Rect fpsBadge{right-fitted.size.w-2*pad,safeInset()+gap,
                    fitted.size.w+2*pad,fitted.size.h+2*pad};
                if(UnifiedMenu::enabled())UnifiedMenu::panel(ctx.ren,fpsBadge);
                else {
                    SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_BLEND);
                    SDL_SetRenderDrawColor(ctx.ren,18,25,36,205);
                    SDL_RenderFillRect(ctx.ren,&fpsBadge);
                    SDL_SetRenderDrawBlendMode(ctx.ren,SDL_BLENDMODE_NONE);
                    SDL_SetRenderDrawColor(ctx.ren,176,198,230,255);
                    SDL_RenderRect(ctx.ren,&fpsBadge);
                }
                TitleMenuText::draw(ctx.ren,{fpsBadge.x+pad,fpsBadge.y+pad,fitted.size.w,fitted.size.h},fpsText,fitted);
            }
        }

        SDL_SetRenderScale(ctx.ren,1,1);
        if (ctx.drawNotifications) ctx.drawNotifications(ctx.baseScreenW, ctx.baseScreenH);
        SDL_SetRenderTarget(ctx.ren, nullptr);
        SDL_SetRenderLogicalPresentation(ctx.ren,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderViewport(ctx.ren,nullptr);
        SDL_SetRenderClipRect(ctx.ren,nullptr);
        SDL_SetRenderScale(ctx.ren,1,1);
        SDL_SetRenderDrawColor(ctx.ren, 118, 225, 255, 255); // #76e1ff
        SDL_RenderClear(ctx.ren);
        SDL_RenderCopy(ctx.ren, gameTarget, nullptr, &presentDst);
        FlushNativeTextOverlay(ctx.ren);
        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ctx.ren); IosAppSleep::framePresented();
        titleFrameReady=true;
        FrameRateCaps::wait(frameStartNs,ctx.renderFpsCap ? *ctx.renderFpsCap : 60);
    }
    cleanupMenuAssets();
    return FrontendAction::Quit;
}

