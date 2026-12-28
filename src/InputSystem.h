#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include "ControllerNavigation.h"
#include "LinuxControllerAccess.h"
#include "LinuxControllerBridge.h"
#include <cmath>
#include <cctype>
#include <unordered_set>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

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
    void shutdown(){closeAll(); LinuxControllerBridge::shutdown(); pendingDetection_.clear();}
    static void service() {
        if(!instance_)return;
        if(LinuxControllerBridge::poll())instance_->nextScan_=0;
        instance_->refreshIfDue();
    }
    static int connectedNow(){return instance_?instance_->connectedCount():0;}
    struct Diagnostics {
        std::string scan = "Not initialized", active = "None", selection = "No controller detected";
        std::string status = "Not available", guid = "-", sticks = "-", triggers = "-";
        std::string face = "-", dpad = "-", other = "-", rawAxes = "-", rawButtons = "-", rawHats = "-";
        int detected = 0, mapped = 0;
        bool selected = false, deviceEnabled = false, gamepad = false;
    };

    static bool enabled() { return !instance_ || instance_->enabled_; }
    static void setEnabled(bool value) {
        if (!instance_ || instance_->enabled_ == value) return;
        instance_->enabled_ = value;
        instance_->navigation_.reset();
        instance_->ensureActive();
        instance_->snapshotAt_ = 0;
    }
    static void rescan() { if (instance_) instance_->scanConnected(); }
    static void nextDevice() {
        if (!instance_ || instance_->devices_.empty()) return;
        auto& self = *instance_;
        auto it = std::find(self.devices_.begin(),self.devices_.end(),self.selectedId_);
        if (it != self.devices_.end()) ++it;
        self.selectedId_ = it == self.devices_.end() ? self.devices_.front() : *it;
        self.closeRawDiagnostic();
        self.snapshotAt_ = 0;
    }
    static void toggleSelectedDevice() {
        if (!instance_) return;
        auto& self = *instance_;
        const auto id = self.selectedId_;
        if (!id || !self.pads_.count(id)) return;
        if (!self.disabledDevices_.erase(id)) self.disabledDevices_.insert(id);
        self.navigation_.forget(id);
        self.ensureActive();
        self.snapshotAt_ = 0;
    }

    // Test mode blocks action routing, not SDL polling. Even disabled or
    // unmapped devices can be observed through the diagnostic snapshot.
    static void setTesting(bool value) {
        if (!instance_ || instance_->testing_ == value) return;
        auto& self = *instance_;
        self.testing_ = value;
        self.navigation_.reset();
        self.closeRawDiagnostic();
        self.snapshotAt_ = 0;
    }
    struct TestScope {
        ~TestScope() { setTesting(false); }
    };
    static bool testExitHeld() {
        if (!instance_ || !instance_->testing_) return false;
        for (const auto& entry : instance_->pads_)
            if (SDL_GamepadConnected(entry.second) && SDL_GetGamepadButton(entry.second,SDL_GAMEPAD_BUTTON_START))
                return true;
        return false;
    }
    static const Diagnostics& diagnostics() {
        static const Diagnostics unavailable;
        if (!instance_) return unavailable;
        instance_->refreshDiagnostics();
        return instance_->snapshot_;
    }

    // Return false for input that must not reach gameplay/menu consumers.
    static bool dispatch(SDL_Event& event) {
        if(!instance_)return true;
        const auto id = inputDevice(event);
        if (id && (!instance_->enabled_ || instance_->testing_ || instance_->disabledDevices_.count(id)))
            return false;
        instance_->handleEvent(event);
        instance_->navigation_.observe(event);
        return true;
    }
    static bool pendingEvent(SDL_Event* event) {
        return instance_&&event&&instance_->enabled_&&!instance_->testing_&&instance_->navigation_.pop(*event);
    }

    InputSystem(const InputSystem&) = delete;
    InputSystem& operator=(const InputSystem&) = delete;

    // Polling is the recovery path for devices connected before the window
    // receives focus, delayed Bluetooth detection and lost hotplug events.
    void scanConnected() {
        nextScan_ = SDL_GetTicks() + 1000;
        snapshotAt_ = 0;
#if defined(__linux__) && !defined(__ANDROID__)
        // Without Landlock the native SDL backend can hot-plug directly.
        if(LinuxControllerBridge::active()&&!LinuxControllerAccess::sandboxActive)LinuxControllerBridge::shutdown();
#endif
        if (!(SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD)) {
#if defined(__linux__) && !defined(__ANDROID__)
            // Prefer the bridge, or the exact evdev nodes allowed by
            // Landlock if a channel could not be created. User hints win.
            if(LinuxControllerBridge::active())SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI,"0",SDL_HINT_DEFAULT);
            else if(LinuxControllerAccess::sandboxActive && !LinuxControllerAccess::permittedPaths.empty()) {
                SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_DEVICE,LinuxControllerAccess::permittedPaths.c_str(),SDL_HINT_DEFAULT);
                SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI,"0",SDL_HINT_DEFAULT);
            }
#endif
            if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
                if (!initFailureLogged_) SDL_Log("controller subsystem unavailable: %s", SDL_GetError());
                initFailureLogged_ = true;
                scanStatus_ = std::string("SDL init failed: ") + SDL_GetError();
                return;
            }
        }
        initFailureLogged_ = false;
        SDL_SetGamepadEventsEnabled(true);
        SDL_SetJoystickEventsEnabled(true);
        LinuxControllerBridge::poll();
        SDL_UpdateGamepads();

        int count = 0;
        SDL_JoystickID* ids = SDL_GetJoysticks(&count);
        if (!ids) {
            scanStatus_ = std::string("Scan failed: ") + SDL_GetError();
            return; // A failed enumeration is not a disconnect.
        }
        scanStatus_ = "SDL ready";
#if defined(__linux__) && !defined(__ANDROID__)
        if(LinuxControllerBridge::active())scanStatus_=LinuxControllerBridge::ready()?
            "Linux hot-plug ready":"Waiting for Linux controller service";
        else if(count==0 && LinuxControllerAccess::sandboxActive) {
            scanStatus_ = LinuxControllerAccess::permittedPaths.empty() ?
                "No controller permitted at startup. Connect and restart the game." :
                "SDL sees no controller. Reconnect and restart the game.";
        }
#endif
        devices_.assign(ids,ids+count);
        std::sort(devices_.begin(),devices_.end());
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
        for (auto it = disabledDevices_.begin(); it != disabledDevices_.end();) {
            if (!present.count(*it)) it = disabledDevices_.erase(it);
            else ++it;
        }
        ensureActive();
        ensureSelection();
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
            if (e.type == SDL_EVENT_JOYSTICK_REMOVED) {
                devices_.erase(std::remove(devices_.begin(),devices_.end(),id),devices_.end());
                disabledDevices_.erase(id);
            }
            closeIfPresent(id);
            ensureActive();
            ensureSelection();
            snapshotAt_=0;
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

    bool hasGamepad() const { return enabled_ && !testing_ && activePad_ != nullptr; }
    int connectedCount() const { return (int)pads_.size(); }
    const char* activeGamepadName() const { return activePad_ ? SDL_GetGamepadName(activePad_) : nullptr; }

    bool pollDetectionEvent(DetectionEvent& out) {
        if (pendingDetection_.empty()) return false;
        out = pendingDetection_.front();
        pendingDetection_.pop_front();
        return true;
    }

    float gameplayMoveX() const {
        if (!hasGamepad()) return 0.0f;
        float move = normalizedAxis(SDL_GetGamepadAxis(activePad_, SDL_GAMEPAD_AXIS_LEFTX), kMoveDeadzoneAxis);
        if (move > -kDigitalDeadzone && move < kDigitalDeadzone) {
            if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) move = -1.0f;
            if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) move = 1.0f;
        }
        return std::clamp(move, -1.0f, 1.0f);
    }

    bool gameplayDownHeld() const {
        if (!hasGamepad()) return false;
        if (SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) return true;
        return normalizedAxis(SDL_GetGamepadAxis(activePad_, SDL_GAMEPAD_AXIS_LEFTY), kMoveDeadzoneAxis) > 0.45f;
    }

    bool gameplayJumpHeld() const {
        if (!hasGamepad()) return false;
        return SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_SOUTH) ||
               SDL_GetGamepadButton(activePad_, SDL_GAMEPAD_BUTTON_EAST);
    }

    bool freeMoveHeld() const {
        if (!hasGamepad()) return false;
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
        if (!enabled_ || testing_ || disabledDevices_.count(id)) return;
        openIfNeeded(id);
        const auto it = pads_.find(id);
        if (it != pads_.end() && SDL_GamepadConnected(it->second)) {
            activeId_ = id;
            activePad_ = it->second;
            snapshotAt_ = 0;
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
        if (!activePad_ && enabled_ && !disabledDevices_.count(id)) {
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
        if (enabled_ && activePad_ && pads_.count(activeId_) && !disabledDevices_.count(activeId_)) return;
        activeId_ = 0;
        activePad_ = nullptr;
        if (!enabled_) return;
        for (const auto& entry : pads_) {
            if (disabledDevices_.count(entry.first) || !SDL_GamepadConnected(entry.second)) continue;
            if (!activeId_ || entry.first < activeId_) {
                activeId_ = entry.first;
                activePad_ = entry.second;
            }
        }
    }

    static SDL_JoystickID inputDevice(const SDL_Event& event) {
        switch(event.type) {
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: return event.gbutton.which;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: return event.gaxis.which;
        case SDL_EVENT_JOYSTICK_BUTTON_DOWN: case SDL_EVENT_JOYSTICK_BUTTON_UP: return event.jbutton.which;
        case SDL_EVENT_JOYSTICK_AXIS_MOTION: return event.jaxis.which;
        case SDL_EVENT_JOYSTICK_HAT_MOTION: return event.jhat.which;
        default: return 0;
        }
    }
    void ensureSelection() {
        if (std::find(devices_.begin(),devices_.end(),selectedId_) != devices_.end()) return;
        closeRawDiagnostic();
        selectedId_ = devices_.empty() ? 0 : devices_.front();
        if (std::find(devices_.begin(),devices_.end(),activeId_) != devices_.end()) selectedId_=activeId_;
    }
    void closeRawDiagnostic() {
        if (rawDiagnostic_ && (SDL_WasInit(SDL_INIT_JOYSTICK)&SDL_INIT_JOYSTICK)) SDL_CloseJoystick(rawDiagnostic_);
        rawDiagnostic_=nullptr;
    }
    static std::string axisPercent(Sint16 value) {
        return std::to_string(int(std::lround(100.0*std::clamp(value/32767.0,-1.0,1.0))))+"%";
    }
    static std::string pressed(SDL_Gamepad* pad, std::initializer_list<std::pair<SDL_GamepadButton,const char*>> buttons) {
        std::string text;
        for(const auto& button:buttons) if(SDL_GetGamepadButton(pad,button.first)) {
            if(!text.empty())text+=" ";
            text+=button.second;
        }
        return text.empty()?"None":text;
    }

    void refreshDiagnostics() {
        const auto now=SDL_GetTicks();
        if(snapshotAt_ && now-snapshotAt_<100)return;
        snapshotAt_=now;
        ensureSelection();
        snapshot_={};
        auto& d=snapshot_;
        d.scan=scanStatus_;
        d.detected=int(devices_.size());
        d.mapped=connectedCount();
        d.active=activePad_&&enabled_?std::string(activeGamepadName()?activeGamepadName():"Unnamed"):"None";
        if(!selectedId_)return;
        d.selected=true;
        const auto id=selectedId_;
        const auto it=pads_.find(id);
        SDL_Gamepad* pad=it!=pads_.end()?it->second:nullptr;
        if(pad&&!SDL_GamepadConnected(pad))pad=nullptr;
        d.gamepad=pad!=nullptr;
        d.deviceEnabled=d.gamepad&&!disabledDevices_.count(id);
        const char* name=pad?SDL_GetGamepadName(pad):SDL_GetJoystickNameForID(id);
        d.selection=std::to_string(std::find(devices_.begin(),devices_.end(),id)-devices_.begin()+1)+"/"+
            std::to_string(devices_.size())+" - "+(name?name:"Unnamed controller");
        d.status=pad?(id==activeId_&&enabled_?"Active gamepad":d.deviceEnabled?"Mapped gamepad":"Disabled gamepad"):
            SDL_IsGamepad(id)?"Mapped; open failed or pending":"Unmapped joystick";
        char guid[33]{};
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id),guid,sizeof(guid));d.guid=guid;
        if(!testing_)return;
        SDL_Joystick* raw=nullptr;
        if(pad) {
            closeRawDiagnostic();
            raw=SDL_GetGamepadJoystick(pad); // borrowed from the open gamepad
            auto axis=[&](SDL_GamepadAxis a){return axisPercent(SDL_GetGamepadAxis(pad,a));};
            d.sticks="L "+axis(SDL_GAMEPAD_AXIS_LEFTX)+", "+axis(SDL_GAMEPAD_AXIS_LEFTY)+
                "  R "+axis(SDL_GAMEPAD_AXIS_RIGHTX)+", "+axis(SDL_GAMEPAD_AXIS_RIGHTY);
            d.triggers="L "+axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER)+"  R "+axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            d.face=pressed(pad,{{SDL_GAMEPAD_BUTTON_SOUTH,"South"},{SDL_GAMEPAD_BUTTON_EAST,"East"},
                {SDL_GAMEPAD_BUTTON_WEST,"West"},{SDL_GAMEPAD_BUTTON_NORTH,"North"}});
            d.dpad=pressed(pad,{{SDL_GAMEPAD_BUTTON_DPAD_UP,"Up"},{SDL_GAMEPAD_BUTTON_DPAD_DOWN,"Down"},
                {SDL_GAMEPAD_BUTTON_DPAD_LEFT,"Left"},{SDL_GAMEPAD_BUTTON_DPAD_RIGHT,"Right"}});
            d.other=pressed(pad,{{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,"LB"},{SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,"RB"},
                {SDL_GAMEPAD_BUTTON_LEFT_STICK,"L3"},{SDL_GAMEPAD_BUTTON_RIGHT_STICK,"R3"},
                {SDL_GAMEPAD_BUTTON_START,"Start"},{SDL_GAMEPAD_BUTTON_BACK,"Back"},{SDL_GAMEPAD_BUTTON_GUIDE,"Guide"}});
        } else {
            // Keep a single borrowed SDL joystick reference only on the test
            // page so unmapped or unsupported controllers can still be tested.
            if(!rawDiagnostic_)rawDiagnostic_=SDL_OpenJoystick(id);
            raw=rawDiagnostic_;
            if(!raw) {d.status+="; cannot open raw device";return;}
        }
        // Raw values are useful even for mapped controllers: comparing them
        // to the logical SDL values reveals wrong mappings and dead axes.
        if(raw) {
            const int axes=SDL_GetNumJoystickAxes(raw),buttons=SDL_GetNumJoystickButtons(raw),
                hats=SDL_GetNumJoystickHats(raw);
            d.rawAxes=std::to_string(axes)+":";
            for(int i=0;i<std::min(axes,8);++i)d.rawAxes+=" "+axisPercent(SDL_GetJoystickAxis(raw,i));
            d.rawButtons=std::to_string(buttons)+":";
            for(int i=0;i<std::min(buttons,64);++i)if(SDL_GetJoystickButton(raw,i))d.rawButtons+=" "+std::to_string(i);
            d.rawHats=std::to_string(hats)+":";
            for(int i=0;i<std::min(hats,4);++i)d.rawHats+=" "+std::to_string(SDL_GetJoystickHat(raw,i));
        }
    }

    void closeAll() {
        closeRawDiagnostic();
        devices_.clear();disabledDevices_.clear();selectedId_=0;testing_=false;snapshotAt_=0;
        scanStatus_="Not initialized";
        if(!pads_.empty()&&(SDL_WasInit(SDL_INIT_GAMEPAD)&SDL_INIT_GAMEPAD))
            for (auto& kv : pads_) SDL_CloseGamepad(kv.second);
        pads_.clear();navigation_.reset();attemptedMappings_.clear();openFailures_.clear();
        nextScan_=0;
        activePad_ = nullptr;
        activeId_ = 0;
    }

    bool enabled_ = true, testing_ = false;
    std::vector<SDL_JoystickID> devices_;
    std::unordered_set<SDL_JoystickID> disabledDevices_;
    SDL_JoystickID selectedId_ = 0;
    SDL_Joystick* rawDiagnostic_ = nullptr;
    Diagnostics snapshot_;
    std::string scanStatus_ = "Not initialized";
    Uint64 snapshotAt_ = 0;
    Uint64 nextScan_ = 0;
    bool initFailureLogged_ = false;
    std::unordered_set<SDL_JoystickID> attemptedMappings_, openFailures_;
    std::unordered_map<SDL_JoystickID, SDL_Gamepad*> pads_;
    std::deque<DetectionEvent> pendingDetection_;
    SDL_JoystickID activeId_ = 0;
    SDL_Gamepad* activePad_ = nullptr;
};



