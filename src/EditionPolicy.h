#pragma once
#include <string>

#ifndef PLATFORMER_LITE_EDITION
#define PLATFORMER_LITE_EDITION 0
#endif

namespace Edition {
inline constexpr bool lite = PLATFORMER_LITE_EDITION != 0;
inline constexpr bool scoresEnabled = !lite;
inline bool achievementAvailable(const std::string& id) {
    return !lite || id != "beat_hardmode";
}
inline constexpr const char* name = lite ? "Dorfplatformer Timetravel Lite" : "Dorfplatformer Timetravel";
inline bool worldSelectable(int world) {
    return world >= 1 && world <= 6 && (!lite || (world != 2 && world != 4 && world != 6));
}
inline constexpr const char* storageName = lite ? "DorfplatformerTimetravelLite" : "DorfplatformerTimetravel";
// Lite is an allowlist: future menus and commands require an explicit opt-in.
inline bool menuAllowed(const std::string& menu) {
    if (!lite) return true;
    if (menu.rfind("achievement:", 0) == 0) return achievementAvailable(menu.substr(12));
    if (menu == "update3welcome" || menu == "update3history1" || menu == "update3history2" || menu == "update3history3" || menu == "update3history4") return true;
    for (const auto* allowed : {"mainsetting", "gameover", "androidnotice", "androidretirement", "androidended", "mainplay", "saveplay", "worldselect", "savesettings", "savedelete",
        "settingsgeneral", "settingsexperiments", "settingsdisplay", "settingsgraphics", "settingsaudio", "settingsaudioadvanced", "settingscontrols", "settingscontrollers", "settingscontrollerdiagnostics", "settingsdebug",
        "settingsabout", "settingsaboutadvanced", "settingsaboutspecs", "settingsaboutspecsadvanced", "achievements", "settingslogging", "gamelog"})
        if (menu == allowed) return true;
    return false;
}
inline bool commandAllowed(const std::string& command, const std::string& arg) {
    if (!lite || command.empty()) return true;
    if (command == "menu" && arg == "exit") return true;
    if (command == "menu" || command == "popup" || (command == "back" && !arg.empty())) return menuAllowed(arg);
    if (command == "toggle") {
        for (const auto* setting : {"fullscreen", "vsync_enabled", "camera_clamp_x", "power_management_enabled",
            "low_power_mode_enabled", "native_text_resolution_enabled", "water_effects_enabled", "simplified_graphics", "menu_music_enabled",
            "mute_all_audio", "show_fps_counter", "show_detailed_debugger", "show_hitboxes", "show_player_hitbox",
            "show_debug_view", "hide_unknown_object_types", "game_log_enabled", "save_logcat_to_file", "android_pause_button_enabled", "controllers_enabled", "fix_jump_cancellation"})
            if (arg == setting) return true;
        return false;
    }
    if (command == "apply_audio_quality" || command == "reset_audio_quality" || command == "music_volume" || command == "sfx_volume" ||
        command == "audio_quality_rate" || command == "audio_quality_depth" || command == "audio_quality_channels" ||
        command == "audio_quality_buffer" || command == "audio_quality_voices") return true;
    if (command == "inc" || command == "dec")
        return arg == "music_volume" || arg == "sfx_volume" || arg == "ui_scale_percent" || arg == "ui_edge_padding" || arg == "ui_menu_padding";
    for (const auto* allowed : {"back", "exit", "quit", "world", "campaign", "saved", "save_slot", "select_save",
        "android_retirement_continue", "delete_save", "save_backup", "save_restore", "backup_path", "start", "toggle", "bind", "inc", "dec", "copy", "reroll_feature_experiments", "toggle_feature_experiments", "override_feature_experiment", "graphics_select", "graphics_restart", "cycle_fps_counter_mode", "controller_next", "controller_rescan", "controller_toggle_device"})
        if (command == allowed) return true;
    return false;
}
}

