#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include "LauncherVersions.h"
#include "WindowsArmPolicy.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {
constexpr const wchar_t* kLauncherAppUserModelId = L"Benno111.DorfplatformerTimetravel.Launcher";
using LauncherVersions::InstalledVersion;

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

std::string wideToUtf8(const std::wstring& text) {
    if (text.empty()) return std::string();
    if (text.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) return std::string();
    const int sourceLength = static_cast<int>(text.size());
    const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        text.data(), sourceLength, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return std::string();
    std::string out((size_t)needed, '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), sourceLength,
            out.data(), needed, nullptr, nullptr) != needed) return std::string();
    return out;
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    if (text.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) return std::wstring();
    const int sourceLength = static_cast<int>(text.size());
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        text.data(), sourceLength, nullptr, 0);
    if (needed <= 0) return std::wstring();
    std::wstring out((size_t)needed, L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), sourceLength,
            out.data(), needed) != needed) return std::wstring();
    return out;
}

std::string trimCopy(std::string text) {
    auto notSpace = [](unsigned char ch) { return ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n'; };
    text.erase(text.begin(), std::find_if(text.begin(), text.end(), notSpace));
    text.erase(std::find_if(text.rbegin(), text.rend(), notSpace).base(), text.end());
    return text;
}

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return std::string();
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string readCurrentVersionId(const std::filesystem::path& rootDir) {
    const std::filesystem::path currentVersionFile = rootDir / "current_version.txt";
    std::ifstream in(currentVersionFile);
    if (!in.is_open()) return std::string();
    std::string value;
    std::getline(in, value);
    return trimCopy(value);
}

std::string findHighestInstalledVersionId(const std::filesystem::path& rootDir) {
    const auto versions = LauncherVersions::scan(rootDir);
    return versions.empty() ? std::string() : versions.front().id;
}

void showError(const std::wstring& message) {
    OutputDebugStringW((L"Dorfplatformer Launcher: " + message + L"\n").c_str());
}

bool hasArg(int argc, wchar_t** argv, const wchar_t* expected) {
    if (!expected) return false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && _wcsicmp(argv[i], expected) == 0) {
            return true;
        }
    }
    return false;
}

std::string argValue(int argc, wchar_t** argv, const wchar_t* expected) {
    if (!expected) return std::string();
    for (int i = 1; i + 1 < argc; ++i) {
        if (argv[i] && _wcsicmp(argv[i], expected) == 0) {
            return wideToUtf8(argv[i + 1] ? argv[i + 1] : L"");
        }
    }
    return std::string();
}

std::vector<std::wstring> forwardedGameArgs(int argc, wchar_t** argv) {
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        if (_wcsicmp(argv[i], L"--version-id") == 0) {
            ++i;
            continue;
        }
        if (_wcsicmp(argv[i], L"--pick-version") == 0 ||
            _wcsicmp(argv[i], L"--tray") == 0) {
            continue;
        }
        args.emplace_back(argv[i]);
    }
    return args;
}

bool launchTrayOnly(const std::filesystem::path& rootDir) {
    HANDLE existingMutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\DFNewTrayAppMutex");
    if (existingMutex) {
        CloseHandle(existingMutex);
        return true;
    }

    std::string versionId = readCurrentVersionId(rootDir);
    if (!LauncherVersions::findNumeric(rootDir, versionId)) {
        versionId = findHighestInstalledVersionId(rootDir);
    }
    if (versionId.empty()) {
        showError(L"No installed tray companion version was found.");
        return false;
    }

    const std::filesystem::path trayExe = rootDir / "versions" / utf8ToWide(versionId) / "df-tray.exe";
    if (!std::filesystem::exists(trayExe)) {
        std::wstring msg = L"The tray companion could not be launched:\n\n" + trayExe.wstring();
        showError(msg);
        return false;
    }

    std::wstring cmdLine = quoteWindowsArg(trayExe.wstring());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');
    const BOOL started = CreateProcessW(
        trayExe.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NEW_PROCESS_GROUP,
        nullptr,
        trayExe.parent_path().c_str(),
        &si,
        &pi);
    if (!started) {
        std::wstringstream ss;
        ss << L"Could not launch the tray companion.\n\nWin32 error: " << GetLastError();
        showError(ss.str());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetCurrentProcessExplicitAppUserModelID(kLauncherAppUserModelId);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    wchar_t modulePathBuf[MAX_PATH] = {};
    const DWORD moduleLen = GetModuleFileNameW(nullptr, modulePathBuf, (DWORD)std::size(modulePathBuf));
    if (moduleLen == 0 || moduleLen >= std::size(modulePathBuf)) {
        if (argv) LocalFree(argv);
        showError(L"Could not resolve the launcher path.");
        return 1;
    }

    const std::filesystem::path launcherPath(modulePathBuf);
    const std::filesystem::path rootDir = launcherPath.parent_path();

    const bool trayOnly = argv && hasArg(argc, argv, L"--tray");
    const std::string requestedVersionId = argv ? argValue(argc, argv, L"--version-id") : std::string();
    const std::vector<std::wstring> gameArgs = argv ? forwardedGameArgs(argc, argv) : std::vector<std::wstring>();
    if (trayOnly) {
        if (argv) LocalFree(argv);
        return launchTrayOnly(rootDir) ? 0 : 1;
    }

    if (!WindowsArmPolicy::allowStartup()) {
        if (argv) LocalFree(argv);
        return WindowsArmPolicy::unsupportedExitCode;
    }

    // Explicit requests must never silently launch a different build.
    std::optional<InstalledVersion> directVersion;
    if (argv && hasArg(argc, argv, L"--version-id")) {
        directVersion = LauncherVersions::findNumeric(rootDir, requestedVersionId);
        if (!directVersion) {
            if (argv) LocalFree(argv);
            return 2;
        }
    } else {
        directVersion = LauncherVersions::findNumeric(rootDir, readCurrentVersionId(rootDir));
        if (!directVersion) {
            const auto versions = LauncherVersions::scan(rootDir);
            if (!versions.empty()) directVersion = versions.front();
        }
    }
    const InstalledVersion* selectedVersion = directVersion ? &*directVersion : nullptr;
    if (!selectedVersion) {
        if (argv) LocalFree(argv);
        showError(L"The selected game version is no longer installed.");
        return 1;
    }

    const std::filesystem::path gameDir = selectedVersion->dir;
    const std::filesystem::path gameExe = selectedVersion->gameExe;
    if (!LauncherVersions::executableExists(gameExe)) {
        std::wstring msg = L"The selected game version could not be launched:\n\n" + gameExe.wstring();
        if (argv) LocalFree(argv);
        showError(msg);
        return 1;
    }

    std::wstring cmdLine = quoteWindowsArg(gameExe.wstring());
    for (const std::wstring& arg : gameArgs) {
        cmdLine += L" ";
        cmdLine += quoteWindowsArg(arg);
    }
    if (argv) LocalFree(argv);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');
    const BOOL started = CreateProcessW(
        gameExe.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        0,
        nullptr,
        gameDir.c_str(),
        &si,
        &pi);
    if (!started) {
        std::wstringstream ss;
        ss << L"Could not start the selected game version.\n\nWin32 error: " << GetLastError();
        showError(ss.str());
        return 1;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
