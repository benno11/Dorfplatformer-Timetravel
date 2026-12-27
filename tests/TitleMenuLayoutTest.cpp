#include "TitleMenuLayout.h"
#include "BuildVersionDisplay.h"
#include "MenuScriptTemplate.h"
#include <cstdlib>
#include <iostream>
#include <utility>
#define require(ok) do { if (!(ok)) { std::cerr << "Title layout assertion failed at line " << __LINE__ << "\n"; std::abort(); } } while (false)
int main() {
    require(BuildVersionDisplay::title("3.0.1","1797670800",true)=="Build 1797670800");
    require(BuildVersionDisplay::title("3.0.1","1797670800",false)=="v3.0.1");
    require(BuildVersionDisplay::title("","",true)=="Build dev");
    for (auto size : {std::pair<int,int>{667,375}, {1334,750}, {2400,1080}, {1920,1080}, {640,480}, {375,667}}) {
        for (float scale : {0.5f,1.0f,2.0f,4.0f}) {
            for (bool editor : {false,true}) {
                auto l=TitleMenuLayout::build(size.first,size.second,scale,editor,126,38,270,480,496);
                require(l.count==(editor?3:2));
                for(int i=0;i<l.count;++i) {
                    auto r=l.buttons[i];
                    require(r.w>0 && r.h==r.w && r.x>=0 && r.y>=0 && r.x+r.w<=size.first && r.y+r.h<=size.second);
                }
                const auto settings=l.buttons[0], play=l.buttons[1], edit=l.buttons[2];
                require(settings.x+settings.w<play.x && settings.w<play.w);
                require(std::abs((settings.y+settings.h/2)-(play.y+play.h/2))<=1);
                require(std::abs(settings.w-play.w*.85f)<=1.5f);
                require(play.y+play.h<l.quickLaunch.y && l.quickLaunch.y+l.quickLaunch.h<l.footerY && l.footerY<size.second);
                require(l.quickLaunch.x>=0 && l.quickLaunch.x+l.quickLaunch.w<=size.first);
                require(std::abs(l.quickLaunch.x+l.quickLaunch.w/2-size.first/2)<=1);
                const auto logo=TitleMenuLayout::logoBounds(l,820,124,82);
                require(logo.w>0 && logo.h>0 && logo.x>=0 && logo.y>=0);
                require(logo.x+logo.w<=size.first && logo.y+logo.h<play.y);
                require(std::abs(logo.x+logo.w/2-size.first/2)<=1);
                require(std::abs(play.x+play.w/2-size.first/2)<=1);
                if(editor) {
                    require(edit.w<play.w && play.x+play.w<edit.x);
                    require(std::abs((edit.y+edit.h/2)-(play.y+play.h/2))<=1);
                    require(std::abs(edit.w-play.w*.85f)<=1.5f);
                    require(std::abs((play.x-settings.x-settings.w)-(edit.x-play.x-play.w))<=2);
                }
            }
        }
    }
    for(auto window:{std::pair<int,int>{375,667},{667,375},{1920,1080},{3840,2160}}) {
        for(float scale:{.5f,1.f,4.f}) {
            const auto lite=TitleMenuLayout::build(window.first,window.second,scale,false,126,38,270,480,496,260,48,521,0,false);
            require(lite.count==2 && lite.quickLaunch.w==0 && lite.quickLaunch.h==0);
            const auto settings=lite.buttons[0],play=lite.buttons[1];
            require(settings.x+settings.w<play.x && settings.x>=0 && play.x+play.w<=window.first);
            require(std::abs(settings.x+play.x+play.w-window.first)<=2);
            const auto logo=TitleMenuLayout::logoBounds(lite,820,124,82);
            const auto rows=TitleMenuLayout::liteLogoRows(logo);
            require(rows[0].h>0 && rows[1].h>0 && rows[0].y+rows[0].h==rows[1].y);
            require(rows[1].y+rows[1].h<play.y);
        }
    }
    // Actual font sizes can exceed four renderer multiplier units, and every
    // label is measured at its final scale (with non-linear outline/rounding).
    using namespace TitleMenuLayout;
    const auto metrics=[](int chars,FontSize font) {
        const float units=font.base*font.multiplier;
        require(font.multiplier>=.05f && font.multiplier<=4.f);
        return TextSize{int(std::ceil(chars*4.8f*units))+2,int(std::ceil(9.f*units))+2};
    };
    // The title is live text: both edition labels fit the reserved header.
    for(const auto& window : {std::pair<int,int>{375,667},{667,375},{1920,1080},{3840,2160}}) {
        for(float ui : {.5f,1.f,4.f}) {
            const auto layout=build(window.first,window.second,ui,true,126,38,270,480);
            const auto header=inset(logoBounds(layout,820,124,82),gap(layout));
            for(int chars : {25,30}) {
                const auto title=fitText(9.f*layout.textScale,header.w,header.h,
                    [&](FontSize font){return metrics(chars,font);});
                require(title.units>0 && title.size.w<=header.w && title.size.h<=header.h);
            }
        }
    }
    const auto oversized=fitText(8.f,1000,1000,[&](FontSize font){return metrics(4,font);});
    require(oversized.units==8.f && oversized.font.base*oversized.font.multiplier==8.f);
    const auto version=[&](FontSize font){return metrics(16,font);}; // nightly build ID
    const auto copyright=[&](FontSize font){return metrics(34,font);};
    for(auto screen:{std::pair<int,int>{667,375},{375,667},{1280,720},{1920,1080},{2400,1080}}) {
        for(int requestedPad:{0,32,192}) {
            const int w=screen.first,h=screen.second,pad=std::min(requestedPad,std::min(w,h)/5);
            float last=0;
            for(float scale:{.5f,1.f,1.5f,2.f,3.f,4.f}) {
                const auto l=build(w,h,scale,true,126,38,270,480,496,260,48,521,pad);
                require(std::abs(l.textScale-l.canvas*scale)<.001f);
                const auto slot=footerBounds(l,w,h,pad);
                require(slot.w>0 && slot.h>0 && slot.x>=pad && slot.y>=pad);
                require(slot.x+slot.w<=w-pad && slot.y+slot.h<=h-pad);
                for(int i=0;i<l.count;++i)require(l.buttons[i].y+l.buttons[i].h<slot.y);
                if(l.quickLaunch.h)require(l.quickLaunch.y+l.quickLaunch.h<slot.y);
                const auto footer=fitFooter(slot,1.5f*l.textScale,2*gap(l),version,copyright);
                require(footer.fitted.units>0 && footer.fitted.units<=1.5f*l.textScale+.001f);
                const auto contains=[&](Rect r){return r.x>=slot.x && r.y>=slot.y &&
                    r.x+r.w<=slot.x+slot.w && r.y+r.h<=slot.y+slot.h;};
                require(contains(footer.version) && contains(footer.copyright));
                require(footer.stacked?footer.version.y+footer.version.h<=footer.copyright.y:
                    footer.version.x+footer.version.w<=footer.copyright.x);
                // The footer scales independently, even after the buttons
                // have reached their maximum size.
                require(footer.fitted.units>=last*.90f);
                last=footer.fitted.units;
                const Rect android{w-pad-60,h-pad-60,48,48};
                const auto androidSlot=footerBounds(l,w,h,pad,android);
                if(android.y<androidSlot.y+androidSlot.h && android.y+android.h>androidSlot.y)
                    require(androidSlot.x+androidSlot.w<=android.x);
                for(int i=0;i<l.count;++i) {
                    const auto b=l.buttons[i];
                    const auto label=fitText(2.f*l.textScale,b.w*8/10,b.h*28/100,
                        [&](FontSize font){return metrics(i==0?8:i==2?6:4,font);});
                    if(b.w>=20 && b.h>=20)require(label.units>0);
                    if(label.units>0)require(label.size.w<=b.w*8/10 && label.size.h<=b.h*28/100);
                }
            }
        }
    }
    // The title calculates sizes in drawable pixels, not in the game's
    // fixed 1080p target. Resizing or moving to a HiDPI monitor must update
    // the font size without applying the final presentation scale twice.
    const auto titleAt=[](Presentation output,float ui=1.f) {
        return build(output.width,output.height,ui,true,126,38,270,480,496,
            260,48,521,output.padding(48));
    };
    const auto small=presentation(1920,1080,960,540);
    const auto large=presentation(1920,1080,1920,1080);
    const auto retina=presentation(1920,1080,3840,2160);
    require(small.padding(48)==24 && large.padding(48)==48 && retina.padding(48)==96);
    require(std::abs(titleAt(large).textScale/titleAt(small).textScale-2.f)<.001f);
    require(std::abs(titleAt(retina).textScale/titleAt(large).textScale-2.f)<.001f);
    require(std::abs(titleAt(large,2).textScale/titleAt(large).textScale-2.f)<.001f);
    for(auto window:{std::pair<int,int>{960,540},{1280,1024},{375,667},{3840,2160},{3440,1440}}) {
        const auto output=presentation(1920,1080,window.first,window.second);
        const auto layout=titleAt(output);
        // Pending text overlays and button artwork are transformed once
        // into the game target, then once out; the transforms cancel.
        require(std::abs(output.toCanvasX*output.width/1920.f-1.f)<.0001f);
        require(std::abs(output.toCanvasY*output.height/1080.f-1.f)<.0001f);
        const auto button=layout.buttons[1];
        require(button.w==button.h);
        const auto label=fitText(2.f*layout.textScale,button.w,button.h/3,
            [&](FontSize font){return metrics(4,font);});
        require(label.units>0);
        const float renderedW=label.size.w*output.toCanvasX*output.width/1920.f;
        const float renderedH=label.size.h*output.toCanvasY*output.height/1080.f;
        require(std::abs(renderedW-label.size.w)<.001f && std::abs(renderedH-label.size.h)<.001f);
        // Changing internal resolution at the same window size must not
        // change title typography or edge/menu padding.
        const auto alternate=presentation(960,540,window.first,window.second);
        require(output.padding(48)==alternate.padding(48));
        require(titleAt(output).textScale==titleAt(alternate).textScale);
    }
    const auto fallback=presentation(1920,1080,0,0);
    require(fallback.width==1920 && fallback.height==1080 && fallback.toCanvasX==1 && fallback.toCanvasY==1);
    const auto script=MenuScript::view("image logo example_full 720 124 example_lite\ncontrol play PLAY menu mainplay\n");
    const auto& logo=script.image("logo");
    require(logo.valid() && logo.sourceFor(false)=="example_full" && logo.sourceFor(true)=="example_lite");
    require(script.controls.size()==1 && script.order.size()==1 && script.order.front()=="play");
    require(!MenuScript::interactive(MenuScript::ItemKind::Image));
    require(!MenuScript::interactive(MenuScript::ItemKind::Text));
    require(MenuScript::interactive(MenuScript::ItemKind::Button) && MenuScript::interactive(MenuScript::ItemKind::Slider));
    require(MenuScript::view("image local assets/UI/logo.png 100 30").image("local").valid());
    for(const auto* line:{"image bad example_full 0 30","image bad example_full 10x 30",
                         "image bad example_full 4097 30","image bad assets/../logo.png 1 1",
                         "image bad https://example.com/logo.png 1 1","image bad example_full 1 1 quit extra"})
        require(MenuScript::view(line).images.empty());
    const auto fitted=MenuScript::fitImage({10,20,100,100},200,100);
    require(fitted.x==10 && fitted.y==45 && fitted.w==100 && fitted.h==50);
    std::cout<<"Responsive title menu and image component tests passed\n";
}
