#pragma once

#include <SDL3/SDL_rect.h>
#include "MenuFocus.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <string>
#include <cctype>

namespace SlimMenuLayout {
enum class Align { Start, Center, End };

inline bool parseSnap(std::string first, std::string second, Align& horizontal, Align& vertical) {
    for (char& c : first) c = (char)std::tolower((unsigned char)c);
    for (char& c : second) c = (char)std::tolower((unsigned char)c);
    auto axis = [](const std::string& token, bool x, Align& result) {
        if (token == "center" || token == "middle") result = Align::Center;
        else if (token == "start" || token == (x ? "left" : "top")) result = Align::Start;
        else if (token == "end" || token == (x ? "right" : "bottom")) result = Align::End;
        else return false;
        return true;
    };
    Align x, y;
    if (!(axis(first, true, x) && axis(second, false, y)) &&
        !(axis(second, true, x) && axis(first, false, y))) return false;
    horizontal = x; vertical = y;
    return true;
}

inline int offset(int space, Align align) {
    return align == Align::Start ? 0 : (align == Align::End ? space : space / 2);
}

struct Item {
    int width = 0;
    int height = 0;
    Align horizontal = Align::Center;
    Align vertical = Align::Center;
    bool docked = false;
    int footerRow = 0; // 1..3: fixed footer; 4: full-width top tab strip
};

using ScrollPositions = std::array<float,3>;

struct Layout {
    float scale = 1.0f;
    SDL_Rect panel{}, body{}, window{}; // window is in physical canvas coordinates.
    std::array<SDL_Rect, 3> columns{}, tracks{};
    std::array<int,3> columnLimits{}, columnContentHeights{};
    std::vector<SDL_Rect> items;
    std::vector<bool> fixed;
    std::vector<int> scrollLimits, itemColumns;
    std::vector<SDL_Rect> clips;
    int contentHeight = 0;
    int maxScroll = 0;
};

inline Layout build(int screenW, int screenH, float scale, Align horizontal, Align vertical,
                    const std::vector<Item>& items, int cutTop = 0, int cutBottom = 0, int panelWidth = 0, int panelHeight = 0, bool twoColumns = false, int edgePadding = 0, int menuPadding = 0, bool independentSides = false) {
    Layout result;
    result.scale = std::isfinite(scale) ? std::clamp(scale, 0.25f, 4.0f) : 1.0f;
    const int edge = std::clamp(edgePadding,0,std::max(0,std::min(screenW,screenH)/5));
    const int marginX=std::min(16+edge,std::max(0,(screenW-1)/2));
    const int marginY=std::min(12+edge,std::max(0,(screenH-1)/2));
    const int safeW=std::max(1,screenW-2*marginX), safeH=std::max(1,screenH-2*marginY);
    const int availableW = std::max(1, panelWidth>0?std::min(safeW,panelWidth):safeW);
    const int availableH = std::max(1, panelHeight>0?std::min(safeH,panelHeight):safeH);
    // A scrollable body and header must remain usable at the largest preference.
    menuPadding=std::max(0,menuPadding);
    result.scale=std::max(.01f,std::min({result.scale,availableW/((independentSides?520.f:280.f)+2*menuPadding),
        availableH/(250.f+2*menuPadding)}));
    const float s=result.scale;
    const int physicalW=availableW, physicalH=availableH;
    // The window occupies the same physical rectangle at every UI scale.
    result.window={marginX+offset(safeW-physicalW,horizontal),marginY+offset(safeH-physicalH,vertical),physicalW,physicalH};
    result.panel = {
        (int)std::ceil(result.window.x/s),
        (int)std::ceil(result.window.y/s),
        std::max(1, (int)std::floor((result.window.x+physicalW)/s)-(int)std::ceil(result.window.x/s)),
        std::max(1, (int)std::floor((result.window.y+physicalH)/s)-(int)std::ceil(result.window.y/s))
    };
    const int leftPad = std::min(20+menuPadding, (result.panel.w - 1) / 2);
    const int rightPad = std::min(32+menuPadding, result.panel.w - leftPad - 1);
    const int topPad = std::min(94+menuPadding, result.panel.h - 1);
    const int bottomPad = std::min(20+menuPadding, result.panel.h - topPad - 1);
    result.body = {result.panel.x + leftPad, result.panel.y + topPad,
                   result.panel.w - leftPad - rightPad, result.panel.h - topPad - bottomPad};
    constexpr int gap = 12;
    const SDL_Rect originalBody = result.body;
    std::array<int,4> footerCounts{}, footerUsed{};
    for (const auto& item : items) if (item.footerRow >= 1 && item.footerRow <= 4) ++footerCounts[item.footerRow-1];
    const bool footer = originalBody.h>=7 && originalBody.h*s>=100.f && std::any_of(footerCounts.begin(), footerCounts.begin()+3, [](int count){return count>0;});
    const bool tabs = originalBody.h>=80 && originalBody.h*s>=60.f && footerCounts[3]>0;
    const auto fixedStrip=[&](const Item& item){return item.footerRow==4?tabs:footer;};
    const int footerGap = std::min(8,std::max(0,(originalBody.h-4)/8));
    const int footerHeight = footer ? std::min(54,std::max(1,(originalBody.h*45/100-3*footerGap)/3)) : 0;
    const int footerTop = originalBody.y + originalBody.h - (footer ? 3*footerHeight+2*footerGap : 0);
    SDL_Rect contentBody = originalBody;
    if (footer) contentBody.h = std::max(1,footerTop-originalBody.y-footerGap);
    const int tabHeight=tabs?std::min(48,std::max(20,contentBody.h/4)):0;
    if(tabs) {const int reserve=tabHeight+footerGap;contentBody.y+=reserve;contentBody.h=std::max(1,contentBody.h-reserve);}
    // Horizontal snap zones share screen space, but never reserve vertical
    // space in another column. A center-only menu retains its full width.
    std::array<int, 9> dockHeights{}, dockWidths{}, dockCounts{};
    auto anchor = [](const Item& item) { return (int)item.vertical * 3 + (int)item.horizontal; };
    const bool hasSideZones=std::any_of(items.begin(),items.end(),[&](const Item& i){return !i.footerRow && i.horizontal!=Align::Center && (i.docked||independentSides);});
    for (const auto& item : items) if (item.docked && !item.footerRow) {
        const int group = anchor(item);
        dockHeights[group] += std::max(1, item.height) + (dockCounts[group]++ ? gap : 0);
        dockWidths[group] = std::max(dockWidths[group], std::max(1, item.width));

    }
    std::array<SDL_Rect, 3> zones;
    for (int column = 0; column < 3; ++column) {
        zones[column] = contentBody;
        if(twoColumns) {
            // Quick-launch sheets split the body in two; the center zone remains
            // full-width for generic scroll tracking and shared controls.
            const int halfGap=std::min(6,std::max(0,(contentBody.w-2)/2));
            if(column==0)zones[column].w=std::max(1,contentBody.w/2-halfGap);
            else if(column==2){
                zones[column].x+=contentBody.w/2+halfGap;
                zones[column].w=std::max(1,contentBody.w-contentBody.w/2-halfGap);
            }
        } else if (hasSideZones) {
            const bool left=std::any_of(items.begin(),items.end(),[](const Item& item){return !item.footerRow && item.horizontal==Align::Start;});
            const bool right=std::any_of(items.begin(),items.end(),[](const Item& item){return !item.footerRow && item.horizontal==Align::End;});
            const int leftWidth=left?originalBody.w/3:0;
            const int rightWidth=right?originalBody.w-originalBody.w*2/3:0;
            const int edges[]={0,leftWidth,originalBody.w-rightWidth,originalBody.w};
            zones[column].x += edges[column];
            zones[column].w = std::max(1,edges[column+1]-edges[column]);
        }
        auto viewport = zones[column];
        const int top = std::min(dockHeights[column] + (dockCounts[column] ? gap : 0), viewport.h - 1);
        const int bottom = std::min(dockHeights[6 + column] + (dockCounts[6 + column] ? gap : 0), viewport.h - top - 1);
        viewport.y += top; viewport.h -= top + bottom;
        const int trimTop = std::clamp(cutTop, 0, viewport.h - 1);
        const int trimBottom = std::clamp(cutBottom, 0, viewport.h - trimTop - 1);
        viewport.y += trimTop; viewport.h -= trimTop + trimBottom;
        result.columns[column] = viewport;
    }
    result.body = result.columns[(int)Align::Center];
    std::array<std::array<int, 3>, 3> heights{}, counts{}, y{};
    auto& contentHeights=result.columnContentHeights;
    auto& scrollLimits=result.columnLimits;
    for (const auto& item : items) if ((!item.docked && !item.footerRow) || (!fixedStrip(item) && item.footerRow)) {
        const int column = (int)item.horizontal, group = (int)item.vertical;
        heights[column][group] += std::max(1, item.height) + (counts[column][group]++ ? gap : 0);
    }
    for (int column = 0; column < 3; ++column) {
        int total = 0, groups = 0;
        for (int group = 0; group < 3; ++group) if (counts[column][group]) {
            total += heights[column][group]; ++groups;
        }
        total += std::max(0, groups - 1) * gap;
        contentHeights[column] = std::max(total, result.columns[column].h);
        scrollLimits[column] = std::max(0, total - result.columns[column].h);
        result.maxScroll = std::max(result.maxScroll, scrollLimits[column]);
        const int centerMin = counts[column][0] ? heights[column][0] + gap : 0;
        const int centerMax = contentHeights[column] - heights[column][1] -
            (counts[column][2] ? heights[column][2] + gap : 0);
        y[column] = {0, std::clamp((contentHeights[column] - heights[column][1]) / 2,
            centerMin, std::max(centerMin, centerMax)), contentHeights[column] - heights[column][2]};
    }
    // Reserve a small gutter only in columns that overflow. Controls are
    // clipped to the remaining area, so a scrollbar never steals their clicks.
    for(int col=0;col<3;++col) if(scrollLimits[col]>0) {
        auto& view=result.columns[col];
        const int gutter=std::min(10,std::max(0,view.w-1));
        result.tracks[col]={view.x+view.w-gutter,view.y,gutter,view.h};
        view.w-=gutter;
    }
    result.body=result.columns[(int)Align::Center];
    result.contentHeight = result.body.h + result.columnLimits[(int)Align::Center];
    std::array<int, 9> used{};
    for (const auto& item : items) {
        const int column = (int)item.horizontal;
        const bool fixed = item.footerRow ? fixedStrip(item) : item.docked;
        result.fixed.push_back(fixed);
        result.itemColumns.push_back(column);
        result.scrollLimits.push_back(fixed ? 0 : scrollLimits[column]);
        if (fixed && item.footerRow >= 1 && item.footerRow <= 4) {
            const int row = item.footerRow-1, n = footerCounts[row], k = footerUsed[row]++;
            const int space = std::min(12,std::max(0,(originalBody.w-n)/std::max(1,n-1)));
            const int available = std::max(1,originalBody.w-(n-1)*space);
            const int x0 = originalBody.x + k*available/n + k*space;
            const int x1 = originalBody.x + (k+1)*available/n + k*space;
            const SDL_Rect rect{x0,row==3?originalBody.y:footerTop+row*(footerHeight+footerGap),std::max(1,x1-x0),row==3?tabHeight:footerHeight};
            result.items.push_back(rect);
            result.clips.push_back(rect);
            continue;
        }
        if (fixed) {
            const int group = anchor(item);
            const auto& zone = zones[column];
            const int groupWidth = std::clamp(dockWidths[group], 1, zone.w);
            const int groupHeight = std::max(1, dockHeights[group]);
            const int width = std::clamp(item.width, 1, groupWidth);
            const int height = std::max(1, item.height);
            const int groupX = zone.x + offset(zone.w - groupWidth, item.horizontal);
            const int groupY = zone.y + offset(zone.h - groupHeight, item.vertical);
            result.items.push_back({groupX + offset(groupWidth - width, item.horizontal),
                groupY + used[group], width, height});
            // Middle controls obey only their own column's header/footer cuts.
            const auto& bounds = item.vertical == Align::Center ? result.columns[column] : zone;
            const int clipX = std::max(bounds.x, groupX - gap / 2);
            const int clipY = std::max(bounds.y, groupY - gap / 2);
            result.clips.push_back({clipX, clipY,
                std::max(0, std::min(bounds.x + bounds.w, groupX + groupWidth + gap / 2) - clipX),
                std::max(0, std::min(bounds.y + bounds.h, groupY + groupHeight + gap / 2) - clipY)});
            used[group] += height + gap;
            continue;
        }
        const auto& viewport = result.columns[column];
        result.clips.push_back(viewport);
        const int group = (int)item.vertical;
        const int width = std::clamp(item.width, 1, viewport.w);
        const int height = std::max(1, item.height);
        result.items.push_back({viewport.x + offset(viewport.w - width, item.horizontal),
            viewport.y + y[column][group], width, height});
        y[column][group] += height + gap;
    }
    return result;
}

inline Layout translated(Layout layout,int dy) {
    layout.panel.y+=dy;layout.body.y+=dy;
    layout.window.y+=int(std::lround(dy*layout.scale));
    for(auto& track:layout.tracks)track.y+=dy;
    for(auto& column:layout.columns)column.y+=dy;
    for(auto& item:layout.items)item.y+=dy;
    for(auto& clip:layout.clips)clip.y+=dy;
    return layout;
}

inline SDL_Rect scrolled(const SDL_Rect& rect, float scroll) {
    SDL_Rect result = rect;
    result.y -= (int)std::lround(scroll);
    return result;
}

inline bool contains(const SDL_Rect& rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

inline SDL_Rect itemRect(const Layout& layout, size_t item, float scroll) {
    return scrolled(layout.items[item], layout.fixed[item] ? 0.0f :
        std::clamp(scroll, 0.0f, (float)layout.scrollLimits[item]));
}

inline bool hit(const Layout& layout, size_t item, float x, float y, float scroll) {
    return item < layout.items.size() && contains(layout.clips[item], x, y) &&
           contains(itemRect(layout, item, scroll), x, y);
}

inline float reveal(const Layout& layout, size_t item, float scroll) {
    if (item >= layout.items.size()) return std::clamp(scroll, 0.0f, (float)layout.maxScroll);
    if (layout.fixed[item]) return std::clamp(scroll, 0.0f, (float)layout.maxScroll);
    const auto& rect = layout.items[item];
    const auto& viewport = layout.clips[item];
    const float effective = std::clamp(scroll, 0.0f, (float)layout.scrollLimits[item]);
    float next = effective;
    if (rect.h >= viewport.h || rect.y - next < viewport.y) next = (float)(rect.y - viewport.y);
    else if (rect.y + rect.h - next > viewport.y + viewport.h)
        next = (float)(rect.y + rect.h - viewport.y - viewport.h);
    return next == effective ? std::clamp(scroll, 0.0f, (float)layout.maxScroll) :
        std::clamp(next, 0.0f, (float)layout.scrollLimits[item]);
}
inline ScrollPositions clamped(const Layout& l, ScrollPositions scroll) {
    for(int i=0;i<3;++i)scroll[i]=std::clamp(scroll[i],0.f,float(l.columnLimits[i]));
    return scroll;
}
inline SDL_Rect itemRect(const Layout& l,size_t item,const ScrollPositions& scroll) {
    return itemRect(l,item,scroll[l.itemColumns[item]]);
}
inline bool hit(const Layout& l,size_t item,float x,float y,const ScrollPositions& scroll) {
    return item<l.items.size() && hit(l,item,x,y,scroll[l.itemColumns[item]]);
}
inline ScrollPositions reveal(const Layout& l,size_t item,ScrollPositions scroll) {
    scroll=clamped(l,scroll);
    if(item<l.items.size()&&!l.fixed[item]) {
        const int col=l.itemColumns[item];
        scroll[col]=reveal(l,item,scroll[col]);
    }
    return clamped(l,scroll);
}
// Button indices map to all layout items (including noninteractive labels).
inline int moveFocus(const Layout& layout,const std::vector<size_t>& items,SDL_Rect exitRect,
                     int selected,const ScrollPositions& scroll,MenuFocus::Direction direction) {
    const int exitIndex=int(items.size());
    selected=std::clamp(selected,0,exitIndex);
    std::vector<SDL_Rect> rects;
    rects.reserve(items.size()+1);
    for(auto i:items)rects.push_back(itemRect(layout,i,scroll));
    rects.push_back(exitRect);
    // Follow the scrollable column before moving into fixed footer/header
    // controls, even when the next row is currently below the viewport.
    if(MenuFocus::vertical(direction)&&selected<exitIndex&&!layout.fixed[items[selected]]) {
        const int col=layout.itemColumns[items[selected]];
        const int next=MenuFocus::move(selected,exitIndex,direction,[&](int i) {
            return !layout.fixed[items[i]]&&layout.itemColumns[items[i]]==col?rects[i]:SDL_Rect{};
        });
        if(next!=selected)return next;
    }
    // Sideways navigation only selects visible controls in another column.
    for(int i=0;i<exitIndex;++i)if(i!=selected) {
        const auto& r=rects[i];const auto& clip=layout.clips[items[i]];
        if(r.x>=clip.x+clip.w||r.x+r.w<=clip.x||r.y>=clip.y+clip.h||r.y+r.h<=clip.y)rects[i]={};
    }
    return MenuFocus::move(selected,rects,direction);
}
inline int scrollColumnAt(const Layout& l,float x,float y) {
    // Side columns take precedence over a full-width shared center zone.
    for(int c:{0,2,1}) if(l.columnLimits[c]>0 &&
        (contains(l.columns[c],x,y)||contains(l.tracks[c],x,y)))return c;
    return -1;
}
inline SDL_Rect scrollThumb(const Layout& l,int col,float scroll) {
    auto thumb=l.tracks[col];
    if(thumb.h<=0||thumb.w<=0)return thumb;
    thumb.h=std::min(thumb.h,std::max(12,thumb.h*l.columns[col].h/std::max(1,l.columnContentHeights[col])));
    thumb.y+=int(std::lround((l.tracks[col].h-thumb.h)*std::clamp(scroll,0.f,float(l.columnLimits[col]))/std::max(1,l.columnLimits[col])));
    return thumb;
}

}
