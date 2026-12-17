#include "IosBackgroundAudio.h"
#import <AVFoundation/AVFoundation.h>
#include <SDL3/SDL.h>

bool IosBackgroundAudio::apply(Mode mode) {
    @autoreleasepool {
        AVAudioSession* session = [AVAudioSession sharedInstance];
        AVAudioSessionCategoryOptions options = AVAudioSessionCategoryOptionMixWithOthers;
        if (mode == Mode::Duck) options |= AVAudioSessionCategoryOptionDuckOthers;
        if (mode == Mode::Interrupt) options = 0;
        // The system owns the attenuation of other audio sessions; no custom
        // percentage or system-volume change is available to this game.
        NSError* error = nil;
        if (![session setCategory:AVAudioSessionCategoryPlayback
                            mode:AVAudioSessionModeDefault
                         options:options
                           error:&error]) {
            SDL_Log("iOS background audio: %s", error ? error.localizedDescription.UTF8String : "unknown error");
            return false;
        }
        return true;
    }
}
