#include "GameSandbox.h"
#include "EditionPolicy.h"
#include "AndroidRetirement.h"
#include "SavedLevels.h"
#include <fstream>
#include "BuildInfo.h"
#include "AssetPath.h"
#include "LevelLoadSafety.h"
#include "DataExecutionProtection.h"
#include <new>
#include <stdexcept>
#include "IntegratedLevelServer.h"
#include <memory>
#include "NetworkTransport.h"
#include "Platform.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <regex>
#include <thread>
#include <vector>
#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif
#if defined(HAVE_CURL) && HAVE_CURL
#include <curl/curl.h>
#endif

namespace {
std::mutex g_levelServerMutex;
std::string g_levelServerUrl;
std::string g_levelServerAuthToken;
std::string g_levelServerAccountUsername;
LocalServer::Preferences g_localServer;
bool g_localServerLoaded=false;
std::shared_ptr<IntegratedLevelServer::Service> g_integratedServer;
// The public URL and its credentials are retained, never copied into local mode.
std::filesystem::path localServerSettingsPath() {
    return std::filesystem::u8path(GetAppSaveRootPath())/"local-level-server.txt";
}
bool localServerAllowed() { return !Edition::lite && !AndroidRetirement::active(); }
void loadLocalServerLocked() {
    if(g_localServerLoaded) return;
    g_localServerLoaded=true;
    std::ifstream in(localServerSettingsPath());
    if(in) g_localServer=LocalServer::read(in);
}
bool localServerEnabledLocked() {
    loadLocalServerLocked();
    return localServerAllowed() && g_localServer.enabled;
}
void syncIntegratedServerLocked() {
    if(!localServerEnabledLocked()||!g_localServer.integrated) {
        if(g_integratedServer) g_integratedServer->share("");
        g_integratedServer.reset();
        return;
    }
    try {
        if(!g_integratedServer||!g_integratedServer->ready())
            g_integratedServer=std::make_shared<IntegratedLevelServer::Service>(
                std::filesystem::u8path(GetAppSaveRootPath())/"integrated-level-server"/"levels");
        g_integratedServer->share(g_localServer.lanUrl);
    } catch(...) {
        g_integratedServer.reset();
        SDL_Log("Integrated server could not initialize.");
    }
}
std::shared_ptr<IntegratedLevelServer::Service> activeIntegratedServer() {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    return localServerEnabledLocked()&&g_localServer.integrated?g_integratedServer:nullptr;
}

bool isHttpUrl(const std::string& path) {
    if (path.size() < 8) return false;
    std::string prefix;
    prefix.resize(std::min<size_t>(8, path.size()));
    std::transform(path.begin(), path.begin() + prefix.size(), prefix.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return prefix.rfind("http://", 0) == 0 || prefix.rfind("https://", 0) == 0;
}

// Never send the account credential to arbitrary assets, other origins or redirects.
std::string downloadCredential(const std::string& url) {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    if(localServerEnabledLocked()) return {};
    auto base = g_levelServerUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (base.empty() || !isHttpUrl(base) || url.rfind(base + "/", 0) != 0) return {};
    const auto path = url.substr(base.size());
    static const std::regex allowed(R"(^(/levels/[A-Za-z0-9_-]{1,160}/data\.json|/downloads/[a-f0-9]{32}|/api/profile)$)");
    return std::regex_match(path, allowed) ? g_levelServerAuthToken : std::string{};
}

bool shouldLogAssetPath(const std::string& path) {
    if (path.empty()) return false;
    if (path.rfind("assets/", 0) == 0) return true;
    if (path.find("/assets/") != std::string::npos) return true;
    if (path.find("\\assets\\") != std::string::npos) return true;
    return false;
}

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    std::filesystem::path p(a);
    p /= b;
    return p.lexically_normal().string();
}

std::string resolveFromBasePath(const std::string& path) {
    const char* basePath = SDL_GetBasePath();
    if (!basePath || !*basePath) {
        return {};
    }
    const std::string base(basePath);
    const std::string candidate = joinPath(base, path);
    if (std::filesystem::exists(std::filesystem::path(candidate))) {
        return candidate;
    }
    return {};
}

#if defined(__ANDROID__)
std::string androidHttpGetViaJava(const std::string& url, int timeoutMs, const std::string& token = {}) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return {};
    jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!activity) return {};
    jclass cls = env->GetObjectClass(activity);
    if (!cls) {
        env->DeleteLocalRef(activity);
        return {};
    }
    jmethodID mid = token.empty() ? env->GetStaticMethodID(cls, "httpGet", "(Ljava/lang/String;I)Ljava/lang/String;") :
        env->GetStaticMethodID(cls, "httpGetAuthenticated", "(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/String;");
    if (!mid) {
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
        SDL_Log("NET: Java fallback missing MainActivity.httpGet(String,int)");
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return {};
    }
    jstring jurl = env->NewStringUTF(url.c_str());
    if (!jurl) {
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return {};
    }
    jstring jtoken = token.empty() ? nullptr : env->NewStringUTF(token.c_str());
    jstring jout = nullptr;
    if (token.empty()) jout = static_cast<jstring>(PerformJavaNetworkObject(env, cls, mid, {jurl}, (jint)timeoutMs));
    else if (jtoken) jout = static_cast<jstring>(PerformJavaNetworkObject(env, cls, mid, {jurl, jtoken}, (jint)timeoutMs));
    if (jtoken) env->DeleteLocalRef(jtoken);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        SDL_Log("NET: Java fallback exception in MainActivity.httpGet");
        env->DeleteLocalRef(jurl);
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return {};
    }
    std::string out;
    bool memoryError = false;
    if (jout) {
        const auto length=static_cast<size_t>(env->GetStringUTFLength(jout));
        if(length>LevelLoadSafety::readLimit) memoryError=true;
        else {
            const char* chars = env->GetStringUTFChars(jout, nullptr);
            if (chars) {
                try { out.assign(chars,length); } catch (...) { memoryError=true; }
                env->ReleaseStringUTFChars(jout, chars);
            } else {
                if(env->ExceptionCheck()) env->ExceptionClear();
                memoryError=true;
            }
        }
        env->DeleteLocalRef(jout);
    }
    env->DeleteLocalRef(jurl);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    if(memoryError || out=="DF_HTTP_MEMORY_LIMIT_EXCEEDED") {
        if(LevelLoadSafety::readLimit!=std::numeric_limits<size_t>::max()) throw LevelLoadSafety::MemoryError{};
        return {};
    }
    return out;
}
#endif
} // namespace

std::string ResolveAssetPath(const std::string& path) {
    if (isHttpUrl(path)) return path;
#if defined(__ANDROID__)
    constexpr const char* kPrefix = "assets/";
    if (path.rfind(kPrefix, 0) == 0) {
        return path.substr(7);
    }
#endif
    if (path.empty()) return path;
    const std::filesystem::path p(path);
    if (p.is_absolute()) {
        if (shouldLogAssetPath(path)) {
            SDL_Log("ASSET PATH: absolute input='%s' exists=%d", path.c_str(),
                    std::filesystem::exists(p) ? 1 : 0);
        }
        return path;
    }
    if (std::filesystem::exists(p)) {
        if (shouldLogAssetPath(path)) {
            SDL_Log("ASSET PATH: cwd input='%s' resolved='%s' exists=1",
                    path.c_str(), path.c_str());
        }
        return path;
    }
    const std::string fromBase = resolveFromBasePath(path);
    if (!fromBase.empty()) {
        if (shouldLogAssetPath(path)) {
            SDL_Log("ASSET PATH: base input='%s' resolved='%s' exists=1",
                    path.c_str(), fromBase.c_str());
        }
        return fromBase;
    }
    if (shouldLogAssetPath(path)) {
        SDL_Log("ASSET PATH: unresolved input='%s' (cwd/base not found)", path.c_str());
    }
    return path;
}

static std::string readTextContent(const std::string& path, bool updateManifest) {
    // All requests to the reserved virtual origin are handled in-process.
    // Even stale level URLs or a stopped host must never reach external DNS.
    const std::string virtualOrigin=LocalServer::integratedUrl;
    if(path==virtualOrigin||path.rfind(virtualOrigin+"/",0)==0) {
        if(updateManifest)return {};
        const auto service=activeIntegratedServer();
        if(!service)return {};
        const auto response=service->request("GET",path.substr(virtualOrigin.size()),"",PLATFORMER_CLIENT_VERSION_ID);
        LevelLoadSafety::checkReadSize(response.body.size());
        return response.status==200?response.body:std::string{};
    }
    const std::string resolved = ResolveAssetPath(path);
    if (Edition::lite && isHttpUrl(resolved) && !updateManifest) return {};
    const auto token = updateManifest ? std::string{} : downloadCredential(resolved);
#if defined(HAVE_CURL) && HAVE_CURL
    if (isHttpUrl(resolved)) {
        const auto t0 = std::chrono::steady_clock::now();
        SDL_Log("NET: begin GET %s", resolved.c_str());
        CURL* curl = curl_easy_init();
        if (!curl) {
            SDL_Log("NET: curl_easy_init failed for %s", resolved.c_str());
            return {};
        }
        std::string body;
        curl_easy_setopt(curl, CURLOPT_URL, resolved.c_str());
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, token.empty() ? 1L : 0L);
        struct curl_slist* authHeaders = nullptr;
        if (!token.empty()) {
            authHeaders = curl_slist_append(nullptr, ("Authorization: Bearer " + token).c_str());
            if (!authHeaders) { curl_easy_cleanup(curl); return {}; }
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, authHeaders);
        }
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, PLATFORMER_CLIENT_USER_AGENT);
        const size_t limit=updateManifest?std::min<size_t>(LevelLoadSafety::readLimit,1024u*1024u):LevelLoadSafety::readLimit;
        struct TextResponse { std::string* body; size_t limit; bool memoryError=false; } response{&body,limit};
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
                         +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
                             auto& response = *static_cast<TextResponse*>(userdata);
                             if (!LevelLoadSafety::canAppend(response.body->size(),size,nmemb,response.limit)) {
                                 response.memoryError=true; return 0;
                             }
                             const size_t bytes=size*nmemb;
                             // Exceptions must never unwind through libcurl's C callback.
                             try { response.body->append(ptr, bytes); }
                             catch (...) { response.memoryError=true; return 0; }
                             return bytes;
                         });
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        const CURLcode rc = PerformNetworkRequest(curl, updateManifest ? nullptr : &body);
        long code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        double totalSecs = 0.0;
        curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &totalSecs);
        curl_easy_cleanup(curl);
        if (authHeaders) curl_slist_free_all(authHeaders);
        if (response.memoryError) {
            if (LevelLoadSafety::readLimit!=std::numeric_limits<size_t>::max()) throw LevelLoadSafety::MemoryError{};
            return {};
        }
        const auto t1 = std::chrono::steady_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
        if (rc == CURLE_ABORTED_BY_CALLBACK || code == 426) return {};
        if (rc != CURLE_OK || code < 200 || code >= 300) {
            SDL_Log("NET: fail GET %s code=%ld curl=%d elapsed_ms=%lld curl_total=%.3fs",
                    resolved.c_str(), code, (int)rc, (long long)ms, totalSecs);
#if defined(__ANDROID__)
            const std::string fallback = androidHttpGetViaJava(resolved, 10000, token);
            if (!fallback.empty()) {
                SDL_Log("NET: Java fallback GET ok %s bytes=%d", resolved.c_str(), (int)fallback.size());
                return fallback;
            }
            SDL_Log("NET: Java fallback GET failed %s", resolved.c_str());
#endif
            return {};
        }
        SDL_Log("NET: ok GET %s code=%ld bytes=%d elapsed_ms=%lld curl_total=%.3fs",
                resolved.c_str(), code, (int)body.size(), (long long)ms, totalSecs);
        return body;
    }
#else
    if (isHttpUrl(resolved)) {
#if defined(__ANDROID__)
        // Android builds intentionally do not require libcurl.  Keep remote reads
        // (including the slim menu's server requests) on the Java networking
        // bridge, just like the legacy mobile UI's account requests.
        SDL_Log("NET: using Java GET because curl support is disabled: %s", resolved.c_str());
        const std::string body = androidHttpGetViaJava(resolved, 10000, token);
        if (!body.empty()) {
            SDL_Log("NET: Java GET ok %s bytes=%d", resolved.c_str(), (int)body.size());
            return body;
        }
        SDL_Log("NET: Java GET failed %s", resolved.c_str());
#else
        SDL_Log("NET: HTTP requested but curl support is disabled at build time (HAVE_CURL=0): %s",
                resolved.c_str());
#endif
        return {};
    }
#endif
    constexpr int kAssetReadAttempts = 3;
    for (int attempt = 1; attempt <= kAssetReadAttempts; ++attempt) {
        SDL_IOStream* io = SDL_IOFromFile(resolved.c_str(), "rb");
        if (!io) {
            if (attempt == kAssetReadAttempts) {
                if (shouldLogAssetPath(path)) {
                    SDL_Log("ASSET READ: failed path='%s' resolved='%s' err='%s'",
                            path.c_str(), resolved.c_str(), SDL_GetError());
                }
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        const Sint64 sz = SDL_GetIOSize(io);
        if (sz <= 0) {
            SDL_CloseIO(io);
            if (attempt == kAssetReadAttempts) {
                if (shouldLogAssetPath(path)) {
                    SDL_Log("ASSET READ: empty/unreadable path='%s' resolved='%s' size=%lld",
                            path.c_str(), resolved.c_str(), (long long)sz);
                }
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        // Reject unrepresentable or over-budget sizes before allocating.
        if (static_cast<Uint64>(sz)>std::numeric_limits<size_t>::max() ||
            static_cast<Uint64>(sz)>LevelLoadSafety::readLimit) {
            SDL_CloseIO(io);
            throw LevelLoadSafety::MemoryError{};
        }
        std::unique_ptr<SDL_IOStream,decltype(&SDL_CloseIO)> stream(io,SDL_CloseIO);
        std::string data(static_cast<size_t>(sz),'\0');
        const size_t got=SDL_ReadIO(stream.get(),data.data(),data.size());
        stream.reset();
        if (got != data.size()) {
            if (attempt == kAssetReadAttempts) {
                if (shouldLogAssetPath(path)) {
                    SDL_Log("ASSET READ: short read path='%s' resolved='%s' got=%d expected=%d",
                            path.c_str(), resolved.c_str(), (int)got, (int)data.size());
                }
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        if (shouldLogAssetPath(path)) {
            SDL_Log("ASSET READ: ok path='%s' resolved='%s' bytes=%d",
                    path.c_str(), resolved.c_str(), (int)data.size());
        }
        return data;
    }
    return {};
}

std::string ReadTextFile(const std::string& path) {
    auto body=readTextContent(path,false);
    // Verify the actual pages of scoped, untrusted level reads, including
    // downloads and the Android JNI bridge. Other ordinary heap allocations
    // already inherit the checked process NX policy without per-read scans.
    if (DataExecutionProtection::required &&
        LevelLoadSafety::readLimit!=std::numeric_limits<std::size_t>::max() &&
        !DataExecutionProtection::dataRangeIsNx(body.data(),body.size())) {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR,"Level source buffer is not verified as non-executable");
        throw LevelLoadSafety::MemoryError{};
    }
    return body;
}

std::string ReadUpdateManifest(const std::string& url) {
    if (!isHttpUrl(url)) return {};
    auto body = readTextContent(url, true);
    return body.size() <= 1024 * 1024 ? body : std::string();
}

std::future<std::string> ReadTextFileAsync(std::string path) {
    return SubmitNetworkOperation([path = std::move(path)] { return ReadTextFile(path); });
}

bool FileExists(const std::string& path) {
    const std::string resolved = ResolveAssetPath(path);
    if (isHttpUrl(resolved)) return false;
    SDL_IOStream* io = SDL_IOFromFile(resolved.c_str(), "rb");
    if (!io) return false;
    SDL_CloseIO(io);
    return true;
}

std::string GetAppSaveRootPath() {
    if (auto root = GameSandbox::saveRootOverride(); !root.empty()) return root;
#if defined(__ANDROID__)
    const char* ext = SDL_GetAndroidExternalStoragePath();
    if (ext && *ext) {
        // SDL external path is usually:
        // /storage/emulated/0/Android/data/<package>/files
        // For user-visible saves, migrate to:
        // /storage/emulated/0/Android/media/<package>/DorfplatformerTimetravel
        std::string base(ext);
        const std::string marker = "/Android/data/";
        const std::size_t dataPos = base.find(marker);
        if (dataPos != std::string::npos) {
            const std::size_t pkgStart = dataPos + marker.size();
            const std::size_t pkgEnd = base.find('/', pkgStart);
            const std::string pkg = (pkgEnd == std::string::npos)
                ? base.substr(pkgStart)
                : base.substr(pkgStart, pkgEnd - pkgStart);
            if (!pkg.empty()) {
                std::filesystem::path mediaRoot = base.substr(0, dataPos);
                mediaRoot /= "Android";
                mediaRoot /= "media";
                mediaRoot /= pkg;
                mediaRoot /= Edition::storageName;
                std::error_code ec;
                std::filesystem::create_directories(mediaRoot, ec);
                if (!ec) return mediaRoot.string();
            }
        }
        std::filesystem::path fallback(base);
        fallback /= Edition::storageName;
        std::error_code ec;
        std::filesystem::create_directories(fallback, ec);
        return fallback.string();
    }
#endif
#if PLATFORMER_IOS
    if (const char* documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS); documents && *documents) {
        std::filesystem::path documentsRoot(documents);
        documentsRoot /= Edition::storageName;
        std::error_code ec;
        std::filesystem::create_directories(documentsRoot, ec);
        if (!ec) {
            return documentsRoot.string();
        }
        SDL_Log("SAVE PATH: could not create iOS documents save root '%s': %s",
                documentsRoot.string().c_str(),
                ec.message().c_str());
    }
#endif
    std::string base = Edition::lite ? "lite-data" : ".";
    char* prefPath = SDL_GetPrefPath("Benno111", Edition::storageName);
    if (prefPath) {
        base = prefPath;
        SDL_free(prefPath);
    }
    std::error_code ec;
    std::filesystem::create_directories(base, ec);
    return base;
}

LocalServer::Preferences GetLocalServerPreferences() {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    loadLocalServerLocked();
    auto prefs=g_localServer;
    if(!localServerAllowed()) {prefs.enabled=false;prefs.integrated=false;}
    return prefs;
}
bool SaveLocalServerPreferences(const LocalServer::Preferences& prefs) {
    if(!localServerAllowed()) return false;
    const auto url=LocalServer::normalize(prefs.url);
    const auto lan=LocalServer::normalizeLan(prefs.lanUrl);
    if(url.empty()||(!prefs.lanUrl.empty()&&lan.empty())) return false;
    const LocalServer::Preferences normalized{prefs.enabled,url,prefs.enabled&&prefs.integrated,lan};
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    const auto path=localServerSettingsPath();
    auto temporary=path; temporary+=".tmp";
    std::error_code ec;
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(temporary,ec))) return false;
    {
        std::ofstream out(temporary,std::ios::trunc);
        if(!out || !LocalServer::write(out,normalized)) return false;
        out.flush();
        if(!out.good()) return false;
    }
    if(!SavedLevels::replaceFile(temporary,path)) {
        std::filesystem::remove(temporary,ec);
        return false;
    }
    g_localServer=normalized;
    g_localServerLoaded=true;
    syncIntegratedServerLocked();
    return true;
}

void SetLevelServerUrl(const std::string& url) {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    g_levelServerUrl = url;
    syncIntegratedServerLocked();
}
std::string IntegratedLevelServerStatus() {
    const auto service=activeIntegratedServer();
    return service?service->status():"Integrated server unavailable.";
}
bool UploadIntegratedLevel(const std::string& payload,std::string& status) {
    const auto service=activeIntegratedServer();
    if(!service){status="Integrated server unavailable.";return false;}
    const auto response=service->request("PUT","/api/local/upload",payload,PLATFORMER_CLIENT_VERSION_ID);
    if(response.status==200){status="Uploaded to the integrated server.";return true;}
    status="Integrated upload failed ("+std::to_string(response.status)+").";
    try{
        const auto result=nlohmann::json::parse(response.body);
        status=result.at("error").at("message").get<std::string>();
    }catch(...){}
    return false;
}

std::string GetLevelServerUrl() {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    return localServerEnabledLocked()?g_localServer.activeUrl():g_levelServerUrl;
}

void SetLevelServerAuthToken(const std::string& token) {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    g_levelServerAuthToken = token;
}

std::string GetLevelServerAuthToken() {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    return localServerEnabledLocked()?std::string{}:g_levelServerAuthToken;
}

void SetLevelServerAccountUsername(const std::string& username) {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    g_levelServerAccountUsername = username;
}

std::string GetLevelServerAccountUsername() {
    std::lock_guard<std::mutex> lock(g_levelServerMutex);
    return localServerEnabledLocked()?std::string{}:g_levelServerAccountUsername;
}


void RevokeLevelServerSession() {
    std::string base = GetLevelServerUrl();
    const std::string token = GetLevelServerAuthToken();
    if (base.empty() || token.empty()) return;
    while (!base.empty() && base.back() == '/') base.pop_back();
#if defined(__ANDROID__)
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (env) {
        jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
        if (cls) {
            jmethodID mid = env->GetStaticMethodID(cls, "gameServerLogout",
                "(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/String;");
            if (mid) {
                jstring jBase = env->NewStringUTF(base.c_str());
                jstring jToken = env->NewStringUTF(token.c_str());
                jobject result = PerformJavaNetworkObject(env, cls, mid, {jBase, jToken}, (jint)5000);
                if (env->ExceptionCheck()) env->ExceptionClear();
                if (result) env->DeleteLocalRef(result);
                if (jBase) env->DeleteLocalRef(jBase);
                if (jToken) env->DeleteLocalRef(jToken);
                env->DeleteLocalRef(cls);
                return;
            }
            env->DeleteLocalRef(cls);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
#endif
#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) return;
    curl_easy_setopt(curl, CURLOPT_USERAGENT, PLATFORMER_CLIENT_USER_AGENT);
    const std::string url = base + "/api/auth/logout";
    const std::string auth = "Authorization: Bearer " + token;
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
    headers = curl_slist_append(headers, auth.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "{}");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t count, void* data) -> size_t {
            auto& out = *static_cast<std::string*>(data);
            const size_t bytes = size * count;
            if (bytes <= 64 * 1024 - out.size()) out.append(ptr, bytes);
            return bytes;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    (void)PerformNetworkRequest(curl, &respBody);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
#endif
}
