#pragma once
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace LevelCatalogIndex {
inline std::string normalize(std::string_view value) {
    std::string result(value);
    for (char& c : result) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    return result;
}
inline bool matchesDifficulty(int difficulty, std::string_view filter) {
    if (filter == "easy") return difficulty >= 1 && difficulty <= 3;
    if (filter == "medium") return difficulty >= 4 && difficulty <= 6;
    if (filter == "hard") return difficulty >= 7 && difficulty <= 9;
    if (filter == "unrated") return difficulty == 0;
    return true;
}
class Index {
    struct Entry { std::string id, name, owner; int difficulty; };
    using Posting = std::vector<std::size_t>;
    std::vector<Entry> entries;
    std::unordered_map<std::uint32_t, Posting> grams;
    std::unordered_map<std::string, Posting> owners;
    static std::uint32_t gram(std::string_view s, std::size_t i) {
        return (std::uint32_t(static_cast<unsigned char>(s[i])) << 16) |
               (std::uint32_t(static_cast<unsigned char>(s[i+1])) << 8) |
                std::uint32_t(static_cast<unsigned char>(s[i+2]));
    }
    void addGrams(std::string_view s, std::size_t index) {
        for (std::size_t i = 0; i + 2 < s.size(); ++i) {
            auto& posting = grams[gram(s, i)];
            if (posting.empty() || posting.back() != index) posting.push_back(index);
        }
    }
public:
    void add(std::string_view id, std::string_view name, std::string_view owner, int difficulty) {
        const auto n = entries.size();
        entries.push_back({normalize(id), normalize(name), normalize(owner), difficulty});
        const auto& entry = entries.back();
        owners[entry.owner].push_back(n);
        addGrams(entry.id, n); addGrams(entry.name, n); addGrams(entry.owner, n);
    }
    std::vector<std::size_t> find(std::string_view query, std::string_view author, std::string_view filter) const {
        const auto first = query.find_first_not_of(" \t\r\n\f\v");
        const auto q = first == std::string_view::npos ? std::string() : normalize(query.substr(first, query.find_last_not_of(" \t\r\n\f\v") - first + 1));
        const auto a = normalize(author);
        const Posting* candidates = nullptr;
        if (!a.empty()) {
            const auto it = owners.find(a);
            if (it == owners.end()) return {};
            candidates = &it->second;
        }
        for (std::size_t i = 0; i + 2 < q.size(); ++i) {
            const auto it = grams.find(gram(q, i));
            if (it == grams.end()) return {};
            if (!candidates || it->second.size() < candidates->size()) candidates = &it->second;
        }
        Posting result;
        if (q.empty() && a.empty() && filter == "all") {
            result.resize(entries.size()); std::iota(result.begin(), result.end(), std::size_t(0)); return result;
        }
        const auto match = [&](std::size_t i) {
            const auto& e = entries[i];
            if ((!a.empty() && e.owner != a) || !matchesDifficulty(e.difficulty, filter)) return;
            if (q.empty() || e.id.find(q) != std::string::npos || e.name.find(q) != std::string::npos || e.owner.find(q) != std::string::npos)
                result.push_back(i);
        };
        if (candidates) for (auto i : *candidates) match(i);
        else for (std::size_t i = 0; i < entries.size(); ++i) match(i);
        return result;
    }
};
}
