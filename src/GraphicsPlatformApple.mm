#include "GraphicsPlatformApple.h"
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Foundation/Foundation.h>
#include <TargetConditionals.h>

namespace GraphicsPlatform {
static std::string name(id<MTLDevice> device) {
    const char* value = device ? [[device name] UTF8String] : nullptr;
    return value ? value : "";
}
AppleDevices appleDevices() {
    @autoreleasepool {
        AppleDevices result;
        id<MTLDevice> system = MTLCreateSystemDefaultDevice();
        result.systemName = name(system);
#if TARGET_OS_OSX
        NSArray<id<MTLDevice>>* devices = MTLCopyAllDevices();
        result.count = [devices count];
        for (id<MTLDevice> device in devices) {
            if ([device isLowPower] && result.lowPowerName.empty()) result.lowPowerName = name(device);
#if defined(SDL_PROP_RENDERER_CREATE_METAL_DEVICE_POINTER)
            result.exact.push_back({"metal:" + std::to_string([device registryID]), name(device) + " (Metal)"});
#endif
        }
#if !__has_feature(objc_arc)
        [devices release];
#endif
#else
        result.count = system ? 1 : 0;
#endif
#if !__has_feature(objc_arc)
        [system release];
#endif
        return result;
    }
}
std::string metalRendererDevice(SDL_Renderer* renderer) {
    @autoreleasepool {
        CAMetalLayer* layer = (__bridge CAMetalLayer*)SDL_GetRenderMetalLayer(renderer);
        return layer ? name(layer.device) : "";
    }
}
SDL_Renderer* createMetalRenderer(SDL_Window* window, const std::string& selection) {
#if TARGET_OS_OSX && defined(SDL_PROP_RENDERER_CREATE_METAL_DEVICE_POINTER)
    @autoreleasepool {
        NSArray<id<MTLDevice>>* devices = MTLCopyAllDevices();
        SDL_Renderer* renderer = nullptr;
        for (id<MTLDevice> device in devices) {
            if (selection != "metal:" + std::to_string([device registryID])) continue;
            const auto props = SDL_CreateProperties();
            if (props) {
                if (SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, "metal") &&
                    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window) &&
                    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_METAL_DEVICE_POINTER, (__bridge void*)device))
                    renderer = SDL_CreateRendererWithProperties(props);
                SDL_DestroyProperties(props);
            }
            if (renderer) {
                CAMetalLayer* layer = (__bridge CAMetalLayer*)SDL_GetRenderMetalLayer(renderer);
                if (!layer || layer.device != device) { SDL_DestroyRenderer(renderer); renderer = nullptr; }
            }
            break;
        }
#if !__has_feature(objc_arc)
        [devices release];
#endif
        return renderer;
    }
#else
    (void)window; (void)selection;
    return nullptr;
#endif
}
}
