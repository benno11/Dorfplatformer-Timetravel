#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace TitleMenuLayout {
struct Rect { int x=0,y=0,w=0,h=0; };
struct Layout {
    float canvas=1, originX=0, originY=0, buttonScale=1;
    int count=2, footerY=0;
    std::array<Rect,3> buttons{};
    Rect logo;
};
inline Rect centered(float x,float y,float w,float h) {
    const int iw=std::max(1,int(std::lround(w))), ih=std::max(1,int(std::lround(h)));
    return {int(std::lround(x-iw*.5f)),int(std::lround(y-ih*.5f)),iw,ih};
}
inline Layout build(int width,int height,float uiMultiplier,bool editor,
                    float buttonSize,float gap,float centerY,float centerX) {
    Layout out;
    width=std::max(1,width); height=std::max(1,height);
    out.canvas=std::min(width/960.0f,height/540.0f);
    out.originX=(width-960*out.canvas)*.5f;
    out.originY=(height-540*out.canvas)*.5f;
    out.count=editor?3:2;
    buttonSize=std::max(1.0f,buttonSize);gap=std::max(8.0f,gap);
    constexpr float sideRatio=.85f;
    const float cx=out.originX+std::clamp(centerX,240.f,720.f)*out.canvas;
    const float cy=out.originY+std::clamp(centerY,220.f,320.f)*out.canvas;
    const float group=(editor?1+2*sideRatio:2)*buttonSize+(out.count-1)*gap;
    const float horizontalRoom=std::min(cx-out.originX,out.originX+960*out.canvas-cx)*2-48*out.canvas;
    const float maxHeight=std::min(205.f*out.canvas,2*(cy-(out.originY+145*out.canvas)));
    out.buttonScale=std::max(.01f,std::min({std::clamp(uiMultiplier,.5f,4.f),horizontalRoom/(group*out.canvas),maxHeight/(buttonSize*out.canvas)}));
    const float play=buttonSize*out.canvas*out.buttonScale;
    const float side=editor?play*sideRatio:play;
    const float spacing=gap*out.canvas*out.buttonScale;
    const float total=(editor?play+2*side:2*play)+(out.count-1)*spacing;
    float left=cx-total*.5f;
    for(int i=0;i<out.count;++i) {
        const float size=(editor&&i!=1)?side:play;
        out.buttons[i]=centered(left+size*.5f,cy,size,size);
        left+=size+spacing;
    }
    const float logoScale=std::min({out.buttonScale, 864.f/640.f, 106.f/66.f});
    out.logo=centered(out.originX+480*out.canvas,out.originY+75*out.canvas,640*out.canvas*logoScale,66*out.canvas*logoScale);
    out.footerY=int(std::lround(out.originY+496*out.canvas));
    return out;
}
}
