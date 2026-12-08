#include "LauncherVersions.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace LauncherVersions;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const auto root = fs::temp_directory_path() / ("df-launcher-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    try {
        require(scan(root).empty(), "missing versions directory must return an empty list");
        for (const char* id : {"2", "10", "0010", "999999999999999999999999999999", "preview"}) {
            auto dir = root / "versions" / id;
            fs::create_directories(dir);
            std::ofstream(dir / "platformer.exe").put('x');
        }
        fs::create_directories(root / "versions" / "99" / "platformer.exe");
        fs::create_directories(root / "versions" / "100");
        auto direct = findNumeric(root, "10");
        require(direct && direct->id == "10" && direct->gameExe == root / "versions" / "10" / "platformer.exe", "direct lookup must select the exact installed version");
        for (const char* id : {"99", "100", "../10", "10/..", "10.", "preview", ""})
            require(!findNumeric(root, id), "invalid, missing or nonnumeric direct lookup must fall back");
        auto versions = scan(root);
        require(versions.size() == 5, "only actual executable files count as installed");
        require(versions[0].id == "999999999999999999999999999999" && versions[1].id == "10" && versions[2].id == "0010" && versions[3].id == "2" && versions[4].id == "preview", "numeric ordering must be deterministic and overflow-safe");
        for (const auto& version : versions) require(version.version.empty(), "scan must not load display metadata");
        require(find(versions, "preview") != nullptr && find(versions, "100") == nullptr, "fallback must support exact named versions");
        fs::remove(root / "versions" / "10" / "platformer.exe");
        require(!findNumeric(root, "10"), "direct lookup must not reuse stale installs");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
