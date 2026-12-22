#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace TitleMenuLayout {
struct Rect { int x=0,y=0,w=0,h=0; };
struct Layout {
    float canvas=1, originX=0, originY=0, buttonScale=1;
    int count=2, footerY=0;
    std::array<Rect,3> buttons{};
    Rect quickLaunch;
    Rect logo;
};
inline Rect centered(float x,float y,float w,float h) {
    const int iw=std::max(1,int(std::lround(w))), ih=std::max(1,int(std::lround(h)));
    return {int(std::lround(x-iw*.5f)),int(std::lround(y-ih*.5f)),iw,ih};
}
// Reserve the centered header above Play/Edit, away from the corner Settings control.
inline Rect logoBounds(const Layout& layout,float width,float height,float centerY) {
    if(width<=0 || height<=0) return {};
    const float s=layout.canvas;
    const float cx=layout.originX+480*s;
    const float left=std::max(layout.originX+24*s,float(layout.buttons[0].x+layout.buttons[0].w)+12*s);
    const float right=layout.originX+936*s;
    const float top=layout.originY+12*s;
    const float bottom=layout.buttons[1].y-12*s;
    const float w=std::min(width*s,2*std::min(cx-left,right-cx));
    const float h=std::min(height*s,bottom-top);
    if(w<1 || h<1) return {};
    const float cy=std::clamp(layout.originY+centerY*s,top+h/2,bottom-h/2);
    return centered(cx,cy,w,h);
}
inline Layout buildClassic(int width,int height,float uiMultiplier,bool editor,
                    float buttonSize,float gap,float centerY,float centerX,int padding=0) {
    Layout out;
    width=std::max(1,width); height=std::max(1,height);
    const int inset=std::clamp(padding,0,std::min(width,height)/5);
    width-=2*inset; height-=2*inset;
    out.canvas=std::min(width/960.0f,height/540.0f);
    out.originX=inset+(width-960*out.canvas)*.5f;
    out.originY=inset+(height-540*out.canvas)*.5f;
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
inline Layout build(int width,int height,float uiMultiplier,bool editor,
                    float buttonSize,float gap,float centerY,float centerX,
                    float settingsSize=64,float settingsMargin=20,float footerY=496,
                    float quickWidth=260,float quickHeight=48,float quickY=430,int padding=0) {
    Layout out;
    width=std::max(1,width); height=std::max(1,height);
    const int inset=std::clamp(padding,0,std::min(width,height)/5);
    width-=2*inset; height-=2*inset;
    out.canvas=std::min(width/960.0f,height/540.0f);
    out.originX=inset+(width-960*out.canvas)*.5f;
    out.originY=inset+(height-540*out.canvas)*.5f;
    out.count=editor?3:2;
    buttonSize=std::clamp(buttonSize,32.f,160.f);gap=std::clamp(gap,8.f,80.f);
    const float cx=out.originX+std::clamp(centerX,320.f,640.f)*out.canvas;
    const float cy=out.originY+std::clamp(centerY,220.f,320.f)*out.canvas;
    const float group=(editor?2*buttonSize+gap:buttonSize);
    const float horizontalRoom=std::min(cx-out.originX,out.originX+960*out.canvas-cx)*2-48*out.canvas;
    const float maxHeight=190.f*out.canvas;
    out.buttonScale=std::max(.01f,std::min({std::clamp(uiMultiplier,.5f,4.f),horizontalRoom/(group*out.canvas),maxHeight/(buttonSize*out.canvas)}));
    const float size=buttonSize*out.canvas*out.buttonScale;
    const float spacing=gap*out.canvas*out.buttonScale;
    const float offset=editor?(size+spacing)*.5f:0;
    out.buttons[1]=centered(cx-offset,cy,size,size);
    if(editor)out.buttons[2]=centered(cx+offset,cy,size,size);
    const float cornerSize=std::clamp(settingsSize*out.buttonScale,24.f,110.f)*out.canvas;
    const float margin=std::clamp(settingsMargin,8.f,40.f)*out.canvas;
    out.buttons[0]=centered(inset+margin+cornerSize*.5f,inset+margin+cornerSize*.5f,cornerSize,cornerSize);
    out.footerY=int(std::lround(out.originY+std::clamp(footerY,460.f,516.f)*out.canvas));
    const float quickH=std::clamp(quickHeight*out.buttonScale,24.f,52.f)*out.canvas;
    const float quickW=std::clamp(quickWidth*out.buttonScale,130.f,450.f)*out.canvas;
    const float quickMin=cy+size*.5f+quickH*.5f+8*out.canvas;
    const float quickMax=std::max(quickMin,out.footerY-quickH*.5f-12*out.canvas);
    out.quickLaunch=centered(out.originX+480*out.canvas,
        std::clamp(out.originY+std::clamp(quickY,400.f,450.f)*out.canvas,quickMin,quickMax),quickW,quickH);
    return out;
}
}
