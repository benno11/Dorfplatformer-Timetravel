#pragma once

#include "GameApp.h"
#include <atomic>
#include <ctime>
#include <cstdlib>

#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_init.h>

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

static void CheckExpiration() {
    if (!HasTimeExpired()) {
        return;
    }


    SDL_Quit();
    std::exit(EXIT_SUCCESS);
}

extern "C" int SDL_main(int argc, char** argv) {
    CheckExpiration();
    return RunGameApp(argc, argv);
}

extern "C" JNIEXPORT void JNICALL
Java_com_Benno111_dorfplatformertimetravel_MainActivity_runNativeGame(
    JNIEnv*, jobject
) {
    CheckExpiration();

    char arg0[] = "platformer";
    char* argv[] = {arg0, nullptr};

    RunGameApp(1, argv);
}

#endif
