#pragma once
#include "TextRenderer.h"
#include "UiScale.h"
#include "UnifiedMenuStyle.h"
#include <SDL3/SDL.h>
#include <string>
#include <algorithm>
#include <cmath>

// Shared first-frame-safe drawing path: no gameplay textures, audio or menu loop.
// progress < 0 is indeterminate (resume/transition); otherwise it is actual progress.
inline void DrawSilentLoadingScreen(SDL_Renderer* renderer, const std::string& label,
                                    bool slim=false, float progress=-1.0f,
                                    const std::string& heading="Loading") {
    if(!renderer) return;
    CancelNativeTextOverlay(renderer);
    Uint8 r=0, g=0, b=0, a=255; SDL_BlendMode blend{};
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a); SDL_GetRenderDrawBlendMode(renderer, &blend);
    SDL_Texture* target = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, nullptr);
    float sx=1, sy=1; int logicalW=0, logicalH=0;
    SDL_RendererLogicalPresentation presentation{};
    SDL_Rect viewport{}, clip{};
    const bool viewportSet = SDL_RenderViewportSet(renderer), clipped = SDL_RenderClipEnabled(renderer);
    SDL_GetRenderScale(renderer, &sx, &sy);
    SDL_GetRenderViewport(renderer, &viewport); SDL_GetRenderClipRect(renderer, &clip);
    SDL_GetRenderLogicalPresentation(renderer, &logicalW, &logicalH, &presentation);
    SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderViewport(renderer, nullptr); SDL_SetRenderClipRect(renderer, nullptr); SDL_SetRenderScale(renderer, 1, 1);
    int width=0, height=0; SDL_GetCurrentRenderOutputSize(renderer, &width, &height);
    SDL_SetRenderDrawColor(renderer, 20, 26, 34, 255); SDL_RenderClear(renderer);
    // Keep an existing scene intact; startup without a scene uses the clear color.
    if(UnifiedMenu::enabled() && target)
        SDL_RenderTexture(renderer,target,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
    const auto prefs=UiScale::preferences;
    const int edge=UiScale::safePadding(width,height,prefs.edge);
    const int pad=prefs.menu;
    const float base=std::max(.5f,std::min(width/640.f,height/360.f));
    const auto fixed=UiScale::fixedWindow(width,height,420,142,base,base*UiScale::multiplier(prefs.percent),edge+8,pad);
    const float unit=fixed.contentScale;
    ScopedTextScale loadingText(unit);
    if(!slim && !UnifiedMenu::enabled()) {
        DrawGameText(renderer, (width - MeasureTextWidth(2,label))/2, height/2-MeasureTextHeight(2)/2, 2, label);
    } else if(width>0 && height>0) {
        const auto panel=UnifiedMenu::rect(fixed.frame);
        const auto content=UnifiedMenu::rect(fixed.content);
        const float w=content.w;
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        if(UnifiedMenu::enabled()) {
            // Startup/loading may not have a captured scene; the fallback tint is visible too.
            UnifiedMenu::ScopedSkin loadingSkin(renderer);
            UnifiedMenu::window(renderer,panel);
        } else {
        SDL_SetRenderDrawColor(renderer, 8, 12, 19, 110);
        SDL_FRect shadow{panel.x+3*unit,panel.y+4*unit,panel.w,panel.h};
        SDL_RenderFillRect(renderer,&shadow);
        SDL_SetRenderDrawColor(renderer, 43, 53, 67, 240);
        SDL_RenderFillRect(renderer,&panel);
        SDL_SetRenderDrawColor(renderer, 215, 227, 239, 175);
        SDL_RenderRect(renderer,&panel);
        }
        auto centered=[&](const std::string& text,int scale,float y) {
            while(scale>1 && MeasureTextWidth(scale,text)>w-16*unit) --scale;
            DrawGameText(renderer,(width-MeasureTextWidth(scale,text))/2,int(y),scale,text);
        };
        centered(heading,3,content.y+14*unit);
        if(UnifiedMenu::enabled() && MeasureTextWidth(3,heading)+56*unit<w) {
            UnifiedMenu::icon(renderer,UnifiedMenu::Icon::Clock,SDL_FRect{content.x+12*unit,content.y+12*unit,22*unit,22*unit});
        }
        centered(label,2,content.y+48*unit);
        const SDL_FRect track{content.x+w*.10f,content.y+106*unit,w*.80f,std::max(2.0f,5*unit)};
        SDL_SetRenderDrawColor(renderer, 15, 23, 33, 255);
        if(UnifiedMenu::enabled()) UnifiedMenu::sliderTrack(renderer,track,0.f);
        else SDL_RenderFillRect(renderer,&track);
        SDL_FRect fill=track;
        if(std::isfinite(progress) && progress>=0) {
            fill.w*=std::clamp(progress,0.0f,1.0f);
            centered(std::to_string(int(std::clamp(progress,0.0f,1.0f)*100))+"%",
                     1,content.y+82*unit);
        } else {
            fill.w*=0.25f;
            const float phase=float(SDL_GetTicks()%1600)/1600.0f;
            fill.x+=(track.w-fill.w)*(phase<.5f?phase*2:(1-phase)*2);
        }
        SDL_SetRenderDrawColor(renderer, 165, 211, 245, 255);
        if(UnifiedMenu::enabled()) UnifiedMenu::rounded(renderer,fill,0,UnifiedMenu::accent);
        else if(fill.w>0) SDL_RenderFillRect(renderer,&fill);
    }
    SDL_RenderPresent(renderer);
    SDL_SetRenderLogicalPresentation(renderer, logicalW, logicalH, presentation);
    SDL_SetRenderScale(renderer, sx, sy);
    SDL_SetRenderViewport(renderer, viewportSet ? &viewport : nullptr);
    SDL_SetRenderClipRect(renderer, clipped ? &clip : nullptr);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer, r, g, b, a); SDL_SetRenderDrawBlendMode(renderer, blend);
}
