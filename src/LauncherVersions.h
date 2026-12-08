#pragma once
#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace LauncherVersions {
struct InstalledVersion {
    std::string id;
    std::string version;
    std::filesystem::path dir;
    std::filesystem::path gameExe;
};

inline bool numeric(std::string_view id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; });
}

inline std::string_view significantDigits(std::string_view id) {
    const auto first = id.find_first_not_of('0');
    return first == std::string_view::npos ? id.substr(id.size() - 1) : id.substr(first);
}

inline unsigned char folded(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
}

// Keep numeric build IDs ahead of named builds; avoid overflow and mixed-type sort cycles.
inline bool newer(const InstalledVersion& a, const InstalledVersion& b) {
    const bool an = numeric(a.id), bn = numeric(b.id);
    if (an != bn) return an;
    if (an) {
        const auto x = significantDigits(a.id), y = significantDigits(b.id);
        if (x.size() != y.size()) return x.size() > y.size();
        if (x != y) return x > y;
    } else {
        const auto n = (std::min)(a.id.size(), b.id.size());
        for (std::size_t i = 0; i < n; ++i) {
            const auto x = folded(a.id[i]), y = folded(b.id[i]);
            if (x != y) return x > y;
        }
        if (a.id.size() != b.id.size()) return a.id.size() > b.id.size();
    }
    return a.id > b.id;
}

inline bool executableExists(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

// Numeric IDs cannot contain path separators, drive names or case aliases on Windows.
inline std::optional<InstalledVersion> findNumeric(const std::filesystem::path& root, const std::string& id) {
    if (!numeric(id)) return std::nullopt;
    auto dir = root / "versions" / id;
    auto exe = dir / "platformer.exe";
    if (!executableExists(exe)) return std::nullopt;
    return InstalledVersion{id, {}, dir, exe};
}

inline std::vector<InstalledVersion> scan(const std::filesystem::path& root) {
    std::vector<InstalledVersion> versions;
    std::error_code ec;
    const std::filesystem::directory_iterator end;
    for (std::filesystem::directory_iterator it(root / "versions", ec); !ec && it != end; it.increment(ec)) {
        std::error_code entryError;
        if (!it->is_directory(entryError)) continue;
        const auto dir = it->path();
        const auto exe = dir / "platformer.exe";
        if (!executableExists(exe)) continue;
        versions.push_back({dir.filename().u8string(), {}, dir, exe});
    }
    std::sort(versions.begin(), versions.end(), newer);
    return versions;
}

inline const InstalledVersion* find(const std::vector<InstalledVersion>& versions, const std::string& id) {
    const auto it = std::find_if(versions.begin(), versions.end(), [&](const InstalledVersion& v) { return v.id == id; });
    return it == versions.end() ? nullptr : &*it;
}
} // namespace LauncherVersions
