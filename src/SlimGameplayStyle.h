#pragma once
#include "UnifiedMenuStyle.h"
#include "UiScale.h"

// Presentation-only helpers shared by the independent intro and gameplay tests.
// No input, score, timer, or level state is owned by this renderer.
namespace SlimGameplay {
inline constexpr double introSeconds = 0.78;
inline double stage(double t,double start,double span) {
    return std::clamp((t-start)/span,0.0,1.0);
}
inline bool introTextVisible(double t) { return t>0.30 && t<1.0; }
inline int slide(int distance,double progress) {
    return int(std::lround(distance*(1.0-std::clamp(progress,0.0,1.0))));
}
inline SDL_Rect shifted(SDL_Rect r,int x,int y=0) {r.x+=x;r.y+=y;return r;}
struct IntroLayout { SDL_Rect title{}, area{}; float scale=1.f; };
inline IntroLayout introLayout(int w,int h,UiScale::Preferences prefs,double t) {
    const auto fixed=UiScale::fixedWindow(w,h,820,250,UiScale::menuScreenMultiplier(w,h),
        UiScale::multiplier(prefs.percent)*UiScale::menuScreenMultiplier(w,h),
        UiScale::clampEdgePadding(prefs.edge)+16,UiScale::clampMenuPadding(prefs.menu));
    const auto& r=fixed.frame;
    const int gap=std::max(1,r.h/20), areaH=std::max(1,r.h/3);
    return {{r.x-slide(r.x+r.w,stage(t,0.0,.60)),r.y,r.w,std::max(1,r.h-areaH-gap)},
        {r.x+slide(w-r.x,stage(t,.16,.68)),r.y+r.h-areaH,r.w,areaH},fixed.contentScale};
}
inline SDL_Rect inner(SDL_Rect r,int inset) {
    inset=std::clamp(inset,0,std::max(0,(std::min(r.w,r.h)-1)/2));
    return {r.x+inset,r.y+inset,r.w-2*inset,r.h-2*inset};
}
inline void centered(SDL_Renderer* ren,SDL_Rect r,const std::string& value,int size,float scale,SDL_Color ink=UnifiedMenu::textColor) {
    if(r.w<=0||r.h<=0||value.empty())return;
    ScopedTextScale preferred(scale);
    ScopedTextScale fitted(FitTextMultiplier(size,value,r.w,r.h));
    DrawTextColored(ren,r.x+(r.w-MeasureTextWidth(size,value))/2,r.y+(r.h-MeasureTextHeight(size))/2,size,value,ink);
}
inline void intro(SDL_Renderer* ren,int w,int h,UiScale::Preferences prefs,double t,
                  const std::string& title,const std::string& area,const ModalBackdrop& backdrop) {
    if(backdrop.texture())backdrop.drawRegion(ren,{0,0,float(w),float(h)},255,true);
    UnifiedMenu::PaintState paint(ren);
    SDL_SetRenderDrawColor(ren,12,17,25,155);
    SDL_FRect screen{0,0,float(w),float(h)};
    SDL_RenderFillRect(ren,&screen);
    UnifiedMenu::ScopedSkin skin(ren,{},&backdrop);
    const auto layout=introLayout(w,h,prefs,t);
    // The title and area badges enter from opposite edges; the top accent
    // follows the original third stage. Same text window and outer fade.
    UnifiedMenu::panel(ren,layout.title);
    UnifiedMenu::panel(ren,layout.area);
    SDL_Rect accent=inner(layout.title,6);
    accent.h=std::max(1,accent.h/24);
    accent.w=int(accent.w*stage(t,.08,.60));
    UnifiedMenu::rounded(ren,UnifiedMenu::rect(accent),0,UnifiedMenu::accent);
    if(introTextVisible(t)) {
        const int inset=12+UiScale::clampMenuPadding(prefs.menu)/2;
        centered(ren,inner(layout.title,inset),title,6,layout.scale);
        centered(ren,inner(layout.area,inset),area,4,layout.scale,UnifiedMenu::accent);
    }
}
struct HudLayout {
    SDL_Rect stats{}, lives{}, air{};
    int rowH=1, pad=1;
    float scale=1.f;
};
inline HudLayout hudLayout(int w,int h,UiScale::Preferences prefs,int rows,float completion,
                           int bottomLimit) {
    w=std::max(1,w);h=std::max(1,h);rows=std::clamp(rows,2,3);
    const int edge=UiScale::safePadding(w,h,20+UiScale::clampEdgePadding(prefs.edge));
    const int available=std::max(3,(w-2*edge)/3);
    const int limit=std::max(edge,std::min(h-edge,bottomLimit));
    const int height=std::max(3,limit-edge);
    const float base=UiScale::menuScreenMultiplier(w,h);
    const float requested=UiScale::multiplier(prefs.percent)*base;
    const float scale=std::max(.01f,std::min({requested,available/420.f,height/float((rows+2)*64+24)}));
    const int pad=std::clamp(int(std::lround(8*scale))+UiScale::clampMenuPadding(prefs.menu)/4,1,
        std::max(1,std::min(available/10,height/16)));
    const int width=std::max(1,std::min(available,int(std::lround(420*scale))+2*pad));
    const int row=std::max(1,std::min(int(std::lround(58*scale)),std::max(1,(height-4*pad-12)/(rows+1))));
    const int block=std::min(height,rows*row+2*pad);
    const int livesH=std::min(height,row+2*pad);
    // Move fully beyond the left edge, even for very large UI scales.
    const int offset=-int(std::lround(std::clamp(completion,0.f,1.f)*(edge+width+4)));
    const int livesY=std::max(edge,limit-livesH);
    return {{edge+offset,edge,width,block},{edge+offset,livesY,width,livesH},
        {(w-width)/2,edge,width,std::min(height,row+std::max(6,row/3)+2*pad)},row,pad,scale};
}
inline void stat(SDL_Renderer* ren,SDL_Rect r,UnifiedMenu::Icon icon,const std::string& label,
                 const std::string& value,float scale) {
    if(r.w<=0||r.h<=0)return;
    const int gap=std::max(1,r.h/12);
    const int glyph=std::max(1,std::min(r.h*3/5,r.w/9));
    UnifiedMenu::icon(ren,icon,SDL_Rect{r.x,r.y+(r.h-glyph)/2,glyph,glyph});
    const int left=r.x+glyph+gap;
    const int split=r.x+r.w/2;
    SDL_Rect name{left,r.y,std::max(0,split-left-gap),r.h};
    SDL_Rect amount{split,r.y,std::max(0,r.x+r.w-split),r.h};
    centered(ren,name,label,2,scale,UnifiedMenu::muted);
    centered(ren,amount,value,3,scale);
}
inline void stats(SDL_Renderer* ren,const HudLayout& l,int coins,const std::string& timer,
                  bool showScore,const std::string& score,bool showLives,int lives) {
    UnifiedMenu::panel(ren,l.stats);
    SDL_Rect row=inner(l.stats,l.pad);
    row.h=l.rowH;
    stat(ren,row,UnifiedMenu::Icon::Coin,"COINS",std::to_string(coins),l.scale);
    row.y+=l.rowH;
    stat(ren,row,UnifiedMenu::Icon::Clock,"TIME",timer,l.scale);
    if(showScore) {
        row.y+=l.rowH;
        stat(ren,row,UnifiedMenu::Icon::Trophy,"SCORE",score,l.scale);
    }
    if(showLives) {
        UnifiedMenu::panel(ren,l.lives);
        stat(ren,inner(l.lives,l.pad),UnifiedMenu::Icon::Heart,"LIVES",std::to_string(lives),l.scale);
    }
}
inline void air(SDL_Renderer* ren,const HudLayout& l,const std::string& label,float fraction,SDL_Color ink) {
    UnifiedMenu::panel(ren,l.air);
    auto r=inner(l.air,l.pad);
    const int barH=std::max(1,r.h/4);
    centered(ren,{r.x,r.y,r.w,std::max(1,r.h-barH-3)},label,3,l.scale,ink);
    SDL_FRect track{float(r.x),float(r.y+r.h-barH),float(r.w),float(barH)};
    UnifiedMenu::bevel(ren,track,UnifiedMenu::trackColor);
    track=UnifiedMenu::inset(track,std::min(2.f,track.h/4));
    track.w*=std::clamp(fraction,0.f,1.f);
    UnifiedMenu::rounded(ren,track,0,ink);
}
}
