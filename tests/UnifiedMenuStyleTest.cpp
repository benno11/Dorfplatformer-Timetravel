#include "UnifiedMenuStyle.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
int MeasureTextWidth(int scale,const std::string& value) {
    return scale*6*static_cast<int>(value.size());
}
int main() {
    using namespace UnifiedMenu;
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
    const auto normal=buttonTint(ButtonShape::Row,false,false,false);
    const auto focus=buttonTint(ButtonShape::Row,true,false,false);
    const auto disabled=buttonTint(ButtonShape::Row,true,false,true);
    assert(normal.r==normal.g&&normal.g==normal.b&&focus.r>normal.r&&disabled.r<normal.r);
    const auto play=buttonInk(Icon::Play,ButtonShape::Title);
    const auto quit=buttonInk(Icon::Close,ButtonShape::Title);
    assert(play.g>play.r&&play.g>play.b&&quit.r>quit.g&&quit.r>quit.b);
    assert(buttonInk(Icon::Settings,ButtonShape::Title).r<100);
    assert(buttonInk(Icon::Settings,ButtonShape::Row).r>220);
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
}
