#include "TitleMenuLayout.h"
#include "BuildVersionDisplay.h"
#include "MenuScriptTemplate.h"
#include <cstdlib>
#include <iostream>
#include <utility>
static void require(bool ok) { if (!ok) std::abort(); }
int main() {
    require(BuildVersionDisplay::title("3.0.1","1797670800",true)=="Build 1797670800");
    require(BuildVersionDisplay::title("3.0.1","1797670800",false)=="v3.0.1");
    require(BuildVersionDisplay::title("","",true)=="Build dev");
    for (auto size : {std::pair<int,int>{667,375}, {1334,750}, {2400,1080}, {1920,1080}, {640,480}, {375,667}}) {
        for (float scale : {0.5f,1.0f,2.0f,4.0f}) {
            for (bool editor : {false,true}) {
                const auto classic=TitleMenuLayout::buildClassic(size.first,size.second,scale,editor,112,44,266,480);
                require(classic.count==(editor?3:2) && classic.quickLaunch.w==0);
                require(classic.logo.w>0 && classic.logo.h>0 && classic.logo.y+classic.logo.h<classic.buttons[0].y);
                for(int i=0;i<classic.count;++i) {
                    const auto r=classic.buttons[i];
                    require(r.w>0 && r.h==r.w && r.x>=0 && r.y>=0 && r.x+r.w<=size.first && r.y+r.h<=size.second);
                    if(i) require(classic.buttons[i-1].x+classic.buttons[i-1].w<r.x);
                    require(std::abs(r.y+r.h/2-classic.buttons[1].y-classic.buttons[1].h/2)<=1);
                }
                auto l=TitleMenuLayout::build(size.first,size.second,scale,editor,126,38,270,480,64,20,496);
                require(l.count==(editor?3:2));
                for(int i=0;i<l.count;++i) {
                    auto r=l.buttons[i];
                    require(r.w>0 && r.h==r.w && r.x>=0 && r.y>=0 && r.x+r.w<=size.first && r.y+r.h<=size.second);
                }
                const auto settings=l.buttons[0], play=l.buttons[1], edit=l.buttons[2];
                require(settings.x < size.first/4 && settings.y < size.second/4 && settings.y+settings.h<play.y);
                require(play.y+play.h<l.quickLaunch.y && l.quickLaunch.y+l.quickLaunch.h<l.footerY && l.footerY<size.second);
                require(l.quickLaunch.x>=0 && l.quickLaunch.x+l.quickLaunch.w<=size.first);
                require(std::abs(l.quickLaunch.x+l.quickLaunch.w/2-size.first/2)<=1);
                const auto logo=TitleMenuLayout::logoBounds(l,720,124,82);
                require(logo.w>0 && logo.h>0 && logo.x>=0 && logo.y>=0);
                require(logo.x+logo.w<=size.first && logo.y+logo.h<play.y);
                require(logo.x>settings.x+settings.w);
                require(std::abs(logo.x+logo.w/2-size.first/2)<=1);
                const auto full=MenuScript::fitImage({logo.x,logo.y,logo.w,logo.h},862,87);
                const auto lite=MenuScript::fitImage({logo.x,logo.y,logo.w,logo.h},862,148);
                require(full.w<=logo.w && full.h<=logo.h && lite.w<=logo.w && lite.h<=logo.h);
                require(full.h>0 && lite.h>full.h);
                if(editor) {
                    require(play.w==edit.w && play.y==edit.y && play.x+play.w<edit.x);
                    require(std::abs((play.x+edit.x+edit.w)/2-size.first/2)<=2);
                } else require(std::abs(play.x+play.w/2-size.first/2)<=1);
            }
        }
    }
    const auto script=MenuScript::view("image logo Main_logo 720 124 lite_logo\ncontrol play PLAY menu mainplay\n");
    const auto& logo=script.image("logo");
    require(logo.valid() && logo.sourceFor(false)=="Main_logo" && logo.sourceFor(true)=="lite_logo");
    require(script.controls.size()==1 && script.order.size()==1 && script.order.front()=="play");
    require(!MenuScript::interactive(MenuScript::ItemKind::Image));
    require(!MenuScript::interactive(MenuScript::ItemKind::Text));
    require(MenuScript::interactive(MenuScript::ItemKind::Button) && MenuScript::interactive(MenuScript::ItemKind::Slider));
    require(MenuScript::view("image local assets/UI/logo.png 100 30").image("local").valid());
    for(const auto* line:{"image bad Main_logo 0 30","image bad Main_logo 10x 30",
                         "image bad Main_logo 4097 30","image bad assets/../logo.png 1 1",
                         "image bad https://example.com/logo.png 1 1","image bad Main_logo 1 1 quit extra"})
        require(MenuScript::view(line).images.empty());
    const auto fitted=MenuScript::fitImage({10,20,100,100},200,100);
    require(fitted.x==10 && fitted.y==45 && fitted.w==100 && fitted.h==50);
    std::cout<<"Responsive title menu and image component tests passed\n";
}
