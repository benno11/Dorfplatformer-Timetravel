#include "GameApp.h"
#pragma once
#include <atomic>
#include <ctime>
#include <string>

#if defined(__ANDROID__)
#include <jni.h>


//#pragma once
//#include <atomic>
//#include <ctime>
//#include <string>

//date.tm_year+1900,date.tm_mon+1,date.tm_mday

extern "C" int SDL_main(int argc, char** argv) {
    if((date.tm_year+1900) > 2027 || (date.tm_mon+1) > = 3) {
        return 404;
    }else {
        return RunGameApp(argc, argv);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_Benno111_dorfplatformertimetravel_MainActivity_runNativeGame(JNIEnv*, jobject) {
    char arg0[] = "platformer";
    char* argv[] = { arg0, nullptr };
    if((date.tm_year+1900) > 2027 || (date.tm_mon+1) > = 3) {
        char arg0[] = "game over";
    }else {
        RunGameApp(1, argv);
    }
}
#endif
