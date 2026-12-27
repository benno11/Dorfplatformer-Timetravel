#pragma once
#include "Platform.h"
#include <SDL3/SDL.h>

// Touch has no hover phase. SDL may synthesize mouse events from a finger,
// and the last mouse position can remain over a button after a touch.
namespace UiHoverInput {
class Tracker {
    bool mouse_;
    bool keyboardSelection_=true;
public:
    explicit Tracker(bool initiallyMouse = !PLATFORMER_MOBILE) : mouse_(initiallyMouse) {}
    bool allowsHover() const { return mouse_; }
    bool allowsKeyboardSelection() const { return keyboardSelection_; }
    void observe(const SDL_Event& event) {
        switch (event.type) {
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (event.tfinger.touchID != SDL_MOUSE_TOUCHID) {mouse_ = false;keyboardSelection_=false;}
            break;
        case SDL_EVENT_MOUSE_MOTION:
            mouse_ = event.motion.which != SDL_TOUCH_MOUSEID;
            if(mouse_)keyboardSelection_=false;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouse_ = event.button.which != SDL_TOUCH_MOUSEID;
            if(mouse_)keyboardSelection_=false;
            break;
        case SDL_EVENT_KEY_DOWN:
            if(!event.key.repeat){keyboardSelection_=true;mouse_=false;}
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            keyboardSelection_=true;mouse_=false;
            break;
        default: break;
        }
    }
};
inline Tracker& tracker() { static Tracker instance; return instance; }
inline void observe(const SDL_Event& event) { tracker().observe(event); }
inline bool allowsHover() { return tracker().allowsHover(); }
inline bool allowsKeyboardSelection() { return tracker().allowsKeyboardSelection(); }
}
