#pragma once
#include "FpsCounterPolicy.h"
#include "SlimGameplayStyle.h"
#include <iomanip>
#include <sstream>

namespace FpsCounter {
inline std::string format(double value, bool fractional = true) {
    if (!std::isfinite(value) || value < 0) value = 0;
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(fractional && value < 1000.0 ? 1 : 0) << value;
    return stream.str();
}
inline void draw(SDL_Renderer* renderer, const Layout& l, Mode mode,
                 double update, double render, bool gameplay, const ModalBackdrop* backdrop) {
    if (!renderer || l.panel.w <= 0 || l.panel.h <= 0) return;
    UnifiedMenu::ScopedSkin skin(renderer, {}, backdrop);
    UnifiedMenu::panel(renderer, l.panel);
    SDL_Rect row{l.panel.x + l.pad, l.panel.y + l.pad, l.panel.w - 2*l.pad, l.rowHeight};
    auto metric = [&](const char* name, double value) {
        const int split = row.w / 2;
        SlimGameplay::centered(renderer, {row.x,row.y,split,row.h}, name, 2, l.scale, UnifiedMenu::muted);
        SlimGameplay::centered(renderer, {row.x+split,row.y,row.w-split,row.h}, format(value,gameplay), 2, l.scale);
        row.y += l.rowHeight;
    };
    if (gameplay && mode != Mode::Render) metric("UFPS", update);
    if (!gameplay || mode != Mode::Update) metric("RFPS", render);
}
}
