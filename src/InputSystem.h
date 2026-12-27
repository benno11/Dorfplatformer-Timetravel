#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include "ControllerNavigation.h"
#include <cmath>
#include <cctype>
#include <unordered_set>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>

class InputSystem {
public:
    struct DetectionEvent {
        enum class Type {
            Connected,
            Disconnected
        };
        Type type = Type::Connected;
        SDL_JoystickID id = 0;
        std::string name;
        int connectedCount = 0;
        bool activeChanged = false;
    };

    // One device owner survives title, settings, popups, editors and gameplay.
    InputSystem() { instance_=this; }
    ~InputSystem() { closeAll();if(instance_==this)instance_=nullptr; }
    void shutdown(){closeAll(); pendingDetection_.clear();}
    static void service() { if(instance_)instance_->refreshIfDue(); }
    static int connectedNow(){return instance_?instance_->connectedCount():0;}
    static void dispatch(SDL_Event& event) {
        if(!instance_)return;
        instance_->handleEvent(event);
        instance_->navigation_.observe(event);
    }
    static bool pendingEvent(SDL_Event* event) {
        return instance_&&event&&instance_->navigation_.pop(*event);
    }

    InputSystem(const InputSystem&) = delete;
    InputSystem& operator=(const InputSystem&) = delete;

    // Polling is the recovery path for devices connected before the window
    // receives focus, delayed Bluetooth detection and lost hotplug events.
    void scanConnected() {
        nextScan_ = SDL_GetTicks() + 1000;
        if (!(SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD)) {
            if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
                if (!initFailureLogged_) SDL_Log("controller subsystem unavailable: %s", SDL_GetError());
                initFailureLogged_ = true;
                return;
            }
        }
        initFailureLogged_ = false;
        SDL_SetGamepadEventsEnabled(true);
        SDL_SetJoystickEventsEnabled(true);
        SDL_UpdateGamepads();

        int count = 0;
        SDL_JoystickID* ids = SDL_GetJoysticks(&count);
        if (!ids) return; // A failed enumeration is not a disconnect.
        std::unordered_set<SDL_JoystickID> present;
        for (int i = 0; i < count; ++i) {
            const SDL_JoystickID id = ids[i];
            present.insert(id);
            if (!SDL_IsGamepad(id) && !attemptedMappings_.count(id) && tryFallbackMapping(id))
                attemptedMappings_.insert(id);
            if (SDL_IsGamepad(id)) openIfNeeded(id);
        }
        SDL_free(ids);
        for (auto it = pads_.begin(); it != pads_.end();) {
            const auto id = (it++)->first;
            if (!present.count(id) || !SDL_GamepadConnected(pads_.at(id))) {
                navigation_.forget(id);
                closeIfPresent(id);
            }
        }
        for (auto it = attemptedMappings_.begin(); it != attemptedMappings_.end();) {
            if (!present.count(*it)) it = attemptedMappings_.erase(it);
            else ++it;
        }
        for (auto it = openFailures_.begin(); it != openFailures_.end();) {
            if (!present.count(*it)) it = openFailures_.erase(it);
            else ++it;
        }
        ensureActive();
    }

    void handleEvent(const SDL_Event& e) {
        switch (e.type) {
        case SDL_EVENT_JOYSTICK_ADDED:
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            scanConnected();
            break;
        case SDL_EVENT_GAMEPAD_REMAPPED:
            navigation_.forget(e.gdevice.which);
            scanConnected();
            break;
        case SDL_EVENT_JOYSTICK_REMOVED:
        case SDL_EVENT_GAMEPAD_REMOVED: {
            const auto id = e.type == SDL_EVENT_JOYSTICK_REMOVED ? e.jdevice.which : e.gdevice.which;
            navigation_.forget(id);
            attemptedMappings_.erase(id);
            openFailures_.erase(id);
            closeIfPresent(id);
            ensureActive();
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            activate(e.gbutton.which);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if ((e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) &&
                std::abs(int(e.gaxis.value)) > 18000)
                activate(e.gaxis.which);
            break;
        default: break;
        }
    }

    bool hasGamepad() const { return activePad_ != nullptr; }
    int connectedCount() const { return (int)pads_.size(); }
    const char* activeGamepadName() const { return activePad_ ? SDL_GetGamepadName(activePad_) : nullptr; }

    bool pollDetectionEvent(DetectionEvent& out) {
        if (pendingDetection_.empty()) return false;
        out = pendingDetection_.front();
        pendingDetection_.pop_front();
        return true;
    }

    float gameplayMoveX() const {
        if (!activePad_) return 0.0f;
        float move = normalizedAxis(SDL_GetGamepadAxis(activePad_, SDL_GAMEPAD_AXIS_LEFTX), kMoveDeadzoneAxis);
        if (move > -kDigitalDeadzone && move < kDigitalDeadzone) {
            if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) move = -1.0f;
            if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) move = 1.0f;
        }
        return std::clamp(move, -1.0f, 1.0f);
    }

    bool gameplayDownHeld() const {
        if (!activePad_) return false;
        if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) return true;
        return normalizedAxis(SDL_GetGamepadAxis(activePad_, SDL_GAMEPAD_AXIS_LEFTY), kMoveDeadzoneAxis) > 0.45f;
    }

    bool gameplayJumpHeld() const {
        if (!activePad_) return false;
        return SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_SOUTH) ||
               SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_EAST);
    }

    bool freeMoveHeld() const {
        if (!activePad_) return false;
        return SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    }

    static bool isPauseToggleEvent(const SDL_Event& e) {
        return e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
               (e.gbutton.button == SDL_GAMEPAD_BUTTON_START ||
                e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK);
    }

    static bool isAcceptEvent(const SDL_Event& e) {
        return e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
               (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH ||
                e.gbutton.button == SDL_GAMEPAD_BUTTON_START);
    }

    static bool isLeftEvent(const SDL_Event& e) {
        return e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
               e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    }

    static bool isRightEvent(const SDL_Event& e) {
        return e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
               e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    }

private:
    inline static InputSystem* instance_=nullptr;
    ControllerNavigation navigation_;
    static constexpr Sint16 kMoveDeadzoneAxis = 8000;
    static constexpr float kDigitalDeadzone = 0.15f;

    static float normalizedAxis(Sint16 raw, Sint16 deadzone) {
        const float f = std::clamp(raw / 32767.0f, -1.0f, 1.0f);
        if (std::fabs(f) <= (deadzone / 32767.0f)) return 0.0f;
        return f;
    }

    void refreshIfDue() {
        if (SDL_GetTicks() >= nextScan_) scanConnected();
    }

    void activate(SDL_JoystickID id) {
        // A button event can arrive before the queued device-added event.
        openIfNeeded(id);
        const auto it = pads_.find(id);
        if (it != pads_.end() && SDL_GamepadConnected(it->second)) {
            activeId_ = id;
            activePad_ = it->second;
        }
    }

    // Built-in SDL mappings always take precedence. Only synthesize a small
    // conventional mapping for an unmapped, gamepad-shaped device; never
    // reinterpret a known wheel, flight stick, keyboard or other input device.
    static bool tryFallbackMapping(SDL_JoystickID id) {
        const auto type = SDL_GetJoystickTypeForID(id);
        const char* rawName = SDL_GetJoystickNameForID(id);
        std::string name = rawName ? rawName : "Generic gamepad";
        std::string lower = name;
        std::transform(lower.begin(),lower.end(),lower.begin(),
            [](unsigned char ch){return static_cast<char>(std::tolower(ch));});
        const bool gamepadName = lower.find("gamepad") != std::string::npos ||
                                 lower.find("game pad") != std::string::npos ||
                                 lower.find("controller") != std::string::npos;
        char guid[33]{};
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id),guid,sizeof(guid));
        if (type == SDL_JOYSTICK_TYPE_GAMEPAD || (type == SDL_JOYSTICK_TYPE_UNKNOWN && gamepadName)) {
            auto* joystick = SDL_OpenJoystick(id);
            if (!joystick) return false; // Retry a transient open failure.
            {
                const int axes = SDL_GetNumJoystickAxes(joystick);
                const int buttons = SDL_GetNumJoystickButtons(joystick);
                const int hats = SDL_GetNumJoystickHats(joystick);
                SDL_CloseJoystick(joystick);
                if (buttons >= 4 && (axes >= 2 || hats > 0) && std::string(guid).find_first_not_of('0') != std::string::npos) {
                    std::replace(name.begin(),name.end(),',',' ');
                    std::string mapping = std::string(guid) + "," + name + ",a:b0,b:b1,x:b2,y:b3,";
                    if (axes >= 2) mapping += "leftx:a0,lefty:a1,";
                    if (hats > 0) mapping += "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
                    if (buttons >= 6) mapping += "leftshoulder:b4,rightshoulder:b5,";
                    if (buttons >= 8) mapping += "back:b6,start:b7,";
                    if (SDL_SetGamepadMapping(id,mapping.c_str())) {
                        SDL_Log("controller using generic mapping: %s (GUID %s)",name.c_str(),guid);
                        return true;
                    }
                }
            }
        }
        SDL_Log("unmapped joystick: %s (GUID %s)",name.c_str(),guid);
        return true;
    }

    void openIfNeeded(SDL_JoystickID id) {
        if (pads_.find(id) != pads_.end()) return;
        SDL_Gamepad* pad = SDL_OpenGamepad(id);
        if (!pad) {
            if(openFailures_.insert(id).second) SDL_Log("controller open failed (id=%u): %s",unsigned(id),SDL_GetError());
            return;
        }
        openFailures_.erase(id);
        const SDL_JoystickID prevActive = activeId_;
        pads_[id] = pad;
        if (!activePad_) {
            activeId_ = id;
            activePad_ = pad;
        }
        DetectionEvent ev;
        ev.type = DetectionEvent::Type::Connected;
        ev.id = id;
        ev.name = SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "";
        ev.connectedCount = (int)pads_.size();
        ev.activeChanged = (prevActive != activeId_);
        pendingDetection_.push_back(std::move(ev));
    }

    void closeIfPresent(SDL_JoystickID id) {
        auto it = pads_.find(id);
        if (it == pads_.end()) return;
        const SDL_JoystickID prevActive = activeId_;
        DetectionEvent ev;
        ev.type = DetectionEvent::Type::Disconnected;
        ev.id = id;
        ev.name = SDL_GetGamepadName(it->second) ? SDL_GetGamepadName(it->second) : "";
        SDL_CloseGamepad(it->second);
        pads_.erase(it);
        if (activeId_ == id) {
            activeId_ = 0;
            activePad_ = nullptr;
        }
        ev.connectedCount = (int)pads_.size();
        ev.activeChanged = (prevActive != activeId_);
        pendingDetection_.push_back(std::move(ev));
    }

    void ensureActive() {
        if (activePad_ && pads_.find(activeId_) != pads_.end()) return;
        if (pads_.empty()) {
            activeId_ = 0;
            activePad_ = nullptr;
            return;
        }
        auto it = pads_.begin();
        activeId_ = it->first;
        activePad_ = it->second;
    }

    void closeAll() {
        if(!pads_.empty()&&(SDL_WasInit(SDL_INIT_GAMEPAD)&SDL_INIT_GAMEPAD))
            for (auto& kv : pads_) SDL_CloseGamepad(kv.second);
        pads_.clear();navigation_.reset();attemptedMappings_.clear();openFailures_.clear();
        nextScan_=0;
        activePad_ = nullptr;
        activeId_ = 0;
    }

    Uint64 nextScan_ = 0;
    bool initFailureLogged_ = false;
    std::unordered_set<SDL_JoystickID> attemptedMappings_, openFailures_;
    std::unordered_map<SDL_JoystickID, SDL_Gamepad*> pads_;
    std::deque<DetectionEvent> pendingDetection_;
    SDL_JoystickID activeId_ = 0;
    SDL_Gamepad* activePad_ = nullptr;
};


