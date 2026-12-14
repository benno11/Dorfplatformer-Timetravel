#pragma once
#include <cstddef>
namespace LevelListPagination {
inline constexpr int kDefault = 10;
inline constexpr int kMin = 1;
inline constexpr int kMax = 50;
constexpr int clamp(int value) { return value < kMin ? kMin : (value > kMax ? kMax : value); }
constexpr int step(int value, int delta) { return clamp(clamp(value) + (delta > 0 ? 1 : delta < 0 ? -1 : 0)); }
constexpr std::size_t pageCount(std::size_t total, int size) { const auto n = static_cast<std::size_t>(clamp(size)); return total == 0 ? 1 : 1 + (total - 1) / n; }
constexpr std::size_t pageForIndex(std::size_t index, int size) { return index / static_cast<std::size_t>(clamp(size)); }
}
