#include "LevelCatalogIndex.h"
#include <cstdlib>
#include <iostream>
using LevelCatalogIndex::Index;
int main() {
    Index index;
    index.add("abc-1", "Purple Crystal", "Alice", 2);
    index.add("crystal-2", "Lava Cave", "Bob", 8);
    index.add("abc-3", "Other", "CrystalMaker", 0);
    index.add("ab", "c", "Nobody", 5);
    index.add("xyz", "100%_literal", "Alice", 4);
    auto expect = [&](const char* query, const char* owner, const char* filter, std::vector<std::size_t> wanted) {
        if (index.find(query, owner, filter) != wanted) std::abort();
    };
    expect("CRYSTAL", "", "all", {0,1,2});
    expect(" crystal ", "ALICE", "easy", {0});
    expect("", "Alice", "all", {0,4});
    expect("ab", "", "all", {0,2,3});
    expect("abc", "", "all", {0,2});
    expect("%_", "", "all", {4});
    expect("", "", "unrated", {2});
    expect("", "", "hard", {1});
    expect("", "", "medium", {3,4});
    expect("unmatched", "", "all", {});
    expect("", "ali", "all", {});
    Index large;
    for (int i=0;i<10000;++i) large.add(std::to_string(i), "Level " + std::to_string(i), "Creator", 1);
    if (large.find("Level 9999", "creator", "all") != std::vector<std::size_t>{9999}) std::abort();
    std::cout << "Level catalog index tests passed\n";
}
