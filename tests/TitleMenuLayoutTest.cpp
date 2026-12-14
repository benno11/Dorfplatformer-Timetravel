#include "TitleMenuLayout.h"
#include <cstdlib>
#include <iostream>
static void require(bool ok) { if (!ok) std::abort(); }
int main() {
    for (auto size : {std::pair<int,int>{667,375}, {1334,750}, {2400,1080}, {1920,1080}, {640,480}, {375,667}}) {
        for (float scale : {0.5f,1.0f,2.0f,4.0f}) {
            for (bool editor : {false,true}) {
                auto l=TitleMenuLayout::build(size.first,size.second,scale,editor,112,44,266,480);
                require(l.count==(editor?3:2));
                for(int i=0;i<l.count;++i) {
                    auto r=l.buttons[i];
                    require(r.w>0 && r.h==r.w && r.x>=0 && r.y>=0 && r.x+r.w<=size.first && r.y+r.h<=size.second);
                    if(i) require(l.buttons[i-1].x+l.buttons[i-1].w<r.x);
                }
                require(l.logo.x>=0 && l.logo.y>=0 && l.logo.x+l.logo.w<=size.first);
                require(l.logo.y+l.logo.h<l.buttons[1].y);
                require(l.buttons[1].y+l.buttons[1].h<l.footerY);
                require(l.footerY<size.second);
                if(editor) {
                    require(l.buttons[0].w==l.buttons[2].w && l.buttons[0].w<l.buttons[1].w);
                    require(std::abs(l.buttons[1].x+l.buttons[1].w/2-size.first/2)<=1);
                } else require(l.buttons[0].w==l.buttons[1].w);
            }
        }
    }
    auto small=TitleMenuLayout::build(667,375,4,true,112,44,266,480);
    auto large=TitleMenuLayout::build(1334,750,4,true,112,44,266,480);
    require(std::abs(large.buttons[1].w-2*small.buttons[1].w)<=2);
    std::cout<<"Responsive title menu tests passed\n";
}
