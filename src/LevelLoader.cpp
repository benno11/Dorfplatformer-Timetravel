#include "SoundEvents.h"
#include "CampaignObjectRepair.h"
#include "LevelLoader.h"
#include "LevelLoadSafety.h"
#include <new>
#include <stdexcept>
#include <cmath>
#include <type_traits>
#include "LevelParameterObjects.h"
#include <iomanip>
#include <limits>
#include "AssetPath.h"

#include <SDL3/SDL.h>
#include <string>
#include <vector>
#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <sstream>
#include <filesystem>
#include <charconv>
#include <nlohmann/json.hpp>

static constexpr int TILE_SIZE = 32;
namespace {
thread_local LevelLoadError loadError = LevelLoadError::None;
}
LevelLoadError lastLevelLoadError() noexcept { return loadError; }
const char* levelLoadErrorMessage(LevelLoadError error) noexcept {
    switch (error) {
    case LevelLoadError::None: return "Level loaded successfully.";
    case LevelLoadError::ReadFailed: return "The level could not be read. Check the file or network connection.";
    case LevelLoadError::InvalidFormat: return "The level data is invalid, incomplete or unsupported.";
    case LevelLoadError::UnsupportedVersion: return "This level requires a newer game or a compatible in-development build.";
    case LevelLoadError::MemoryError: return "Memory error: the level exceeded a safe memory or indexing limit. Loading was cancelled.";
    default: return "An unexpected error occurred while loading the level.";
    }
}
void reportLevelLoadFailure(LevelLoadError error) noexcept {
    loadError = error;
    SDL_Log("Level load failed: %s", levelLoadErrorMessage(error));
    SoundEvents::emit(SoundEvents::Event::Error);
}

/* -----------------------------
   File helpers
------------------------------ */
static std::string readWholeFile(const std::string& path) {
    std::string text = ReadTextFile(path);
    LevelLoadSafety::checkReadSize(text.size());
    if (text.empty()) return text;

    auto decodeNumericalEncodingV2 = [](const std::string& in) -> std::string {
        if (in.empty()) return {};
        for (char ch : in) {
            if (std::isspace((unsigned char)ch)) continue;
            if (ch < '1' || ch > '8') return {};
        }
        std::string compact;
        compact.reserve(in.size());
        for (char ch : in) {
            if (!std::isspace((unsigned char)ch)) compact.push_back(ch);
        }
        if (compact.empty()) return {};

        // The source limit makes multiplication safe; check it explicitly too.
        if (compact.size() > std::numeric_limits<size_t>::max() / 3) throw LevelLoadSafety::MemoryError{};
        const size_t encodedBytes = (compact.size() * 3) / 8;
        std::string out;
        out.resize(encodedBytes);
        size_t ptr = 0;
        size_t i = 0;
        for (; i + 7 < compact.size(); i += 8) {
            const int a = compact[i] - '1';
            const int b = compact[i + 1] - '1';
            const int c = compact[i + 2] - '1';
            const int d = compact[i + 3] - '1';
            const int e = compact[i + 4] - '1';
            const int f = compact[i + 5] - '1';
            const int g = compact[i + 6] - '1';
            const int h = compact[i + 7] - '1';
            out.at(ptr++) = (char)((a << 5) | (b << 2) | (c >> 1));
            out.at(ptr++) = (char)(((c & 0b1) << 7) | (d << 4) | (e << 1) | (f >> 2));
            out.at(ptr++) = (char)(((f & 0b11) << 6) | (g << 3) | h);
        }
        switch (encodedBytes - ptr) {
            case 1: {
                if (i + 2 >= compact.size()) return {};
                const int a = compact[i] - '1';
                const int b = compact[i + 1] - '1';
                const int c = compact[i + 2] - '1';
                out.at(ptr) = (char)((a << 5) | (b << 2) | (c >> 1));
                break;
            }
            case 2: {
                if (i + 5 >= compact.size()) return {};
                const int a = compact[i] - '1';
                const int b = compact[i + 1] - '1';
                const int c = compact[i + 2] - '1';
                const int d = compact[i + 3] - '1';
                const int e = compact[i + 4] - '1';
                const int f = compact[i + 5] - '1';
                out.at(ptr++) = (char)((a << 5) | (b << 2) | (c >> 1));
                out.at(ptr) = (char)(((c & 0b1) << 7) | (d << 4) | (e << 1) | (f >> 2));
                break;
            }
            default:
                break;
        }
        return out;
    };

    auto trim = [](std::string s) {
        size_t a = 0;
        while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
        size_t b = s.size();
        while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
        return s.substr(a, b - a);
    };

    auto maybeDecodeNumerical = [&](const std::string& s) -> std::string {
        const std::string decoded = decodeNumericalEncodingV2(s);
        return decoded.empty() ? s : decoded;
    };

    const std::string t = trim(text);
    if (t.empty()) return t;
    if (t[0] != '{' && t[0] != '[' && t[0] != '"') return maybeDecodeNumerical(text);

    if (t.size() > LevelLoadSafety::maxJsonBytes) throw LevelLoadSafety::MemoryError{};
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(t, [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
            if (depth > 32) throw LevelLoadSafety::MemoryError{};
            return true;
        });
    } catch (const nlohmann::json::parse_error&) {
        loadError=LevelLoadError::InvalidFormat;
        return {};
    }

    auto decodeNumericArray = [](const nlohmann::json& arr) -> std::string {
        std::string out;
        if (!arr.is_array()) return out;
        if (arr.size() > LevelLoadSafety::maxJsonBytes) throw LevelLoadSafety::MemoryError{};
        out.reserve(arr.size());
        for (const auto& v : arr) {
            if (!v.is_number_integer()) return {};
            if (v.is_number_unsigned()) {
                const auto c = v.get<std::uint64_t>();
                if (c > 255) return {};
                out.push_back(static_cast<char>(c));
            } else {
                const auto c = v.get<std::int64_t>();
                if (c < 0 || c > 255) return {};
                out.push_back(static_cast<char>(c));
            }
        }
        return out;
    };

    auto extractEncoded = [&](const nlohmann::json& node) -> std::string {
        if (node.is_string()) return node.get<std::string>();
        if (node.is_array()) return decodeNumericArray(node);
        if (node.is_object()) {
            const char* keys[] = {"data", "encoded", "level", "payload", "value"};
            for (const char* k : keys) {
                if (!node.contains(k)) continue;
                const auto& v = node[k];
                if (v.is_string()) return v.get<std::string>();
                if (v.is_array()) {
                    std::string d = decodeNumericArray(v);
                    if (!d.empty()) return d;
                }
            }
        }
        return {};
    };

    std::string decoded = extractEncoded(j);
    if (decoded.empty()) return maybeDecodeNumerical(text);
    return maybeDecodeNumerical(decoded);
}

static std::vector<char> loadBlockDefs(const std::string& path) {
    LevelLoadSafety::ScopedReadLimit limit(1024u * 1024u);
    const std::string text = ReadTextFile(path);
    LevelLoadSafety::checkReadSize(text.size());
    if (text.empty()) return {};
    std::istringstream f(text);
    std::vector<char> defs;
    std::string line;
    while (std::getline(f, line)) {
        char c = 0;
        for (char ch : line) {
            if (!std::isspace((unsigned char)ch)) { c = ch; break; }
        }
        if (defs.size() >= 65536) throw LevelLoadSafety::MemoryError{};
        defs.push_back(c);
    }
    return defs;
}

static void applyBlockDefsToMaps(TileMap& map,
                                 const std::vector<unsigned short>& tileIds,
                                 const std::vector<char>& defs)
{
    const auto checked = LevelLoadSafety::checkedCells(map.w,map.h,map.tileSize);
    if (tileIds.size()!=checked) throw LevelLoadSafety::MemoryError{};
    const int total = static_cast<int>(checked);

    if ((int)map.solid.size()     != total) map.solid.assign(total, 0);
    if ((int)map.semisolid.size() != total) map.semisolid.assign(total, 0);
    if ((int)map.water.size()     != total) map.water.assign(total, 0);

    for (int i = 0; i < total; i++) {
        unsigned short id = tileIds[i];
        char d = (id < defs.size()) ? defs[id] : 0;
        map.setBlockDefinition(i, d);
    }
}

static int normalizeHorizontalOffset(TileMap& map) {
    const auto total = LevelLoadSafety::checkedCells(map.w,map.h,map.tileSize);
    if (map.tileIds.size()!=total || map.bg.size()!=total || map.solid.size()!=total ||
        map.semisolid.size()!=total || map.water.size()!=total) throw LevelLoadSafety::MemoryError{};
    int firstCol = -1;
    for (int x = 0; x < map.w; ++x) {
        bool any = false;
        for (int y = 0; y < map.h; ++y) {
            int idx = y * map.w + x;
            if (map.tileIds[idx] != 0 || map.bg[idx] != 0) { any = true; break; }
            if (map.solid[idx] || map.semisolid[idx] || map.water[idx]) { any = true; break; }
        }
        if (any) { firstCol = x; break; }
    }
    if (firstCol <= 0) return 0;

    for (int y = 0; y < map.h; ++y) {
        for (int x = 0; x < map.w; ++x) {
            int dst = y * map.w + x;
            int srcX = x + firstCol;
            if (srcX < map.w) {
                int src = y * map.w + srcX;
                map.tileIds[dst] = map.tileIds[src];
                map.bg[dst] = map.bg[src];
            } else {
                map.tileIds[dst] = 0;
                map.bg[dst] = 0;
            }
        }
    }
    return firstCol;
}

static bool shouldNormalizeHorizontalOffset(const std::string& path) {
    namespace fs = std::filesystem;
    const std::string norm = fs::path(path).lexically_normal().generic_string();
    if (norm.rfind("assets/levels/", 0) == 0) return true;
    return norm.find("/assets/levels/") != std::string::npos;
}

static int parseLevelIdFromPath(const std::string& path) {
    const std::string stem = std::filesystem::path(path).stem().string();
    int lastStart = -1;
    int lastLen = 0;
    for (int i = 0; i < (int)stem.size();) {
        if (!std::isdigit((unsigned char)stem[i])) {
            ++i;
            continue;
        }
        const int start = i;
        while (i < (int)stem.size() && std::isdigit((unsigned char)stem[i])) ++i;
        lastStart = start;
        lastLen = i - start;
    }
    if (lastStart < 0) return 0;
    int value = 0;
    const char* begin = stem.c_str() + lastStart;
    const char* end = begin + lastLen;
    auto [ptr, ec] = std::from_chars(begin, end, value);
    return (ec == std::errc() && ptr == end) ? value : 0;
}

static int safeMetaInteger(const std::string& value) {
    int result=0;
    const auto parsed=std::from_chars(value.data(),value.data()+value.size(),result);
    if(parsed.ec==std::errc::result_out_of_range) throw LevelLoadSafety::MemoryError{};
    if(parsed.ec!=std::errc() || parsed.ptr!=value.data()+value.size()) return 0;
    return result;
}
static bool parseBoolSetting(const std::string& value) {
    std::string v;
    v.reserve(value.size());
    for (char ch : value) v.push_back((char)std::tolower((unsigned char)ch));
    return v == "1" || v == "true" || v == "yes" || v == "on";
}

std::string SerializeLevelMetaHeader(const LevelMeta& meta) {
    std::ostringstream out;
    out << "META level_id=" << std::max(0, meta.levelId)
        << " theme_override=" << std::max(0, meta.themeOverride)
        << " wrap_x=" << (meta.wrapX ? 1 : 0) << " wrap_y=" << (meta.wrapY ? 1 : 0)
        << " world=" << std::clamp(meta.world, 0, 7) << " area=" << std::clamp(meta.area, 0, 3)
        << " time=" << std::clamp(meta.time, 0, 4) << " bouncy_tile_12=" << (meta.bouncyTile12 ? 1 : 0);
    if (LevelAllowsInDevelopmentFeatures(meta))
        out << " use_in_development_features=1 required_game_version=" << LevelRequiredGameVersion(meta);
    out << " ENDMETA\n";
    return out.str();
}

// The legacy triples remain intact. Older readers stop after OBJ's count;
// the reserved IDs identify setters, while this extension carries their values.
std::string SerializeLevelObjects(const std::vector<ObjectInstance>& objects) {
    std::vector<const ObjectInstance*> valid;
    for (const auto& obj : objects) {
        try {
            size_t end = 0;
            const int id = std::stoi(obj.id, &end);
            if (id > 0 && end == obj.id.size() && std::isfinite(obj.x) && std::isfinite(obj.y)) valid.push_back(&obj);
        } catch (...) {}
    }
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "OBJ " << valid.size() << "\n";
    size_t properties = 0;
    for (const auto* obj : valid) {
        out << obj->id << ' ' << obj->x << ' ' << obj->y << "\n";
        if (obj->parameterValue) ++properties;
    }
    if (properties) {
        out << "OBJPARAM1 " << properties << "\n";
        for (size_t i = 0; i < valid.size(); ++i)
            if (valid[i]->parameterValue) out << i << ' ' << *valid[i]->parameterValue << "\n";
    }
    size_t layers = 0;
    for (const auto* obj : valid) if (obj->layer != 0) ++layers;
    if (layers) {
        out << "OBJLAYER1 " << layers << "\n";
        for (size_t i = 0; i < valid.size(); ++i)
            if (valid[i]->layer != 0) out << i << ' ' << valid[i]->layer << "\n";
    }
    return out.str();
}

bool LevelNeedsUpgrade(const LevelMeta& meta) {
    return meta.legacyEncoding || meta.formatVersion < kCurrentLevelFormatVersion;
}

std::string SerializeLevelBNNLVL(const TileMap& map, const std::vector<ObjectInstance>& objects, const LevelMeta& meta) {
    if (map.w <= 0 || map.h <= 0 || map.w > 4096 || map.h > 4096 ||
        map.tileIds.size() != (size_t)map.w * map.h ||
        (!meta.legacyEncoding && meta.formatVersion > kInDevelopmentLevelFormatVersion)) return {};
    for (const auto& obj : objects) {
        // Saving/upgrading must not silently filter away malformed object IDs.
        int id=0;
        const auto parsed=std::from_chars(obj.id.data(),obj.id.data()+obj.id.size(),id);
        if(parsed.ec!=std::errc() || parsed.ptr!=obj.id.data()+obj.id.size() || id<=0)return {};
        if (!std::isfinite(obj.x) || !std::isfinite(obj.y) || obj.layer < 0 || obj.layer > 9) return {};
        if (LevelParameters::definition(obj) && obj.parameterValue && !LevelParameters::valid(obj)) return {};
    }
    LevelMeta current = meta;
    if (LevelNeedsUpgrade(meta)) {
        // Legacy wrap controls enable wrapping on contact, as in the original loader.
        for (const auto& obj : objects) {
            if (obj.id == "62") current.wrapX = true;
            if (obj.id == "63") current.wrapY = true;
        }
    }
    std::ostringstream out;
    out << SerializeLevelMetaHeader(current) << "DFLVL" << LevelFormatForMeta(current) << ' ' << map.w << ' ' << map.h << "\n";
    for (int y = 0; y < map.h; ++y) {
        for (int x = 0; x < map.w; ++x) {
            if (x) out << ' ';
            out << map.tileIds[(size_t)y * map.w + x];
        }
        out << "\n";
    }
    out << SerializeLevelObjects(objects);
    return out.str();
}

static bool parseLevelMetaHeader(std::string& data, LevelMeta& meta) {
    meta = LevelMeta{};
    std::istringstream in(data);
    std::string magic;
    if (!(in >> magic) || magic != "META") return true;
    bool sawOptIn = false, sawVersion = false;

    std::streampos afterMeta = in.tellg();
    std::string token;
    while (in >> token) {
        if (token == "ENDMETA") {
            const std::streampos payloadPos = in.tellg();
            if (payloadPos != std::streampos(-1)) {
                data = data.substr((size_t)payloadPos);
                const auto first=data.find_first_not_of(" \t\r\n\v\f");
                if(first==std::string::npos) data.clear(); else data.erase(0,first);
            }
            // Both fields are mandatory for experimental levels; explicit false
            // or an isolated version field must not bypass the format gate.
            return sawOptIn == sawVersion;
        }
        const size_t eq = token.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = token.substr(0, eq);
        const std::string value = token.substr(eq + 1);
        if (key == "level_id") meta.levelId = std::max(0, safeMetaInteger(value));
        else if (key == "theme_override") meta.themeOverride = std::max(0, safeMetaInteger(value));
        else if (key == "wrap_x") meta.wrapX = parseBoolSetting(value);
        else if (key == "wrap_y") meta.wrapY = parseBoolSetting(value);
        else if (key == "world") meta.world = std::clamp(safeMetaInteger(value), 0, 7);
        else if (key == "area") meta.area = std::clamp(safeMetaInteger(value), 0, 3);
        else if (key == "time") meta.time = std::clamp(safeMetaInteger(value), 0, 4);
        else if (key == "bouncy_tile_12") meta.bouncyTile12 = parseBoolSetting(value);
        else if (key == "use_in_development_features") {
            if (sawOptIn || value != "1") return false;
            sawOptIn = meta.useInDevelopmentFeatures = true;
        } else if (key == "required_game_version") {
            if (sawVersion) return false;
            if (value != kInDevelopmentGameVersion) {
                loadError = LevelLoadError::UnsupportedVersion;
                return false;
            }
            sawVersion = true;
        }
    }

    if (afterMeta != std::streampos(-1)) {
        data = data.substr((size_t)afterMeta);
    }
    return !sawOptIn && !sawVersion;
}

/* -----------------------------
   Legacy "chunk" parser
   Reads one token at a time:
   - numeric value (possibly missing)
   - remembers the last a-z letter seen in that token
   Tokens may look like: "12c" meaning value=12, runLetter='c'
   Or "" meaning empty
------------------------------ */
struct LegacyToken {
    bool hasValue = false;
    int value = 0;        // chunk.return
    char lastLetter = 0;  // chunk.lastletter (a-z)
    bool empty = true;    // chunk.return == ""
    bool invalid = false;
};

static bool isSep(char c) {
    // token separators: whitespace, underscores, commas, semicolons, newlines, etc.
    return std::isspace((unsigned char)c) || c == '_' || c == ',' || c == ';' || c == '|';
}

static bool nextLegacyToken(const std::string& s, size_t& i, LegacyToken& out) {
    // skip seps
    while (i < s.size() && isSep(s[i])) i++;
    if (i >= s.size()) return false;

    out = LegacyToken{};

    // Parse number part (optional)
    long v = 0;
    bool neg = false;
    bool anyDigit = false;
    if (s[i] == '-') { neg = true; i++; }
    while (i < s.size() && std::isdigit((unsigned char)s[i])) {
        anyDigit = true;
        const int digit=s[i]-'0';
        if(v>(std::numeric_limits<int>::max()-digit)/10)out.invalid=true;
        if(!out.invalid)v=v*10+digit;
        ++i;
    }

    if (anyDigit) {
        out.hasValue = true;
        out.value = neg ? (int)(-v) : (int)v;
        out.empty = false;
    } else {
        out.hasValue = false;
        out.value = 0;
        out.empty = true;
    }

    // Parse single trailing letter (run-length) if present.
    if (i < s.size()) {
        char ch = s[i];
        if (ch >= 'a' && ch <= 'z') {
            out.lastLetter = ch;
            i++;
        } else if (ch >= 'A' && ch <= 'Z') {
            out.lastLetter = (char)std::tolower((unsigned char)ch);
            i++;
        }
    }

    // If we didn't consume digits or a letter, advance to avoid infinite loop.
    if (!anyDigit && out.lastLetter == 0) {
        i++;
    }

    return true;
}

/* -----------------------------
   Placement step: matches script

   temp.id starts at 1 in script. We'll use 0-based index.

   write
   temp.id += max_y
   if temp.id > total: temp.id += 1-total
   if temp.id > max_y: error
------------------------------ */
static bool placeTilesLikeScript(const std::string& fileData, size_t& cursor, int w, int h,
                                std::vector<unsigned short>& outRowMajorGrid) {
    const int total=static_cast<int>(LevelLoadSafety::checkedCells(w,h,TILE_SIZE));
    outRowMajorGrid.assign(total,0);
    int written=0;
    while(written<total) {
        LegacyToken token{};
        if(!nextLegacyToken(fileData,cursor,token))return false;
        // Missing numeric values with a run letter represent air. Punctuation,
        // negative IDs, oversized IDs and incomplete grids are not valid tiles.
        if(token.invalid || (!token.hasValue && !token.lastLetter) ||
            (token.hasValue && (token.value<0 || token.value>65535)))return false;
        const int run=token.lastLetter ? token.lastLetter-'a'+1 : 1;
        if(run<1 || run>total-written) throw LevelLoadSafety::MemoryError{};
        const unsigned short block=static_cast<unsigned short>(token.hasValue?token.value:2);
        for(int i=0;i<run;++i,++written) {
            const int x=written%w,y=h-1-written/w;
            outRowMajorGrid.at(static_cast<size_t>(y)*w+x)=block;
        }
    }
    // Leave the cursor after the final tile token. The next token is the object
    // count; never rewind a run or consume object data as another tile.
    return true;
}

/* -----------------------------
   Object position mapping
------------------------------ */
static void posToXY(int pos, int h, float& x, float& y) {
    int idx = std::max(0, pos - 1); // legacy list positions are 1-based
    int xt = idx / h;
    int yt = idx % h;
    yt = (h - 1) - yt; // match tile-grid vertical flip used in outRowMajorGrid
    x = (float)(xt * TILE_SIZE + TILE_SIZE / 2);
    y = (float)(yt * TILE_SIZE + TILE_SIZE / 2);
}

/* =========================================================
   MAIN: loads legacy tile_grid + objects
========================================================= */
static bool loadLevelImpl(const std::string& path,
                     TileMap& map,
                     std::vector<ObjectInstance>& objects,
                     LevelMeta& meta)
{
    std::string s = readWholeFile(path);
    if (s.empty()) { if(loadError==LevelLoadError::None)loadError=LevelLoadError::ReadFailed; return false; }
    if (!parseLevelMetaHeader(s, meta)) return false;
    map.bouncyTile12 = meta.bouncyTile12;
    if (meta.levelId <= 0) meta.levelId = parseLevelIdFromPath(path);

    auto trim = [](const std::string& in) -> std::string {
        size_t a = 0;
        while (a < in.size() && std::isspace((unsigned char)in[a])) ++a;
        size_t b = in.size();
        while (b > a && std::isspace((unsigned char)in[b - 1])) --b;
        return in.substr(a, b - a);
    };
    const std::string st = trim(s);
    if (st.rfind("DFLVL", 0) == 0) {
        std::istringstream in(st);
        std::string magic;
        int w = 0;
        int h = 0;
        if (!(in >> magic)) return false;
        if (magic != "DFLVL2" && magic != "DFLVL3" && magic != "DFLVL4" && magic != "DFLVL5") {
            loadError = LevelLoadError::UnsupportedVersion;
            return false;
        }
        if ((magic == "DFLVL5") != LevelAllowsInDevelopmentFeatures(meta)) return false;
        if (!(in >> w >> h)) return false;
        const int total=static_cast<int>(LevelLoadSafety::checkedCells(w,h,map.tileSize));
        // At least one byte per cell must exist before allocating the grid.
        if (static_cast<size_t>(total)>st.size()) return false;
        meta.formatVersion = magic.back() - '0';
        map.resize(w, h);
        map.tileIds.assign(total, 2);
        map.bg.assign(total, 0);
        for (int i = 0; i < total; ++i) {
            int id = 2;
            if (!(in >> id)) return false;
            if (id < 0) id = 0;
            if (id > 65535) id = 65535;
            map.tileIds.at(i) = static_cast<unsigned short>(id);
        }
        auto defs = loadBlockDefs("assets/blockdefined.txt");
        applyBlockDefsToMaps(map, map.tileIds, defs);
        objects.clear();
        std::string objHeader;
        if (in >> objHeader) {
            if (objHeader != "OBJ") return false;
            int objCount = 0;
            if (!(in >> objCount)) return false;
            LevelLoadSafety::checkObjects(objCount);
            if (static_cast<size_t>(objCount)>st.size()/5) return false;
            objects.reserve(static_cast<size_t>(objCount));
            for (int i = 0; i < objCount; ++i) {
                int id = 0;
                float x = 0.0f, y = 0.0f;
                if (!(in >> id >> x >> y) || id <= 0) return false;
                LevelLoadSafety::checkCoordinate(x,y);
                ObjectInstance obj;
                obj.id = std::to_string(id);
                obj.x = x;
                obj.y = y;
                objects.push_back(obj);
            }
        }
        std::string extension;
        std::vector<std::optional<int>> values(objects.size());
        std::vector<int> layers(objects.size(), 0);
        bool sawValues = false, sawLayers = false;
        while (in >> extension) {
            const bool parameterSection = extension.rfind("OBJPARAM", 0) == 0;
            const bool layerSection = extension.rfind("OBJLAYER", 0) == 0;
            if (!parameterSection && !layerSection) return false;
            if ((parameterSection && (extension != "OBJPARAM1" || sawValues)) ||
                (layerSection && (extension != "OBJLAYER1" || sawLayers))) return false;
            sawValues |= parameterSection;
            sawLayers |= layerSection;
            int count = 0;
            if (!(in >> count) || count < 0 || count > (int)objects.size()) return false;
            std::vector<bool> seen(objects.size(), false);
            for (int i = 0; i < count; ++i) {
                int index = 0, value = 0;
                if (!(in >> index >> value)) return false;
                if (index < 0 || static_cast<size_t>(index) >= objects.size()) throw LevelLoadSafety::MemoryError{};
                if (seen.at(index)) return false;
                seen.at(index) = true;
                if (parameterSection) {
                    ObjectInstance candidate = objects.at(index);
                    candidate.parameterValue = value;
                    if (LevelParameters::definition(candidate) && !LevelParameters::valid(candidate)) return false;
                    values.at(index) = value;
                } else {
                    if (value < 0 || value > 9) return false;
                    layers.at(index) = value;
                }
            }
        }
        for (size_t i = 0; i < objects.size(); ++i) {
            objects[i].parameterValue = values[i];
            objects[i].layer = layers[i];
        }
        if (CampaignObjectRepair::bundled(path)) {
            LevelLoadSafety::ScopedReadLimit refLimit(LevelLoadSafety::maxJsonBytes);
            const auto referenceText=ReadTextFile("assets/levels/object-reference.json");
            LevelLoadSafety::checkReadSize(referenceText.size());
            const auto references=nlohmann::json::parse(referenceText,[](int depth,nlohmann::json::parse_event_t,nlohmann::json&){
                if(depth>32) throw LevelLoadSafety::MemoryError{};
                return true;
            },false);
            const auto name=std::filesystem::path(path).filename().string();
            if(references.is_object() && references.contains(name)) {
                const auto fixed=CampaignObjectRepair::repair(objects,map,references[name]);
                if(fixed)SDL_Log("Repaired %zu corrupt object positions in %s",fixed,path.c_str());
            }
        }
        if (meta.name.empty()) meta.name = magic;
        meta.entitySpawnPos.clear();
        meta.entitySpawnType.clear();
        return true;
    }

    if (LevelAllowsInDevelopmentFeatures(meta)) return false;
    size_t cur = 0;
    LegacyToken t{};

    // parse_next_chunk: version
    if (!nextLegacyToken(s, cur, t) || !t.hasValue || t.invalid || t.lastLetter) return false;
    int ver = t.value;
    meta.formatVersion = ver;
    meta.legacyEncoding = true;

    // parse_next_chunk: max_x
    if (!nextLegacyToken(s, cur, t) || !t.hasValue || t.invalid || t.lastLetter) return false;
    int w = t.value;

    // parse_next_chunk: max_y
    if (!nextLegacyToken(s, cur, t) || !t.hasValue || t.invalid || t.lastLetter) return false;
    int h = t.value;

    const int total=static_cast<int>(LevelLoadSafety::checkedCells(w,h,map.tileSize));
    // Legacy run-length tokens can represent at most 26 tiles per byte.
    if ((static_cast<size_t>(total)+25)/26 > s.size()) return false;
    map.resize(w, h);
    if ((int)map.tileIds.size() != total) map.tileIds.assign(total, 0);
    if ((int)map.bg.size()      != total) map.bg.assign(total, 0);

    // parse_next_chunk: temp.id (optional; only consume if it's a pure number)
    // Some files omit this token; if the next token has a run-length letter,
    // it's the first tile token and should not be consumed here.
    {
        const size_t savedCur=cur;
        if(nextLegacyToken(s,cur,t)) {
            if(t.invalid)return false;
            if(!t.hasValue || t.lastLetter!=0)cur=savedCur;
        } else cur=savedCur;
    }

    // Tile section
    std::vector<unsigned short> grid;
    if (!placeTilesLikeScript(s, cur, w, h, grid)) {
        SDL_Log("Legacy tile placement failed");
        return false;
    }

    map.tileIds = std::move(grid);

    auto defs = loadBlockDefs("assets/blockdefined.txt");
    applyBlockDefsToMaps(map, map.tileIds, defs);
    const int shiftedColumns = shouldNormalizeHorizontalOffset(path) ? normalizeHorizontalOffset(map) : 0;
    applyBlockDefsToMaps(map, map.tileIds, defs);

    // The object section follows the exact tile count. No section means zero
    // objects; a declared section must be complete and contain pure integers.
    if (!nextLegacyToken(s,cur,t)) {
        objects.clear();
        meta.entitySpawnPos.clear();meta.entitySpawnType.clear();
        if(meta.name.empty())meta.name="Legacy "+std::to_string(ver);
        return true;
    }
    if(t.invalid || !t.hasValue || t.lastLetter)return false;
    LevelLoadSafety::checkObjects(t.value);
    const int objCount=t.value;
    if (static_cast<size_t>(objCount)>s.size()/3) return false;

    std::vector<int> entitySpawnPos;
    std::vector<int> entitySpawnType;
    entitySpawnPos.reserve(objCount);
    entitySpawnType.reserve(objCount);
    for (int n = 0; n < objCount; n++) {
        LegacyToken posT{}, typeT{};
        if (!nextLegacyToken(s, cur, posT) || posT.invalid || !posT.hasValue || posT.lastLetter ||
            posT.value<1 || posT.value>total)return false;
        if (!nextLegacyToken(s, cur, typeT) || typeT.invalid || !typeT.hasValue || typeT.lastLetter || typeT.value<1)return false;
        entitySpawnPos.push_back(posT.value);
        entitySpawnType.push_back(typeT.value);
    }

    LegacyToken trailing{};
    if(nextLegacyToken(s,cur,trailing))return false;
    const size_t usableObjDataCount=entitySpawnPos.size();
    meta.entitySpawnPos = entitySpawnPos;
    meta.entitySpawnType = entitySpawnType;

    // Scratch-style entity spawn loop:
    // temp22 = 1; repeat len(Entity Spawn POS): tile_id = item temp22; entity setup item temp22(type)
    objects.clear();
    objects.reserve(usableObjDataCount);
    for (size_t temp22 = 0; temp22 < usableObjDataCount; ++temp22) {
        const int tileId = entitySpawnPos[temp22];
        ObjectInstance o;
        posToXY(tileId, h, o.x, o.y);
        // Tile normalization changes the world's origin. Apply that exact
        // translation to object centers before any wrapped copies are made.
        o.x -= static_cast<float>(shiftedColumns * map.tileSize);
        // Keep POS/TYPE aligned by index during creation.
        const int objectId = entitySpawnType[temp22];
        if (objectId == 61) {
            o.y += 3.0f * TILE_SIZE;
        }
        o.id = std::to_string(objectId);
        objects.push_back(o);
    }

    if (meta.name.empty()) meta.name = "Legacy " + std::to_string(ver);
    SDL_Log("Legacy load OK: %s tiles=%d objects=%d", path.c_str(), total, (int)objects.size());
    return true;
}

// A failed conversion must not expose a half-decoded map or stale/mixed object
// list to callers. Publish the complete level only after every section validates.
bool loadLevelBNNLVL(const std::string& path, TileMap& map,
                     std::vector<ObjectInstance>& objects, LevelMeta& meta) {
    loadError=LevelLoadError::None;
    try {
        LevelLoadSafety::ScopedReadLimit limit;
        TileMap candidate;
        candidate.tileSize=map.tileSize;
        std::vector<ObjectInstance> candidateObjects;
        LevelMeta candidateMeta;
        if (!loadLevelImpl(path,candidate,candidateObjects,candidateMeta)) {
            reportLevelLoadFailure(loadError==LevelLoadError::None?LevelLoadError::InvalidFormat:loadError);
            return false;
        }
        const auto cells=LevelLoadSafety::checkedCells(candidate.w,candidate.h,candidate.tileSize);
        if(candidate.tileIds.size()!=cells || candidate.bg.size()!=cells || candidate.solid.size()!=cells ||
           candidate.semisolid.size()!=cells || candidate.water.size()!=cells ||
           candidateMeta.entitySpawnPos.size()!=candidateMeta.entitySpawnType.size())
            throw LevelLoadSafety::MemoryError{};
        LevelLoadSafety::checkObjects(candidateObjects.size());
        for (const auto& obj:candidateObjects) LevelLoadSafety::checkCoordinate(obj.x,obj.y);
        static_assert(std::is_nothrow_move_assignable_v<TileMap> &&
                      std::is_nothrow_move_assignable_v<LevelMeta> &&
                      std::is_nothrow_move_assignable_v<std::vector<ObjectInstance>>);
        map=std::move(candidate); objects=std::move(candidateObjects); meta=std::move(candidateMeta);
        return true;
    } catch (const LevelLoadSafety::MemoryError&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
      catch (const std::bad_alloc&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
      catch (const std::length_error&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
      catch (const std::out_of_range&) { reportLevelLoadFailure(LevelLoadError::MemoryError); }
      catch (const nlohmann::json::exception&) { reportLevelLoadFailure(LevelLoadError::InvalidFormat); }
      catch (...) { reportLevelLoadFailure(LevelLoadError::InternalError); }
    return false;
}
