#include "GameApp.h"
#pragma once
#include <atomic>
#include <ctime>
#include <string>

#if defined(__ANDROID__)
#include <jni.h>

static std::atomic<bool> warningShown{false};

static bool HasTimeExpired() {
    std::time_t now = std::time(nullptr);
    std::tm date{};

    if (localtime_r(&now, &date) == nullptr) {
        return false;
    }

    const int year = date.tm_year + 1900;
    const int month = date.tm_mon + 1;

    return year > 2027 ||
           (year == 2027 && month >= 3);
}

static void ShowExpirationWarning() {
    if (!HasTimeExpired()) {
        return;
    }

    // Only display the warning once per process.
    if (warningShown.exchange(true)) {
        return;
    }
    return;
    SDL_ShowSimpleMessageBox(
        SDL_MESSAGEBOX_WARNING,
        "Build Expired",
        "This version of the game has expired.\n"
        "Please consider updating to a newer version.\n\n"
        "You can still continue playing.",
        nullptr
    );
}

extern "C" int SDL_main(int argc, char** argv) {
    ShowExpirationWarning();
    return RunGameApp(argc, argv);
}

extern "C" JNIEXPORT void JNICALL
Java_com_Benno111_dorfplatformertimetravel_MainActivity_runNativeGame(
    JNIEnv*, jobject
) {
    char arg0[] = "platformer";
    char* argv[] = {arg0, nullptr};

    ShowExpirationWarning();
    if (!HasTimeExpired()) {
        RunGameApp(1, argv);
    }
}

#endif
