#pragma once
#include <string>

namespace SlimMenuBackground {
// The prepared render-only provider belongs to the frontend, while its
// visibility belongs to the currently loaded foreground menu. Re-evaluate
// on every navigation (including back and same-menu refresh), not per session.
struct Selection {
    std::string name;
    bool visible() const { return !name.empty(); }
    bool select(const std::string& requested,bool registered) {
        const std::string next=registered?requested:std::string{};
        if(next==name)return false;
        name=next;
        return true; // Caller invalidates all cached images of the old layer.
    }
};
}
