#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
#include <exception>
#include <cmath>

namespace LevelLoadSafety {
// Limit working-set growth on phones as well as desktops. Axis limits are
// unchanged, but dense grids cannot exceed four million cells.
inline constexpr std::size_t maxSourceBytes = 32u * 1024u * 1024u;
inline constexpr std::size_t maxJsonBytes = 4u * 1024u * 1024u;
inline constexpr std::size_t maxCells = 4u * 1024u * 1024u;
inline constexpr std::size_t maxObjects = 200000;
inline constexpr int maxAxis = 4096;
inline constexpr float maxCoordinate = 1048576.0f;
struct MemoryError final : std::exception {
    const char* what() const noexcept override { return "level memory safety limit or bounds check failed"; }
};
inline std::size_t checkedCells(int w, int h, int tileSize) {
    if (w <= 0 || h <= 0 || w > maxAxis || h > maxAxis || tileSize <= 0 ||
        tileSize > 1024 || static_cast<std::size_t>(w) > maxCells / static_cast<std::size_t>(h))
        throw MemoryError{};
    return static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
}
inline void checkObjects(std::int64_t count) {
    if (count < 0 || static_cast<std::uint64_t>(count) > maxObjects) throw MemoryError{};
}
inline void checkCoordinate(float x, float y) {
    if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > maxCoordinate || std::abs(y) > maxCoordinate)
        throw MemoryError{};
}
inline bool canAppend(std::size_t current, std::size_t size, std::size_t count, std::size_t limit) noexcept {
    return current <= limit && (size == 0 || count <= (limit-current)/size);
}
// Scoped to the loader's calling thread. The actual asset/network reader checks
// before allocating; parser checks again for fixtures and alternative sources.
inline thread_local std::size_t readLimit = std::numeric_limits<std::size_t>::max();
class ScopedReadLimit {
    std::size_t previous_;
public:
    explicit ScopedReadLimit(std::size_t limit = maxSourceBytes) noexcept : previous_(readLimit) {
        if (limit < readLimit) readLimit = limit;
    }
    ~ScopedReadLimit() { readLimit = previous_; }
    ScopedReadLimit(const ScopedReadLimit&) = delete;
    ScopedReadLimit& operator=(const ScopedReadLimit&) = delete;
};
inline void checkReadSize(std::size_t size) {
    if (size > readLimit) throw MemoryError{};
}
} // namespace LevelLoadSafety
