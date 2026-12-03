#include "GameApp.h"

#if defined(__ANDROID__)
#include <jni.h>

extern "C" int SDL_main(int argc, char** argv) {
    if(year>2027 || month>=3)return 0;
    return RunGameApp(argc, argv);
}

extern "C" JNIEXPORT void JNICALL
Java_com_Benno111_dorfplatformertimetravel_MainActivity_runNativeGame(JNIEnv*, jobject) {
    char arg0[] = "platformer";
    char* argv[] = { arg0, nullptr };
    if(year>2027 || month>=3)return 3;
    RunGameApp(1, argv);
}
#endif
