#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include "WindowsMenuSkin.h"
#include <atomic>
#include <thread>

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include "UpdateManifest.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct Options {
    std::string mode = "check";
    std::string manifestUrl;
    std::string currentVersion;
    std::string currentVersionId;
    std::string installerUrl;
    std::string latestVersion;
    std::string latestVersionId;
    std::string notes;
    std::filesystem::path appDir;
    std::filesystem::path statusFile;
    DWORD waitPid = 0;
    bool silent = false;
    bool relaunch = false;
};

bool isCheckLikeMode(const std::string& mode) {
    return mode == "check" || mode == "tray";
}

struct Manifest {
    std::string version;
    std::string versionId;
    std::string installerUrl;
    std::string notes;
};

// Runs independently of network I/O so connection stalls cannot freeze the UI.
class UpdateProgressWindow {
public:
    explicit UpdateProgressWindow(bool visible) {
        if (visible) worker = std::thread([this] { run(); });
    }
    ~UpdateProgressWindow() { close(); }
    void close() {
        finished = true;
        if (worker.joinable()) worker.join();
    }
    void update(int value) { percent = value; }
private:
    std::atomic<int> percent{-1};
    std::atomic<bool> finished{false};
    std::thread worker;
    WindowsMenuSkin::Skin* skin=nullptr; // Owned by the UI thread for its lifetime.
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
        auto* self=reinterpret_cast<UpdateProgressWindow*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(message==WM_NCCREATE){
            self=static_cast<UpdateProgressWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(message==WM_CLOSE)return 0;
        if(message==WM_DESTROY){PostQuitMessage(0);return 0;}
        if(message==WM_TIMER && self){
            if(self->finished)DestroyWindow(window);
            else InvalidateRect(window,nullptr,FALSE);
            return 0;
        }
        if(message==WM_ERASEBKGND)return 1;
        if(message==WM_PAINT && self && self->skin){
            PAINTSTRUCT paint{};HDC dc=BeginPaint(window,&paint);
            RECT rect{};GetClientRect(window,&rect);
            HDC buffer=CreateCompatibleDC(dc);HBITMAP bitmap=CreateCompatibleBitmap(dc,rect.right,rect.bottom);
            auto old=SelectObject(buffer,bitmap);
            self->skin->background(buffer,rect);
            SetBkMode(buffer,TRANSPARENT);SetTextColor(buffer,RGB(255,255,255));
            auto font=SelectObject(buffer,GetStockObject(DEFAULT_GUI_FONT));
            RECT title{24,20,rect.right-24,52};
            DrawTextW(buffer,L"UPDATING DORFPLATFORMER",-1,&title,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            const int value=self->percent.load();
            const auto text=value>=0 ? L"Downloading update... "+std::to_wstring(value)+L"%" : std::wstring(L"Connecting to update server...");
            RECT label{24,62,rect.right-24,88};
            DrawTextW(buffer,text.c_str(),-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            self->skin->progress(buffer,RECT{24,104,rect.right-24,128},value,GetTickCount());
            SelectObject(buffer,font);BitBlt(dc,0,0,rect.right,rect.bottom,buffer,0,0,SRCCOPY);
            SelectObject(buffer,old);DeleteObject(bitmap);DeleteDC(buffer);EndPaint(window,&paint);return 0;
        }
        return DefWindowProcW(window, message, w, l);
    }
    void run() {
        WindowsMenuSkin::Skin theme;skin=&theme;
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW type{};
        type.lpfnWndProc = procedure; type.hInstance = instance;
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.lpszClassName = L"DFUpdateProgress";
        RegisterClassW(&type);
        HWND window = CreateWindowW(type.lpszClassName, L"Updating Dorfplatformer Timetravel",
            WS_OVERLAPPED | WS_CAPTION | WS_MINIMIZEBOX,
            CW_USEDEFAULT, CW_USEDEFAULT, 500, 200, nullptr, nullptr, instance, this);
        if (!window) {skin=nullptr;return;}
        ShowWindow(window, SW_SHOWNORMAL);
        SetTimer(window, 1, 30, nullptr);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message); DispatchMessageW(&message);
        }
        skin=nullptr;
    }
};

struct DownloadProgressContext {
    std::filesystem::path statusFile;
    std::string currentVersion;
    std::string currentVersionId;
    Manifest manifest;
    int lastPercent = -1;
    UpdateProgressWindow* window = nullptr;
};

int onDownloadProgress(void* clientp,
                       curl_off_t dltotal,
                       curl_off_t dlnow,
                       curl_off_t ultotal,
                       curl_off_t ulnow);

void writeStatus(const std::filesystem::path& statusFile,
                 const std::string& state,
                 const std::string& detail,
                 const std::string& currentVersion,
                 const std::string& currentVersionId,
                 const std::string& latestVersion = std::string(),
                 const std::string& latestVersionId = std::string()) {
    if (statusFile.empty()) return;
    std::error_code ec;
    const auto parent = statusFile.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
    }
    nlohmann::json json;
    json["state"] = state;
    json["detail"] = detail;
    json["current_version"] = currentVersion;
    json["current_version_id"] = currentVersionId;
    json["latest_version"] = latestVersion;
    json["latest_version_id"] = latestVersionId;
    json["installer_url"] = "";
    json["notes"] = "";
    json["progress"] = 0.0;
    std::ofstream out(statusFile, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return;
    out << json.dump(2);
}

void writeStatus(const std::filesystem::path& statusFile,
                 const std::string& state,
                 const std::string& detail,
                 const std::string& currentVersion,
                 const std::string& currentVersionId,
                 const Manifest& manifest) {
    if (statusFile.empty()) return;
    std::error_code ec;
    const auto parent = statusFile.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
    }
    nlohmann::json json;
    json["state"] = state;
    json["detail"] = detail;
    json["current_version"] = currentVersion;
    json["current_version_id"] = currentVersionId;
    json["latest_version"] = manifest.version;
    json["latest_version_id"] = manifest.versionId;
    json["installer_url"] = manifest.installerUrl;
    json["notes"] = manifest.notes;
    json["progress"] = 0.0;
    std::ofstream out(statusFile, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return;
    out << json.dump(2);
}

void writeStatus(const std::filesystem::path& statusFile,
                 const std::string& state,
                 const std::string& detail,
                 const std::string& currentVersion,
                 const std::string& currentVersionId,
                 const Manifest& manifest,
                 double progress01) {
    if (statusFile.empty()) return;
    std::error_code ec;
    const auto parent = statusFile.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
    }
    nlohmann::json json;
    json["state"] = state;
    json["detail"] = detail;
    json["current_version"] = currentVersion;
    json["current_version_id"] = currentVersionId;
    json["latest_version"] = manifest.version;
    json["latest_version_id"] = manifest.versionId;
    json["installer_url"] = manifest.installerUrl;
    json["notes"] = manifest.notes;
    json["progress"] = std::clamp(progress01, 0.0, 1.0);
    std::ofstream out(statusFile, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return;
    out << json.dump(2);
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (needed <= 0) return std::wstring(text.begin(), text.end());
    std::wstring out((size_t)needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), needed);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

std::wstring quoteWindowsArg(const std::wstring& value) {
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

void showMessage(UINT flags, const std::string& title, const std::string& body) {
    MessageBoxW(nullptr, utf8ToWide(body).c_str(), utf8ToWide(title).c_str(), flags | MB_SETFOREGROUND);
}

size_t writeToString(void* contents, size_t size, size_t nmemb, void* userp) {
    const size_t total = size * nmemb;
    auto* out = static_cast<std::string*>(userp);
    out->append(static_cast<const char*>(contents), total);
    return total;
}

size_t writeToFile(void* contents, size_t size, size_t nmemb, void* userp) {
    const size_t total = size * nmemb;
    auto* out = static_cast<std::ofstream*>(userp);
    out->write(static_cast<const char*>(contents), (std::streamsize)total);
    return out->good() ? total : 0;
}

void setCompatibilityCurlOptions(CURL* curl) {
    if (!curl) return;

    // Older Windows Schannel builds can be temperamental when libcurl negotiates
    // ALPN, so keep updater traffic on plain HTTP/1.1.
    curl_easy_setopt(curl, CURLOPT_SSL_ENABLE_ALPN, 0L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
}

bool httpGetText(const std::string& url, std::string& out, std::string& err) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        err = "curl init failed";
        return false;
    }
    long code = 0;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "DF-New-Updater/1.0");
    setCompatibilityCurlOptions(curl);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &writeToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    if (rc != CURLE_OK || code < 200 || code >= 300) {
        std::ostringstream oss;
        oss << "Request failed (HTTP " << code << ", curl " << (int)rc << ")";
        err = oss.str();
        return false;
    }
    return true;
}

bool httpDownloadFile(const std::string& url,
                      const std::filesystem::path& outPath,
                      std::string& err,
                      DownloadProgressContext* progressCtx = nullptr,
                      bool httpsOnly = false) {
    std::ofstream out(outPath, std::ios::binary);
    if (!out.is_open()) {
        err = "could not open download target";
        return false;
    }
    CURL* curl = curl_easy_init();
    if (!curl) {
        err = "curl init failed";
        return false;
    }
    long code = 0;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    if (httpsOnly) {
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
    }
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "DF-New-Updater/1.0");
    setCompatibilityCurlOptions(curl);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &writeToFile);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    if (progressCtx) {
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &onDownloadProgress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, progressCtx);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    }
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    out.close();
    if (rc != CURLE_OK || code < 200 || code >= 300) {
        std::ostringstream oss;
        oss << "Download failed (HTTP " << code << ", curl " << (int)rc << ")";
        err = oss.str();
        return false;
    }
    return true;
}

BOOL CALLBACK closeWindowForPidProc(HWND hwnd, LPARAM lParam) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return TRUE;

    const DWORD targetPid = static_cast<DWORD>(lParam);
    if (pid == targetPid) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void requestCloseProcess(DWORD pid) {
    if (pid == 0) return;
    EnumWindows(&closeWindowForPidProc, static_cast<LPARAM>(pid));
}

void waitForProcessExit(DWORD pid, DWORD timeoutMs) {
    if (pid == 0) return;

    HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    if (!proc) return;

    requestCloseProcess(pid);
    const DWORD waitRc = WaitForSingleObject(proc, timeoutMs);
    if (waitRc == WAIT_TIMEOUT) {
        TerminateProcess(proc, 0);
        WaitForSingleObject(proc, 5000);
    }
    CloseHandle(proc);
}

int onDownloadProgress(void* clientp,
                       curl_off_t dltotal,
                       curl_off_t dlnow,
                       curl_off_t,
                       curl_off_t) {
    auto* ctx = static_cast<DownloadProgressContext*>(clientp);
    if (!ctx) return 0;
    double progress01 = 0.0;
    if (dltotal > 0) {
        progress01 = (double)dlnow / (double)dltotal;
    }
    const int percent = (int)std::lround(std::clamp(progress01, 0.0, 1.0) * 100.0);
    if (ctx->window) ctx->window->update(dltotal > 0 ? percent : -1);
    if (percent == ctx->lastPercent && percent != 100) {
        return 0;
    }
    ctx->lastPercent = percent;
    std::ostringstream oss;
    if (dltotal > 0) oss << "Downloading installer... " << percent << "%";
    else oss << "Downloading installer...";
    writeStatus(ctx->statusFile, "downloading", oss.str(),
                ctx->currentVersion, ctx->currentVersionId, ctx->manifest, progress01);
    return 0;
}

bool parseArgs(int argc, wchar_t** argv, Options& out) {
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i] ? argv[i] : L"";
        auto nextValue = [&](std::string& target) -> bool {
            if (i + 1 >= argc || !argv[i + 1]) return false;
            const std::wstring value = argv[++i];
            const int needed = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
            if (needed <= 0) {
                target.clear();
                target.reserve(value.size());
                for (wchar_t ch : value) {
                    target.push_back((ch >= 0 && ch <= 0x7f) ? (char)ch : '?');
                }
                return true;
            }
            std::string utf8((size_t)needed, '\0');
            WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, utf8.data(), needed, nullptr, nullptr);
            if (!utf8.empty() && utf8.back() == '\0') utf8.pop_back();
            target = utf8;
            return true;
        };
        if (arg == L"--relaunch") {
            out.relaunch = true;
        } else if (arg == L"--silent") {
            out.silent = true;
        } else if (arg == L"--manifest-url") {
            if (!nextValue(out.manifestUrl)) return false;
        } else if (arg == L"--mode") {
            if (!nextValue(out.mode)) return false;
        } else if (arg == L"--current-version") {
            if (!nextValue(out.currentVersion)) return false;
        } else if (arg == L"--current-version-id") {
            if (!nextValue(out.currentVersionId)) return false;
        } else if (arg == L"--installer-url") {
            if (!nextValue(out.installerUrl)) return false;
        } else if (arg == L"--latest-version") {
            if (!nextValue(out.latestVersion)) return false;
        } else if (arg == L"--latest-version-id") {
            if (!nextValue(out.latestVersionId)) return false;
        } else if (arg == L"--notes") {
            if (!nextValue(out.notes)) return false;
        } else if (arg == L"--wait-pid") {
            if (i + 1 >= argc || !argv[i + 1]) return false;
            out.waitPid = (DWORD)_wtoi(argv[++i]);
        } else if (arg == L"--app-dir") {
            if (i + 1 >= argc || !argv[i + 1]) return false;
            out.appDir = std::filesystem::path(argv[++i]);
        } else if (arg == L"--status-file") {
            if (i + 1 >= argc || !argv[i + 1]) return false;
            out.statusFile = std::filesystem::path(argv[++i]);
        }
    }
    return true;
}

bool loadManifest(const std::string& manifestUrl, Manifest& out, std::string& err) {
    std::string body;
    if (!httpGetText(manifestUrl, body, err)) return false;
    nlohmann::json json;
    try {
        json = nlohmann::json::parse(body);
    } catch (const std::exception& ex) {
        err = std::string("Invalid manifest JSON: ") + ex.what();
        return false;
    }
    if (!json.contains("version") || !json["version"].is_string()) {
        err = "Manifest must contain a string field: version";
        return false;
    }
    const bool hasInstallerUrl = json.contains("installer_url") && json["installer_url"].is_string();
    const bool hasInstallerUrls = json.contains("installer_urls") && json["installer_urls"].is_object();
    if (!hasInstallerUrl && !hasInstallerUrls) {
        err = "Manifest must contain installer_url or installer_urls";
        return false;
    }
    out.version = json["version"].get<std::string>();
    if (json.contains("notes") && json["notes"].is_string()) {
        out.notes = json["notes"].get<std::string>();
    }
    try {
        out.versionId = AppUpdate::versionId(json);
        out.installerUrl = AppUpdate::installerUrl(json);
    } catch (const std::exception& ex) {
        err = ex.what();
        return false;
    }
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        showMessage(MB_ICONERROR, "Updater Error", "Could not read command line arguments.");
        return 1;
    }

    Options options;
    const bool argsOk = parseArgs(argc, argv, options);
    LocalFree(argv);
    if (!argsOk) {
        writeStatus(options.statusFile, "error", "Invalid updater command line arguments.",
                    options.currentVersion, options.currentVersionId);
        return 1;
    }
    struct CompletionNotice {
        const Options& options;
        bool complete = false;
        ~CompletionNotice() {
            if (options.relaunch && !complete)
                showMessage(MB_ICONERROR, "Sandbox updater", "The update did not complete. Open the game again to retry, or reinstall the latest complete package.");
        }
    } outcome{options};
    if (options.currentVersionId.empty()) {
        options.currentVersionId = options.currentVersion;
    }

    if (isCheckLikeMode(options.mode)) {
        if (options.manifestUrl.empty()) {
            writeStatus(options.statusFile, "not_configured", "No update manifest URL was provided.",
                        options.currentVersion, options.currentVersionId);
            return 0;
        }
        writeStatus(options.statusFile, "checking", "Checking for updates...",
                    options.currentVersion, options.currentVersionId);

        curl_global_init(CURL_GLOBAL_DEFAULT);

        Manifest manifest;
        std::string err;
        if (!loadManifest(options.manifestUrl, manifest, err)) {
            writeStatus(options.statusFile, "error", err,
                        options.currentVersion, options.currentVersionId);
            curl_global_cleanup();
            return 1;
        }

        if (AppUpdate::compareVersions(options.currentVersionId, manifest.versionId) >= 0) {
            writeStatus(options.statusFile, "up_to_date", "Already on the latest version.",
                        options.currentVersion, options.currentVersionId, manifest);
            curl_global_cleanup();
            return 0;
        }

        if (options.mode == "tray") {
            options.installerUrl = manifest.installerUrl;
            options.latestVersion = manifest.version;
            options.latestVersionId = manifest.versionId;
            options.notes = manifest.notes;
        } else {
            writeStatus(options.statusFile, "update_available", "Update found.",
                        options.currentVersion, options.currentVersionId, manifest);
            curl_global_cleanup();
            return 0;
        }
    }

    if (options.mode != "install" && options.mode != "tray") {
        writeStatus(options.statusFile, "error", "Unknown updater mode.",
                    options.currentVersion, options.currentVersionId);
        return 1;
    }

    Manifest manifest;
    manifest.version = options.latestVersion;
    manifest.versionId = options.latestVersionId.empty() ? options.latestVersion : options.latestVersionId;
    manifest.installerUrl = options.installerUrl;
    manifest.notes = options.notes;

    if (manifest.installerUrl.empty()) {
        writeStatus(options.statusFile, "error", "No installer URL was provided.",
                    options.currentVersion, options.currentVersionId, manifest.version, manifest.versionId);
        return 1;
    }
    if (manifest.versionId.empty()) {
        manifest.versionId = manifest.version;
    }

    curl_global_init(CURL_GLOBAL_DEFAULT);
    const std::filesystem::path tempRoot =
        std::filesystem::temp_directory_path() / "df-new-updater";
    std::error_code ec;
    std::filesystem::create_directories(tempRoot, ec);
    const std::filesystem::path installerPath = tempRoot / "df-platformer-update.exe";
    writeStatus(options.statusFile, "downloading", "Downloading installer...",
                options.currentVersion, options.currentVersionId, manifest, 0.0);
    std::string err;
    UpdateProgressWindow progressWindow(options.relaunch && !options.silent);
    DownloadProgressContext progressCtx{
        options.statusFile,
        options.currentVersion,
        options.currentVersionId,
        manifest,
        -1,
        &progressWindow
    };
    bool packageInstalled = false;
    // 3.0.0+ package updates reconstruct a separate version directory. The old
    // complete installer remains the fallback only when no index is available.
    std::filesystem::path installRoot;
    for (const auto& candidate : {options.appDir, options.appDir.parent_path(),
            options.appDir.parent_path().parent_path()}) {
        if (!candidate.empty() && std::filesystem::is_regular_file(candidate / "current_version.txt") &&
            std::filesystem::is_regular_file(candidate / "df-launcher.exe")) {
            installRoot = candidate;
            break;
        }
    }
    if (!installRoot.empty()) {
        // Prefer the active version's updater; a previously installed root
        // bootstrapper may still contain an older package helper.
        auto helper = options.appDir / "df-package-updater.exe";
        std::ifstream pointer(installRoot / "current_version.txt");
        std::string activeBuild;
        if (pointer >> activeBuild && !activeBuild.empty() &&
            activeBuild.find_first_not_of("0123456789") == std::string::npos) {
            const auto activeHelper = installRoot / "versions" / activeBuild / "df-package-updater.exe";
            if (std::filesystem::is_regular_file(activeHelper)) helper = activeHelper;
        }
        if (!std::filesystem::is_regular_file(helper)) helper = installRoot / "df-package-updater.exe";
        if (std::filesystem::is_regular_file(helper)) {
            writeStatus(options.statusFile, "downloading", "Checking and downloading changed packages...",
                        options.currentVersion, options.currentVersionId, manifest, 0.0);
            std::wstring command = quoteWindowsArg(helper.wstring()) + L" install --installer-url " +
                quoteWindowsArg(utf8ToWide(manifest.installerUrl)) + L" --root " + quoteWindowsArg(installRoot.wstring());
            if (!options.latestVersionId.empty() &&
                options.latestVersionId.find_first_not_of("0123456789") == std::string::npos)
                command += L" --expected-id " + quoteWindowsArg(utf8ToWide(options.latestVersionId));
            STARTUPINFOW startup{}; startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                nullptr, installRoot.c_str(), &startup, &process)) {
                writeStatus(options.statusFile, "error", "Could not start the package updater.",
                            options.currentVersion, options.currentVersionId, manifest);
                curl_global_cleanup();
                return 1;
            }
            CloseHandle(process.hThread);
            WaitForSingleObject(process.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(process.hProcess, &code);
            CloseHandle(process.hProcess);
            if (code != 0 && code != 3) {
                writeStatus(options.statusFile, "error", "Package update failed; the installed version was preserved.",
                            options.currentVersion, options.currentVersionId, manifest);
                curl_global_cleanup();
                return 1;
            }
            packageInstalled = code == 0;
            if (packageInstalled) {
                progressWindow.close();
                curl_global_cleanup();
            }
        }
    }
    if (!packageInstalled) {
    if (!httpDownloadFile(manifest.installerUrl, installerPath, err, &progressCtx, options.relaunch)) {
        writeStatus(options.statusFile, "error", "Could not download the new installer.",
                    options.currentVersion, options.currentVersionId, manifest);
        curl_global_cleanup();
        return 1;
    }

    writeStatus(options.statusFile, "install_ready", "Installer downloaded. Starting installer...",
                options.currentVersion, options.currentVersionId, manifest, 1.0);
    // The installer takes over with its own installation progress window.
    progressWindow.close();
    std::wstring installerArgs = options.silent
        ? L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /UPDATE=1"
        : L"/SILENT /SUPPRESSMSGBOXES /NORESTART /SP- /UPDATE=1";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    if (options.silent) sei.fMask |= SEE_MASK_FLAG_NO_UI;
    sei.hwnd = nullptr;
    sei.lpVerb = L"open";
    sei.lpFile = installerPath.c_str();
    sei.lpParameters = installerArgs.c_str();
    sei.lpDirectory = options.appDir.empty() ? nullptr : options.appDir.c_str();
    sei.nShow = options.silent ? SW_HIDE : SW_SHOWNORMAL;
    const BOOL started = ShellExecuteExW(&sei);
    curl_global_cleanup();
    if (!started) {
        const DWORD launchErr = GetLastError();
        if (launchErr == ERROR_CANCELLED) {
            writeStatus(options.statusFile, "cancelled", "Installer launch was cancelled.",
                        options.currentVersion, options.currentVersionId, manifest, 1.0);
            return 0;
        }
        writeStatus(options.statusFile, "error", "The installer was downloaded but could not be started.",
                    options.currentVersion, options.currentVersionId, manifest);
        return 1;
    }
    writeStatus(options.statusFile, "installing", "Installing update...",
                options.currentVersion, options.currentVersionId, manifest, 1.0);
    WaitForSingleObject(sei.hProcess, INFINITE);
    DWORD installerExitCode = 1;
    GetExitCodeProcess(sei.hProcess, &installerExitCode);
    CloseHandle(sei.hProcess);
    if (installerExitCode != 0) {
        writeStatus(options.statusFile, "error", "Installer failed.",
                    options.currentVersion, options.currentVersionId, manifest, 1.0);
        return 1;
    }
    } // Complete-installer fallback
    if (options.relaunch) {
        std::filesystem::path launcher;
        for (const auto& candidate : {options.appDir / "df-launcher.exe",
                options.appDir.parent_path() / "df-launcher.exe",
                options.appDir.parent_path().parent_path() / "df-launcher.exe"}) {
            if (std::filesystem::is_regular_file(candidate)) { launcher = candidate; break; }
        }
        if (launcher.empty()) return 1;
        SHELLEXECUTEINFOW launch{}; launch.cbSize = sizeof(launch);
        launch.lpVerb = L"open"; launch.lpFile = launcher.c_str(); launch.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&launch)) return 1;
        outcome.complete = true;
        return 0;
    }
    if (options.waitPid != 0) {
        writeStatus(options.statusFile, "installing", "Update installed. Closing running game...",
                    options.currentVersion, options.currentVersionId, manifest, 1.0);
        waitForProcessExit(options.waitPid, 10000);
        writeStatus(options.statusFile, "relaunch_ready", "Update installed. Relaunching game...",
                    options.currentVersion, options.currentVersionId, manifest, 1.0);
    } else {
        writeStatus(options.statusFile, "up_to_date", "Update installed.",
                    options.currentVersion, options.currentVersionId, manifest);
    }
    return 0;
}
