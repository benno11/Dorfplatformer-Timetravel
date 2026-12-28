#include "SlimGameplayStyle.h"
#include "UnifiedMenuStyle.h"
#include "UiHoverInput.h"
#include "ControllerNavigation.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
int MeasureTextWidth(int scale,const std::string& value) {
    return scale*6*static_cast<int>(value.size());
}
int main() {
    using namespace UnifiedMenu;
    // Pointer focus releases the keyboard selection; key repeats cannot reclaim it.
    UiHoverInput::Tracker tracker;
    SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;tracker.observe(event);
    assert(tracker.allowsKeyboardSelection());
    event={};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.which=1;tracker.observe(event);
    assert(tracker.allowsHover()&&!tracker.allowsKeyboardSelection());
    event={};event.type=SDL_EVENT_KEY_DOWN;event.key.repeat=true;tracker.observe(event);
    assert(!tracker.allowsKeyboardSelection());
    event.key.repeat=false;tracker.observe(event);assert(tracker.allowsKeyboardSelection());
    // Simulated controller axis events need no physical gamepad to verify focus navigation.
    ControllerNavigation controller;
    event={};event.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;event.gaxis.which=42;event.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTX;event.gaxis.value=21000;
    controller.observe(event);assert(event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN&&event.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    event={};event.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;event.gaxis.which=42;event.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTX;event.gaxis.value=15000;
    controller.observe(event);assert(event.type==SDL_EVENT_GAMEPAD_AXIS_MOTION);
    event.gaxis.value=0;controller.observe(event);assert(event.type==SDL_EVENT_GAMEPAD_BUTTON_UP&&event.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    event={};event.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;event.gaxis.which=42;event.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTY;event.gaxis.value=-22000;
    controller.observe(event);assert(event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN&&event.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_UP);
    event={};event.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;event.gaxis.which=42;event.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTY;event.gaxis.value=22000;
    controller.observe(event);assert(event.type==SDL_EVENT_GAMEPAD_BUTTON_UP&&event.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_UP);
    assert(controller.pop(event)&&event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN&&event.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    controller.forget(42);assert(!controller.pop(event));
    GraphicsEffects::simplified=true;assert(!GraphicsEffects::blurEnabled());GraphicsEffects::simplified=false;assert(GraphicsEffects::blurEnabled());
    assert(!enabled());setEnabled(true);assert(enabled());setEnabled(false);assert(!enabled());
    assert(forAction("menu","mainplay")==Icon::Play);
    assert(forAction("menu","settingsdisplay")==Icon::Display);
    assert(forAction("menu","settingsaudio")==Icon::Speaker);
    assert(forAction("menu","settingsexperiments")==Icon::Experiment);
    assert(forAction("menu","onlinelevels")==Icon::Globe);
    assert(forAction("menu","savedlevels")==Icon::Save);
    assert(forAction("menu","settingsmods")==Icon::Puzzle);
    assert(forAction("menu","settingsserver")==Icon::Server);
    assert(forAction("quick_resume")==Icon::Play);
    assert(forAction("delete_level")==Icon::Trash);
    assert(forAction("menu","settingsgeneral","Back")==Icon::Back);
    assert(forAction("local_server_address")==Icon::Server);
    assert(forAction("increase")==Icon::Plus);
    assert(forAction("decrease")==Icon::Minus);
    assert(forAction("unknown")==Icon::Forward);
    assert(destructive(Icon::Trash)&&destructive(Icon::Close)&&!destructive(Icon::Back));
    // Real windows must remain visible even without a cached blur. Their
    // fill is translucent and their high-contrast frame is never disabled.
    const auto windowGlass = windowMaterial(true);
    const auto windowFallback = windowMaterial(false);
    assert(windowGlass.fill.a > 0 && windowGlass.fill.a < 128);
    assert(windowFallback.fill.a >= windowGlass.fill.a && windowFallback.fill.a < 255);
    assert(windowGlass.outerEdge.a > 180 && windowGlass.innerEdge.a > 180);
    assert(windowFallback.outerEdge.a == windowGlass.outerEdge.a);
    assert(windowBlurOpacity > 0 && windowBlurOpacity < 255);
    assert(faded(windowGlass.innerEdge,0).a == 0);
    for(float width:{1.f,24.f,72.f,300.f}) for(float height:{1.f,20.f,60.f,300.f}) {
        const SDL_FRect bounds{13,27,width,height};
        const auto frame=inset(bounds,std::min(1.f,std::min(width,height)*.15f));
        const auto radius=windowRadius(frame);
        assert(radius>=0 && radius<=std::min(frame.w,frame.h)*.5f);
        const auto shape=GlassButton::mesh(frame,radius);
        for(const auto& v:shape.vertices) {
            assert(v.position.x>bounds.x && v.position.y>bounds.y);
            assert(v.position.x<bounds.x+width && v.position.y<bounds.y+height);
        }
    }
    const auto normal=GlassButton::material(false,false,false,true);
    const auto focus=GlassButton::material(true,false,false,true);
    const auto disabled=GlassButton::material(true,false,true,true);
    const auto destructiveFace=GlassButton::material(false,true,false,true);
    const auto fallback=GlassButton::material(false,false,false,false);
    assert(normal.fill.a<200&&fallback.fill.a>normal.fill.a);
    assert(focus.edge.a>normal.edge.a&&disabled.edge.a<normal.edge.a);
    assert(destructiveFace.fill.r>destructiveFace.fill.g);
    const auto fadedFace=GlassButton::tint(normal.fill,0);
    assert(fadedFace.a==0);
    const auto fullTint=GlassButton::tint(normal.fill,255);
    const auto halfTint=GlassButton::tint(normal.fill,128);
    assert(fullTint.r==halfTint.r&&fullTint.g==halfTint.g&&fullTint.b==halfTint.b);
    assert(halfTint.a<fullTint.a);
    assert(focus.fill.r>normal.fill.r&&disabled.fill.a>normal.fill.a);
    for(float width:{1.f,24.f,72.f,300.f})for(float height:{1.f,20.f,60.f,300.f}) {
        const SDL_FRect bounds{13,27,width,height};
        const auto radius=GlassButton::radius(bounds);
        assert(radius>=0&&radius<=std::min(width,height)*.5f);
        const auto shape=GlassButton::mesh(bounds,radius);
        assert(shape.outline.front().x==shape.outline.back().x);
        assert(shape.outline.front().y==shape.outline.back().y);
        for(const auto& v:shape.vertices) {
            assert(v.position.x>=bounds.x-.001f&&v.position.x<=bounds.x+width+.001f);
            assert(v.position.y>=bounds.y-.001f&&v.position.y<=bounds.y+height+.001f);
        }
        for(const int index:GlassButton::indices)assert(index>=0&&index<int(shape.vertices.size()));
    }
    const auto play=buttonInk(Icon::Play);
    const auto quit=buttonInk(Icon::Close);
    assert(play.g>play.r&&play.g>play.b&&quit.r>quit.g&&quit.r>quit.b);
    assert(buttonInk(Icon::Settings).r>220 && buttonInk(Icon::Settings,true).r<220);
    for(int w=1;w<=640;w+=3) for(int h=1;h<=160;h+=3) {
        const SDL_Rect r{8,12,w,h};
        const auto l=labelLayout(r);
        const auto within=[&](SDL_Rect a) {
            assert(a.w>=0&&a.h>=0);
            if(a.w&&a.h) assert(a.x>=r.x&&a.y>=r.y&&a.x+a.w<=r.x+r.w&&a.y+a.h<=r.y+r.h);
        };
        within(l.glyph);within(l.text);
        if(l.text.w) assert(l.glyph.x+l.glyph.w<=l.text.x);
    }
    assert(labelLayout({0,0,240,40}).text.w>0);
    assert(labelLayout({0,0,28,30}).text.w==0);
    assert(fitLabel("short",30,1)=="short");
    assert(fitLabel("long label",30,1)=="lo...");
    assert(fitLabel("long label",6,1).empty());
    assert(fitLabel("a\xc3\xa4xyz",30,1)=="a...");
    // Intro preserves the original 0.78-second visibility window and enters
    // from opposite sides, without scaling the physical card frame.
    assert(SlimGameplay::introSeconds==.78);
    assert(!SlimGameplay::introTextVisible(.30) && SlimGameplay::introTextVisible(.31));
    assert(!SlimGameplay::introTextVisible(1.0));
    for(int w:{1280,1920,2340}) for(int h:{720,1080}) for(int pad:{0,96}) {
        const auto initial=SlimGameplay::introLayout(w,h,{100,pad,pad},0);
        const auto settled=SlimGameplay::introLayout(w,h,{100,pad,pad},1);
        assert(initial.title.x+initial.title.w<=0 && initial.area.x>=w);
        for(int percent:{50,100,200,400}) {
            const UiScale::Preferences prefs{percent,pad,pad};
            const auto card=SlimGameplay::introLayout(w,h,prefs,1);
            assert(card.title.x==settled.title.x && card.title.w==settled.title.w);
            assert(card.area.y==settled.area.y && card.area.h==settled.area.h);
            assert(card.title.x>=0 && card.area.x+card.area.w<=w && card.area.y+card.area.h<=h);
            for(int rows:{2,3}) for(int bottom:{h,h/2}) {
                const auto hud=SlimGameplay::hudLayout(w,h,prefs,rows,0,bottom);
                assert(hud.stats.x>=0 && hud.stats.y>=0 && hud.stats.w>0 && hud.stats.h>0);
                assert(hud.stats.x+hud.stats.w<=hud.air.x);
                assert(hud.stats.y+hud.stats.h<=hud.lives.y);
                assert(hud.lives.y+hud.lives.h<=bottom);
                const auto leaving=SlimGameplay::hudLayout(w,h,prefs,rows,1,bottom);
                assert(leaving.stats.x+leaving.stats.w<=0 && leaving.lives.x+leaving.lives.w<=0);
            }
        }
    }
}
