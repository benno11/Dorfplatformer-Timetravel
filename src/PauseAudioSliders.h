#pragma once
#include "UnifiedMenuStyle.h"
#include "GameSupport.h"
#include "UiScale.h"
#include "SliderTexture.h"
#include "PauseUiIcons.h"
#include "TextRenderer.h"
#include "CanvasPresentation.h"
#include "ButtonAnimation.h"
#include <array>

class PauseAudioSliders {
    std::array<SDL_Texture*,3> textures_{};
    PauseUiIcons icons_;
    int drag_=-1;
    float layoutScale_=1.f;
    SDL_FingerID finger_=0;
    bool touch_=false;
    std::array<float,2> displayed_{};
    Uint64 lastDraw_=0;
public:
    std::array<SDL_Rect,2> tracks{},rows{};
    explicit PauseAudioSliders(SDL_Renderer* renderer) : icons_(renderer) {
        const char* paths[]={"assets/UI/slider-track.png","assets/UI/slider-fill.png","assets/UI/slider-thumb.png"};
        if(renderer) for(int i=0;i<3;++i) textures_[i]=loadTextureSafe(renderer,paths[i]);
    }
    ~PauseAudioSliders(){for(auto* texture:textures_)if(texture)SDL_DestroyTexture(texture);}
    void cancel(){drag_=-1;}
    bool dragging() const {return drag_>=0;}
    SDL_Texture* pauseIcon() const {return icons_.pause();}
    void layout(int width,int height,int buttonBottom,float scale,int slideY=0) {
        layoutScale_=std::max(.15f,scale);
        const int rowH=std::max(20,(int)std::lround(44*layoutScale_));
        const int edge=UiScale::safePadding(width,height,UiScale::preferences.edge+UiScale::preferences.menu);
        const int w=std::min(std::max(60,width-32-2*edge),std::max(80,(int)std::lround(360*scale)));
        const int top=std::min(buttonBottom+8,height-rowH*2-16-edge)+slideY;
        for(int i=0;i<2;++i){
            rows[i]={width/2-w/2,top+i*rowH,w,rowH};
            const int left=std::min(w/2,std::max(12,int(40*layoutScale_))),right=std::min(w/4,std::max(4,int(16*layoutScale_)));
            const int trackH=std::max(3,int(8*layoutScale_));
            tracks[i]={rows[i].x+left,rows[i].y+(rowH-trackH)/2,std::max(1,w-left-right),trackH};
        }
    }
    bool input(const SDL_Event& e,SDL_Window* window,int width,int height,int& music,int& sfx,int& selected,bool& changed) {
        bool start=false,motion=false,finish=false;float x=0,y=0;
        const bool mouse=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP || e.type==SDL_EVENT_MOUSE_MOTION;
        if(mouse) {
            if((e.type==SDL_EVENT_MOUSE_MOTION ? e.motion.windowID : e.button.windowID)!=SDL_GetWindowID(window))return false;
            if((e.type==SDL_EVENT_MOUSE_MOTION ? e.motion.which : e.button.which)==SDL_TOUCH_MOUSEID) return false;
            start=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT;
            finish=e.type==SDL_EVENT_MOUSE_BUTTON_UP && e.button.button==SDL_BUTTON_LEFT && !touch_;
            motion=e.type==SDL_EVENT_MOUSE_MOTION && !touch_;
            float wx=e.type==SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x;
            float wy=e.type==SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y;
            int ww=0,wh=0;SDL_GetWindowSize(window,&ww,&wh);
            int gx=0,gy=0;
            if(ww<=0 || wh<=0 || !CanvasPresentation::toCanvas(std::clamp((int)wx,0,ww-1),std::clamp((int)wy,0,wh-1),ww,wh,width,height,gx,gy))return false;
            x=(float)gx;y=(float)gy;
        } else if(e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_FINGER_MOTION || e.type==SDL_EVENT_FINGER_UP) {
            if(e.tfinger.windowID && e.tfinger.windowID!=SDL_GetWindowID(window))return false;
            start=e.type==SDL_EVENT_FINGER_DOWN;
            if(!start && (!touch_ || e.tfinger.fingerID!=finger_))return false;
            motion=e.type==SDL_EVENT_FINGER_MOTION;finish=e.type==SDL_EVENT_FINGER_UP;
            x=e.tfinger.x*width;y=e.tfinger.y*height;
        } else if(e.type==SDL_EVENT_FINGER_CANCELED || e.type==SDL_EVENT_WINDOW_FOCUS_LOST) { cancel();return false; }
        else return false;
        if(start) {
            if(drag_>=0)return true;
            SDL_Point point{(int)x,(int)y};
            for(int i=0;i<2;++i)if(SDL_PointInRect(&point,&rows[i])) {
                drag_=i;touch_=!mouse;finger_=touch_?e.tfinger.fingerID:0;selected=4+i;break;
            }
        }
        if(drag_<0)return false;
        if(start || motion || finish){
            int& value=drag_==0?music:sfx;
            const int next=UiScale::fromSliderX((int)x,tracks[drag_],0,128);
            changed=changed || next!=value;value=next;
        }
        if(finish)cancel();
        return true;
    }
    void draw(SDL_Renderer* renderer,ButtonAnimations& animations,SDL_Window* window,int width,int height,
              int music,int sfx,int selected,Uint8 alpha) {
        const Uint64 now=SDL_GetTicksNS();
        const bool firstFrame=lastDraw_==0 || now-lastDraw_>250000000;
        const float dt=lastDraw_ ? std::min(0.1f,(now-lastDraw_)/1000000000.0f) : 0;
        lastDraw_=now;
        const auto sprite=[&](int index,const SDL_FRect& rect){
            if(rect.w<=0)return;
            if(textures_[index]) {
                SDL_SetTextureAlphaMod(textures_[index],alpha);
                SDL_SetTextureBlendMode(textures_[index],SDL_BLENDMODE_BLEND);
            }
            if(!DrawSliderTextureF(renderer,textures_[index],rect)) {
                SDL_SetRenderDrawColor(renderer,120,190,230,alpha);SDL_RenderFillRect(renderer,&rect);
            }
        };
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        for(int i=0;i<2;++i){
            const int value=i==0?music:sfx;
            const auto& row=rows[i];const auto& track=tracks[i];
            // Ease the visual position only; input and audio keep their immediate value.
            const float target=value/128.0f;
            if(firstFrame) displayed_[i]=target;
            else displayed_[i]+=(target-displayed_[i])*(1.0f-std::exp(-28.0f*dt));
            if(std::fabs(displayed_[i]-target)<0.0001f)displayed_[i]=target;
            SDL_SetRenderDrawColor(renderer,0,0,0,alpha);
            // Pixel-art music note and speaker icons.
            const int x=row.x+8,y=row.y+row.h/2-8;
            if(UnifiedMenu::enabled()) {
                UnifiedMenu::button(renderer,row,selected==4+i,false,alpha);
                const int size=std::max(1,std::min(int(32*layoutScale_),row.h-4));
                UnifiedMenu::icon(renderer,i==0?UnifiedMenu::Icon::Music:UnifiedMenu::Icon::Speaker,
                    SDL_Rect{row.x+std::max(1,int(4*layoutScale_)),row.y+(row.h-size)/2,size,size},UnifiedMenu::faded(UnifiedMenu::accent,alpha));
            } else if(auto* icon=icons_.audio(i)) {
                SDL_SetTextureAlphaMod(icon,alpha);
                const SDL_Rect dst{row.x+4,row.y+row.h/2-16,32,32};
                SDL_RenderCopy(renderer,icon,nullptr,&dst);
            } else if(i==0){
                SDL_RenderLine(renderer,x+8,y-8,x+8,y+9);SDL_RenderLine(renderer,x+8,y-8,x+20,y-11);
                SDL_RenderLine(renderer,x+20,y-11,x+20,y+6);
                SDL_Rect a{x,y+6,9,6},b{x+12,y+3,9,6};SDL_RenderFillRect(renderer,&a);SDL_RenderFillRect(renderer,&b);
            } else {
                SDL_Rect speaker{x,y,6,10};SDL_RenderFillRect(renderer,&speaker);
                SDL_RenderLine(renderer,x+6,y,x+13,y-6);SDL_RenderLine(renderer,x+13,y-6,x+13,y+16);
                SDL_RenderLine(renderer,x+13,y+16,x+6,y+10);
                SDL_RenderLine(renderer,x+18,y-2,x+22,y+5);SDL_RenderLine(renderer,x+22,y+5,x+18,y+12);
            }
            const float fill=track.w*displayed_[i];
            if(UnifiedMenu::enabled()) UnifiedMenu::sliderTrack(renderer,SDL_FRect{(float)track.x,(float)track.y,(float)track.w,(float)track.h},displayed_[i],alpha);
            else {
                sprite(0,SDL_FRect{(float)track.x,(float)track.y,(float)track.w,(float)track.h});
                sprite(1,SDL_FRect{(float)track.x,(float)track.y,fill,(float)track.h});
            }
            const int rounded=(int)std::lround(fill);
            const int tw=std::max(5,int(16*layoutScale_)),th=std::max(8,int(26*layoutScale_));
            const SDL_Rect thumb{track.x+rounded-tw/2,track.y+(track.h-th)/2,tw,th};
            const auto animated=animations.drawRect(4+i,thumb,selected==4+i,window,width,height);
            const SDL_FRect thumbDraw{animated.x+fill-rounded,(float)animated.y,(float)animated.w,(float)animated.h};
            if(UnifiedMenu::enabled()) UnifiedMenu::sliderThumb(renderer,thumbDraw,selected==4+i,alpha);
            else sprite(2,thumbDraw);
        }
    }
};
