#pragma once
#include "Platform.h"
#include <SDL3/SDL.h>

// Touch has no hover phase. SDL may synthesize mouse events from a finger,
// and the last mouse position can remain over a button after a touch.
namespace UiHoverInput {
class Tracker {
    bool mouse_;
public:
    explicit Tracker(bool initiallyMouse = !PLATFORMER_MOBILE) : mouse_(initiallyMouse) {}
    bool allowsHover() const { return mouse_; }
    void observe(const SDL_Event& event) {
        switch (event.type) {
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (event.tfinger.touchID != SDL_MOUSE_TOUCHID) mouse_ = false;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            mouse_ = event.motion.which != SDL_TOUCH_MOUSEID;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouse_ = event.button.which != SDL_TOUCH_MOUSEID;
            break;
        default: break;
        }
    }
};
inline Tracker& tracker() { static Tracker instance; return instance; }
inline void observe(const SDL_Event& event) { tracker().observe(event); }
inline bool allowsHover() { return tracker().allowsHover(); }
}
