#pragma once
namespace GraphicsEffects {
// User preference, not tied to dynamic resolution, low power, or the renderer.
inline bool simplified=false;
inline bool blurEnabled(){return !simplified;}
}
