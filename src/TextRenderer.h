#pragma once

#include <string>
#include <SDL3/SDL.h>

// All game text uses the bundled assets/Fonts/Main.ttf font.
bool InitTextRenderer();
void ShutdownTextRenderer();
void ClearTextRendererCache(SDL_Renderer* ren = nullptr);
void CollectTextRendererGarbage(Uint64 maxIdleMs = 15000, size_t targetEntriesPerRenderer = 256);
void SetTextScaleMultiplier(float multiplier);
float GetTextScaleMultiplier();
class ScopedTextScale {
    float previous;
public:
    explicit ScopedTextScale(float scale) : previous(GetTextScaleMultiplier()) { SetTextScaleMultiplier(scale); }
    ~ScopedTextScale() { SetTextScaleMultiplier(previous); }
    ScopedTextScale(const ScopedTextScale&) = delete;
    ScopedTextScale& operator=(const ScopedTextScale&) = delete;
};
int MeasureTextHeight(int scale);
float FitTextMultiplier(int scale, const std::string& text, int width, int height);

void SetNativeTextResolutionEnabled(bool enabled);
bool GetNativeTextResolutionEnabled();
void BeginNativeTextOverlay(SDL_Renderer* ren, int logicalW, int logicalH, const SDL_Rect& outputRect);
void FlushNativeTextOverlay(SDL_Renderer* ren);
// Retain the completed draw list for an on-demand title backdrop snapshot.
void FlushNativeTextOverlay(SDL_Renderer* ren, bool retainForBackdrop);
bool CompositeRetainedNativeTextOverlay(SDL_Renderer* ren, SDL_Texture* target);
void CancelNativeTextOverlay(SDL_Renderer* ren);

void DrawGameText(SDL_Renderer* ren, int x, int y, int scale, const std::string& text);
void DrawTextColored(SDL_Renderer* ren, int x, int y, int scale, const std::string& text, const SDL_Color& color);
void DrawNumberCentered(SDL_Renderer* ren, int x, int y, int scale, int value);
void DrawDebugNumber(SDL_Renderer* ren, int x, int y, int scale, const std::string& label, int value);
int MeasureTextWidth(int scale, const std::string& text);

