#pragma once
#include "TitleMenuLayout.h"
#include "TextRenderer.h"

namespace TitleMenuText {
using namespace TitleMenuLayout;
inline SDL_Rect sdl(Rect r) {return {r.x,r.y,r.w,r.h};}
inline Rect bounds(SDL_Rect r) {return {r.x,r.y,r.w,r.h};}
inline TextSize measure(FontSize font,const std::string& value) {
    ScopedTextScale scale(font.multiplier);
    // Round up the width and leave a pixel for native-resolution rounding.
    return {MeasureTextWidth(font.base,value)+1,MeasureTextHeight(font.base)+1};
}
inline FittedText fit(Rect r,float desired,const std::string& value) {
    return fitText(desired,r.w,r.h,[&](FontSize font){return measure(font,value);});
}
inline void draw(SDL_Renderer* renderer,Rect r,const std::string& value,const FittedText& text,
                 SDL_Color color={255,255,255,255}) {
    if(text.units<=0 || value.empty())return;
    ScopedTextScale scale(text.font.multiplier);
    DrawTextColored(renderer,r.x+(r.w-text.size.w)/2,r.y+(r.h-text.size.h)/2,
        text.font.base,value,color);
}
inline void centered(SDL_Renderer* renderer,Rect r,float desired,const std::string& value,
                     SDL_Color color={255,255,255,255}) {
    draw(renderer,r,value,fit(r,desired,value),color);
}
inline void footer(SDL_Renderer* renderer,Rect r,float desired,int spacing,
                   const std::string& version,const std::string& copyright) {
    const auto layout=fitFooter(r,desired,spacing,
        [&](FontSize font){return measure(font,version);},
        [&](FontSize font){return measure(font,copyright);});
    if(layout.fitted.units<=0)return;
    ScopedTextScale scale(layout.fitted.font.multiplier);
    DrawGameText(renderer,layout.version.x,layout.version.y,layout.fitted.font.base,version);
    DrawGameText(renderer,layout.copyright.x,layout.copyright.y,layout.fitted.font.base,copyright);
}
}
