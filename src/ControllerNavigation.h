#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <deque>
#include <unordered_map>

// Converts left-stick movement into the same logical navigation events as
// the D-pad without opening or polling hardware. Safe to test before SDL is linked.
class ControllerNavigation {
    std::unordered_map<SDL_JoystickID,std::array<int,2>> stickDirections_;
    std::deque<SDL_Event> navigationPending_;
public:
    // Hysteresis prevents noise/drift from repeatedly moving the focus.
    // Emit releases so held menu controls also stop when the stick recenters.
    void observe(SDL_Event& event) {
        if(event.type!=SDL_EVENT_GAMEPAD_AXIS_MOTION)return;
        const auto axis=event.gaxis;
        if(axis.axis!=SDL_GAMEPAD_AXIS_LEFTX&&axis.axis!=SDL_GAMEPAD_AXIS_LEFTY)return;
        const int dimension=axis.axis==SDL_GAMEPAD_AXIS_LEFTX?0:1;
        auto& current=stickDirections_[axis.which][dimension];
        const int value=axis.value;
        const int next=value>18000?1:value< -18000?-1:std::abs(value)<10000?0:current;
        if(next==current)return;
        const auto makeButton=[&](int direction,bool down) {
            SDL_Event e{};
            e.type=down?SDL_EVENT_GAMEPAD_BUTTON_DOWN:SDL_EVENT_GAMEPAD_BUTTON_UP;
            e.gbutton.timestamp=axis.timestamp;e.gbutton.which=axis.which;e.gbutton.down=down;
            e.gbutton.button=static_cast<Uint8>(dimension==0?
                (direction<0?SDL_GAMEPAD_BUTTON_DPAD_LEFT:SDL_GAMEPAD_BUTTON_DPAD_RIGHT):
                (direction<0?SDL_GAMEPAD_BUTTON_DPAD_UP:SDL_GAMEPAD_BUTTON_DPAD_DOWN));
            return e;
        };
        if(current) {
            event=makeButton(current,false);
            if(next)navigationPending_.push_back(makeButton(next,true));
        } else event=makeButton(next,true);
        current=next;
    }
    bool pop(SDL_Event& event) {
        if(navigationPending_.empty())return false;
        event=navigationPending_.front();navigationPending_.pop_front();return true;
    }
    void forget(SDL_JoystickID id) {
        stickDirections_.erase(id);
        navigationPending_.erase(std::remove_if(navigationPending_.begin(),navigationPending_.end(),
            [id](const SDL_Event& pending){return pending.gbutton.which==id;}),navigationPending_.end());
    }
    void reset(){stickDirections_.clear();navigationPending_.clear();}
};
