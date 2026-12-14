#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>
#include "SoundEvents.h"

// The action may run on down (including opening another menu), but audio
// belongs to the matching physical release. Never infer clicks from draw frames.
namespace UiClickRelease {
struct Key {
    unsigned kind;
    std::uint64_t device, control;
    bool operator==(const Key& other) const {
        return kind==other.kind && device==other.device && control==other.control;
    }
};
class Tracker {
    std::vector<Key> armed_;
    std::optional<Key> current_;
    bool down_=false, emitted_=false;
    void play() {
        if(!emitted_) {SoundEvents::emit(SoundEvents::Event::Click);emitted_=true;}
    }
public:
    void reset() {armed_.clear();current_.reset();down_=emitted_=false;}
    void observe(const SDL_Event& e) {
        current_.reset();down_=emitted_=false;
        if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST || e.type==SDL_EVENT_WILL_ENTER_BACKGROUND ||
           e.type==SDL_EVENT_DID_ENTER_BACKGROUND || e.type==SDL_EVENT_QUIT ||
           e.type==SDL_EVENT_TERMINATING) {reset();return;}
        if(e.type==SDL_EVENT_GAMEPAD_REMOVED) {
            armed_.erase(std::remove_if(armed_.begin(),armed_.end(),[&](const Key& k){
                return k.kind==3 && k.device==static_cast<std::uint64_t>(e.gdevice.which);
            }),armed_.end());
            return;
        }
        if(e.type==SDL_EVENT_FINGER_CANCELED) {
            const Key key{2,static_cast<std::uint64_t>(e.tfinger.touchID),static_cast<std::uint64_t>(e.tfinger.fingerID)};
            armed_.erase(std::remove(armed_.begin(),armed_.end(),key),armed_.end());
            return;
        }
        switch(e.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
            if(e.button.which==SDL_TOUCH_MOUSEID || e.button.button!=SDL_BUTTON_LEFT)return;
            current_=Key{0,static_cast<std::uint64_t>(e.button.which),e.button.button};
            down_=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN;break;
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
            if(e.key.repeat)return;
            current_=Key{1,static_cast<std::uint64_t>(e.key.which),static_cast<std::uint64_t>(e.key.scancode)};
            down_=e.type==SDL_EVENT_KEY_DOWN;break;
        case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_UP:
            current_=Key{2,static_cast<std::uint64_t>(e.tfinger.touchID),static_cast<std::uint64_t>(e.tfinger.fingerID)};
            down_=e.type==SDL_EVENT_FINGER_DOWN;break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP:
            current_=Key{3,static_cast<std::uint64_t>(e.gbutton.which),e.gbutton.button};
            down_=e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;break;
        default:return;
        }
        if(!down_) {
            const auto found=std::find(armed_.begin(),armed_.end(),*current_);
            if(found!=armed_.end()) {armed_.erase(found);play();}
        }
    }
    void request() {
        if(!current_)return;
        if(!down_) {play();return;}
        if(std::find(armed_.begin(),armed_.end(),*current_)==armed_.end())armed_.push_back(*current_);
    }
};
inline Tracker& tracker() {static Tracker instance;return instance;}
inline void observe(const SDL_Event& e) {tracker().observe(e);}
inline void request() {tracker().request();}
}
