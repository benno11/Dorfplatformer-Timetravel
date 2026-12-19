#include "TitleMenuLayout.h"
#include <cstdlib>
#include <iostream>
#include <utility>
static void require(bool ok) { if (!ok) std::abort(); }
int main() {
    for (auto size : {std::pair<int,int>{667,375}, {1334,750}, {2400,1080}, {1920,1080}, {640,480}, {375,667}}) {
        for (float scale : {0.5f,1.0f,2.0f,4.0f}) {
            for (bool editor : {false,true}) {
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
                if(editor) {
                    require(play.w==edit.w && play.y==edit.y && play.x+play.w<edit.x);
                    require(std::abs((play.x+edit.x+edit.w)/2-size.first/2)<=2);
                } else require(std::abs(play.x+play.w/2-size.first/2)<=1);
            }
        }
    }
    std::cout<<"Responsive title menu tests passed\n";
}
