#include "UpdateManifest.h"
#include <iostream>

int main() {
    using namespace AppUpdate;
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        if (!ok) { std::cerr << label << '\n'; ++failures; }
    };
    const auto manifest = nlohmann::json::parse(R"({
        "version": "2.3", "version_id": 24,
        "installer_url": "https://example.com/legacy.exe",
        "installer_urls": {
            "windows": {"x86": "https://example.com/x86.exe", "arm64": "https://example.com/arm64.exe"},
            "linux": {"x64": "https://example.com/linux.tar.gz"},
            "macos": {"default": "https://example.com/universal.dmg"},
            "android": "https://example.com/app.apk",
            "ios": "https://example.com/ios-install"
        }
    })");
    check(installerUrl(manifest, "windows", "x86") == "https://example.com/x86.exe", "Windows arch overrides generic");
    check(installerUrl(manifest, "windows", "arm64") == "https://example.com/arm64.exe", "Windows ARM64");
    check(installerUrl(manifest, "linux", "x64") == "https://example.com/linux.tar.gz", "Linux");
    check(installerUrl(manifest, "macos", "arm64") == "https://example.com/universal.dmg", "Universal macOS");
    check(installerUrl(manifest, "android", "arm") == "https://example.com/app.apk", "Android");
    check(installerUrl(manifest, "ios", "arm64") == "https://example.com/ios-install", "iOS installation page");
    try { installerUrl(manifest, "linux", "arm64"); check(false, "Must reject missing Linux arch"); }
    catch (const std::runtime_error&) {}
    auto legacy = nlohmann::json::parse(R"({"installer_urls":{"x64":"https://example.com/old.exe"}})");
    check(installerUrl(legacy, "windows", "x64") == "https://example.com/old.exe", "Legacy Windows manifest");
    try { installerUrl(legacy, "android", "x64"); check(false, "Must never select Windows package for Android"); }
    catch (const std::runtime_error&) {}
    auto unsafe = nlohmann::json::parse(R"({"installer_urls":{"linux":"file:///tmp/update"}})");
    try { installerUrl(unsafe, "linux", "x64"); check(false, "Reject non-web downloads"); }
    catch (const std::runtime_error&) {}
    const auto splitAndroid = nlohmann::json::parse(R"({"installer_urls":{"android":{
        "arm64":"https://example.com/app-arm64-v8a-release.apk",
        "arm":"https://example.com/app-armeabi-v7a-release.apk",
        "x64":"https://example.com/app-x86_64-release.apk",
        "x86":"https://example.com/app-x86-release.apk"}}})");
    check(installerUrl(splitAndroid, "android", "arm64") == "https://example.com/app-arm64-v8a-release.apk", "Android ARM64 split");
    check(installerUrl(splitAndroid, "android", "x64") == "https://example.com/app-x86_64-release.apk", "Android x64 split");
    try { installerUrl(splitAndroid, "android", "unknown"); check(false, "No fallback to another Android ABI"); }
    catch (const std::runtime_error&) {}
    check(versionId(manifest) == "24", "Numeric build ID");
    check(versionId(nlohmann::json{{"version", "2.3"}}) == "2.3", "Version fallback");
    check(compareVersions("23", "24") < 0, "New build");
    check(compareVersions("24", "24") == 0, "Current build");
    check(compareVersions("25", "24") > 0, "Never downgrade");
    check(compareVersions("2.10", "2.9") > 0, "Numeric version comparison");
    check(compareVersions("2.3.0", "2.3") == 0, "Trailing zero");
    check(compareVersions("2.3-beta", "2.3") < 0, "Prerelease");
    check(compareVersions("999999999999999999999", "1000000000000000000000") < 0, "Large build IDs");
    check(manifestUrl(nlohmann::json{{"windows_update_manifest_url", "https://example.com/stable"}}) ==
          "https://example.com/stable", "Stable remains compatible");
    check(manifestUrl(nlohmann::json{{"update_channel", "nightly"}, {"update_edition", "lite"}}, "windows", "x86") ==
          "https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/nightly-windows-x86-lite/update-manifest.json",
          "Nightly selects platform, architecture and edition");
    check(manifestUrl(nlohmann::json{{"update_channel", "prerelease"}, {"update_edition", "full"}}, "android", "arm64").find(
          "prerelease-android-universal-full/") != std::string::npos, "Android universal channel");
    try { manifestUrl(nlohmann::json{{"update_channel", "typo"}}); check(false, "Reject unknown channels"); }
    catch (const std::runtime_error&) {}
    auto staged=nlohmann::json::parse(R"({
        "version":"3.0.0","version_id":500,
        "installer_urls":{"linux":{"x64":"https://example.com/old.zip"}},
        "channels":{"stable":{"rollout":{"schema":1,"percentage":5,"source_release":"draft-main-570",
        "candidates":{"full":{"version":"3.0.1","version_id":1797701292,"channel":"stable","edition":"full",
        "source_release":"draft-main-570","installer_urls":{"linux":{"x64":"https://example.com/new.zip"}}}}}}}
    })");
    check(versionId(selectStagedStable(staged,0,"full","linux","x64"))=="1797701292","First rollout bucket");
    check(versionId(selectStagedStable(staged,499,"full","linux","x64"))=="1797701292","Last 5% bucket");
    check(versionId(selectStagedStable(staged,500,"full","linux","x64"))=="500","First excluded bucket");
    check(versionId(selectStagedStable(staged,9999,"full","linux","x64"))=="500","Last excluded bucket");
    check(versionId(selectStagedStable(staged,0,"lite","linux","x64"))=="500","Missing edition fallback");
    check(versionId(selectStagedStable(staged,0,"full","android","arm64"))=="500","Missing platform fallback");
    staged["channels"]["stable"]["rollout"]["percentage"]=0;
    check(versionId(selectStagedStable(staged,0,"full","linux","x64"))=="500","Cancelled rollout");
    return failures ? 1 : 0;
}
