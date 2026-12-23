#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace TitleMenuLayout {
struct Rect { int x=0,y=0,w=0,h=0; };
// Title widgets are laid out in drawable output pixels. Map them back to
// the game target for compositing, then presentation applies the inverse.
struct Presentation {
    int width=1,height=1;
    float toCanvasX=1.f,toCanvasY=1.f;
    float screenScale=1.f;
    int padding(int logical) const {
        // Padding is authored at 1080p, just like the title. Do not let a
        // change in internal rendering resolution alter the output layout.
        return std::clamp(int(std::lround(std::max(0,logical)*screenScale)),
            0,std::min(width,height)/5);
    }
};
inline Presentation presentation(int canvasW,int canvasH,int outputW,int outputH) {
    canvasW=std::max(1,canvasW);canvasH=std::max(1,canvasH);
    outputW=outputW>0?outputW:canvasW;outputH=outputH>0?outputH:canvasH;
    return {outputW,outputH,static_cast<float>(canvasW)/outputW,static_cast<float>(canvasH)/outputH,
        std::min(outputW/1920.f,outputH/1080.f)};
}
struct Layout {
    float canvas=1, originX=0, originY=0, buttonScale=1, textScale=1;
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
    out.textScale=out.canvas*std::clamp(uiMultiplier,.5f,4.f);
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
    out.textScale=out.canvas*std::clamp(uiMultiplier,.5f,4.f);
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
// The button group may stop growing while the footer still has usable space.
// Preserve the user's scale separately and fit every text role to its own box.
struct FontSize { int base=1; float multiplier=1.f; };
struct TextSize { int w=0,h=0; };
struct FittedText {
    FontSize font{};
    TextSize size{};
    float units=0;
};
inline FontSize fontSize(float units) {
    units=std::clamp(units,.05f,64.f);
    // TextRenderer clamps the multiplier to 4. Split larger sizes between
    // the integer font scale and multiplier instead of silently saturating.
    const int base=std::max(1,int(std::ceil(units/4.f)));
    return {base,units/base};
}
template<class Measure>
inline FittedText fitText(float preferred,int width,int height,Measure measure) {
    if(width<=0 || height<=0)return {};
    float units=std::clamp(preferred,.05f,64.f);
    for(int i=0;i<8;++i) {
        const auto font=fontSize(units);
        const auto size=measure(font);
        if(size.w<=width && size.h<=height)return {font,size,units};
        // Actual font sizes are quantized and include a non-scaling outline.
        // Re-measure after shrinking instead of trusting a single ratio.
        const float ratio=std::min(width/float(std::max(1,size.w)),height/float(std::max(1,size.h)));
        const float next=std::max(.05f,units*std::min(.96f,ratio*.98f));
        if(next>=units)break;
        units=next;
    }
    return {};
}
inline Rect inset(Rect r,int padding) {
    padding=std::clamp(padding,0,std::max(0,(std::min(r.w,r.h)-1)/2));
    return {r.x+padding,r.y+padding,r.w-2*padding,r.h-2*padding};
}
inline int gap(const Layout& l) {return std::max(2,int(std::lround(6*l.canvas)));}
inline Rect footerBounds(const Layout& l,int width,int height,int padding,Rect obstruction={}) {
    const int margin=gap(l);
    const int left=std::min(width/2,padding+margin);
    const int bottom=std::min(height-padding,int(std::floor(l.originY+540*l.canvas)))-margin;
    int occupied=0;
    for(int i=0;i<l.count;++i)occupied=std::max(occupied,l.buttons[i].y+l.buttons[i].h);
    if(l.quickLaunch.h>0)occupied=std::max(occupied,l.quickLaunch.y+l.quickLaunch.h);
    // Keep room for the original footer position, but allow larger text to
    // grow upwards into otherwise unused space above it.
    const int top=std::max(occupied+2*margin,l.footerY-int(std::lround(30*l.canvas)));
    int right=width-left;
    if(obstruction.w>0 && obstruction.y<bottom && obstruction.y+obstruction.h>top)
        right=std::min(right,obstruction.x-margin);
    return {left,top,std::max(0,right-left),std::max(0,bottom-top)};
}
struct FooterText {
    FittedText fitted;
    Rect version{},copyright{};
    bool stacked=false;
};
template<class MeasureVersion,class MeasureCopyright>
inline FooterText fitFooter(Rect area,float preferred,int spacing,MeasureVersion version,MeasureCopyright copyright) {
    spacing=std::max(1,spacing);
    const auto horizontal=fitText(preferred,area.w,area.h,[&](FontSize font) {
        const auto a=version(font),b=copyright(font);
        return TextSize{a.w+b.w+spacing,std::max(a.h,b.h)};
    });
    const auto vertical=horizontal.units>=preferred ? FittedText{} : fitText(preferred,area.w,area.h,[&](FontSize font) {
        const auto a=version(font),b=copyright(font);
        return TextSize{std::max(a.w,b.w),a.h+b.h+spacing};
    });
    FooterText out;
    // Keep the traditional opposite-corner labels unless two lines permit
    // a materially larger font (e.g. a narrow screen or a long nightly ID).
    out.stacked=vertical.units>horizontal.units*1.12f;
    out.fitted=out.stacked?vertical:horizontal;
    if(out.fitted.units<=0)return out;
    const auto a=version(out.fitted.font),b=copyright(out.fitted.font);
    const int bottom=area.y+area.h;
    const int row=std::max(a.h,b.h);
    out.version={area.x,(out.stacked?bottom-b.h-spacing-a.h:bottom-row),a.w,a.h};
    out.copyright={area.x+area.w-b.w,(out.stacked?bottom-b.h:bottom-row),b.w,b.h};
    return out;
}
}
