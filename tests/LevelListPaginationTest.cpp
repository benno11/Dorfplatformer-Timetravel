#include "LevelListPagination.h"
using namespace LevelListPagination;
static_assert(kDefault == 10);
static_assert(clamp(0) == 1 && clamp(51) == 50);
static_assert(step(10, -8) == 9 && step(10, 8) == 11);
static_assert(step(50, 1) == 50 && step(1, -1) == 1);
static_assert(pageCount(0, 5) == 1 && pageCount(11, 5) == 3);
static_assert(pageCount(21, 20) == 2 && pageCount(20, 20) == 1);
static_assert(pageForIndex(19, 5) == 3 && pageForIndex(19, 20) == 0);
int main() {}
