#pragma once
#include <SDL3/SDL.h>
#include "TextRenderer.h"
#include "ModalBackdrop.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <string_view>

// Feature 5 changes presentation only. The session flag is set once by
// RunGameApp, before any screen can draw, and reset on every game restart.
namespace UnifiedMenu {
inline bool activeSession=false;
inline void setEnabled(bool value) { activeSession=value; }
inline bool enabled() { return activeSession; }

// A single beveled, slightly translucent Slim-style material. All shapes use
// the same button nine-grid and ink; layout determines only the bounds.
inline constexpr SDL_Color panelColor{48,55,64,200};
inline constexpr SDL_Color buttonColor{119,119,119,210};
inline constexpr SDL_Color focusColor{151,151,151,225};
inline constexpr SDL_Color borderColor{174,180,185,225};
inline constexpr SDL_Color accent{211,226,240,240};
inline constexpr SDL_Color textColor{248,248,248,255};
inline constexpr SDL_Color muted{185,185,185,255};
inline constexpr SDL_Color danger{245,142,151,255};
inline constexpr SDL_Color trackColor{27,31,36,195};
inline SDL_Color faded(SDL_Color c,Uint8 alpha) { c.a=Uint8(unsigned(c.a)*alpha/255);return c; }
inline SDL_FRect rect(const SDL_Rect& r) { return {float(r.x),float(r.y),float(r.w),float(r.h)}; }
inline SDL_FRect inset(SDL_FRect r,float n) { return {r.x+n,r.y+n,std::max(0.f,r.w-2*n),std::max(0.f,r.h-2*n)}; }
inline SDL_FColor color(SDL_Color c) { return {c.r/255.f,c.g/255.f,c.b/255.f,c.a/255.f}; }
struct PaintState {
    SDL_Renderer* renderer;
    SDL_BlendMode blend=SDL_BLENDMODE_NONE;
    Uint8 r=0,g=0,b=0,a=255;
    explicit PaintState(SDL_Renderer* ren):renderer(ren) {
        SDL_GetRenderDrawBlendMode(ren,&blend); SDL_GetRenderDrawColor(ren,&r,&g,&b,&a);
        SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);
    }
    ~PaintState(){SDL_SetRenderDrawColor(renderer,r,g,b,a);SDL_SetRenderDrawBlendMode(renderer,blend);}
};
inline void rounded(SDL_Renderer* ren,SDL_FRect r,float radius,SDL_Color fill,SDL_Color edge={0,0,0,0}) {
    if(!ren || r.w<=0 || r.h<=0) return;
    PaintState paint(ren);
    radius=std::clamp(radius,0.f,std::min(r.w,r.h)*.5f);
    constexpr int steps=5, count=4*(steps+1);
    std::array<SDL_FPoint,count+1> points{};
    std::array<SDL_Vertex,count+1> verts{};
    std::array<int,count*3> indices{};
    const SDL_FPoint centers[]={{r.x+r.w-radius,r.y+radius},{r.x+r.w-radius,r.y+r.h-radius},
        {r.x+radius,r.y+r.h-radius},{r.x+radius,r.y+radius}};
    verts[0].position={r.x+r.w*.5f,r.y+r.h*.5f}; verts[0].color=color(fill);
    for(int i=0;i<count;++i) {
        const int corner=i/(steps+1),segment=i%(steps+1);
        const float angle=(corner-1+float(segment)/steps)*1.57079632679f;
        points[i]={centers[corner].x+std::cos(angle)*radius,centers[corner].y+std::sin(angle)*radius};
        verts[i+1].position=points[i];verts[i+1].color=color(fill);
        indices[3*i]=0;indices[3*i+1]=i+1;indices[3*i+2]=(i+1)%count+1;
    }
    points.back()=points.front();
    SDL_RenderGeometry(ren,nullptr,verts.data(),int(verts.size()),indices.data(),int(indices.size()));
    if(edge.a) { SDL_SetRenderDrawColor(ren,edge.r,edge.g,edge.b,edge.a);SDL_RenderLines(ren,points.data(),int(points.size())); }
}
// Borrowed atlas view. Every unified button uses the original Slim generic
// button, never the main-menu tile or pause artwork.
struct ButtonArtwork {
    SDL_Texture* texture=nullptr;
    SDL_Rect source{};
};
template<class Frames>
inline ButtonArtwork artwork(SDL_Texture* texture,const Frames& frames) {
    auto found=frames.find("button_genreaic");
    if(found==frames.end())found=frames.find("button_genreaic.png");
    if(!texture||found==frames.end()||found->second.rotated)return {};
    return {texture,found->second.rect};
}
// Draw all of a screen's surfaces from one cached scene blur. Scoped state
// also handles nested popup screens without retaining destroyed textures.
struct SkinState { SDL_Renderer* renderer=nullptr; ButtonArtwork button{}; const ModalBackdrop* backdrop=nullptr; };
inline SkinState skinState{};
class ScopedSkin {
    SkinState previous;
public:
    ScopedSkin(SDL_Renderer* renderer,ButtonArtwork art={},const ModalBackdrop* backdrop=nullptr):previous(skinState) {
        skinState={renderer,art,backdrop};
    }
    ~ScopedSkin(){skinState=previous;}
    ScopedSkin(const ScopedSkin&)=delete;
    ScopedSkin& operator=(const ScopedSkin&)=delete;
};
inline void frost(SDL_Renderer* ren,SDL_FRect r,Uint8 alpha) {
    if(skinState.renderer==ren && skinState.backdrop)
        skinState.backdrop->drawRegion(ren,inset(r,std::min(2.f,std::min(r.w,r.h)*.12f)),alpha,true);
}
inline void bevel(SDL_Renderer* ren,SDL_FRect r,SDL_Color fill,Uint8 alpha=255) {
    if(!ren||r.w<=0||r.h<=0)return;
    const float b=std::min(3.f,std::min(r.w,r.h)*.15f);
    frost(ren,r,alpha);
    rounded(ren,r,0,faded(fill,alpha),faded(borderColor,alpha));
    rounded(ren,inset(r,b),0,SDL_Color{0,0,0,0},faded(SDL_Color{22,22,22,230},alpha));
}
inline void panel(SDL_Renderer* ren,SDL_FRect r,Uint8 alpha=255) {
    bevel(ren,r,panelColor,alpha);
}
inline void panel(SDL_Renderer* ren,const SDL_Rect& r,Uint8 alpha=255) {panel(ren,rect(r),alpha);}
inline SDL_Color buttonTint(bool focused,bool destructive,bool disabled) {
    const Uint8 brightness=disabled?145:(focused?255:224);
    if(destructive&&!disabled)return {brightness,Uint8(brightness*9/10),Uint8(brightness*9/10),255};
    return {brightness,brightness,brightness,255};
}
inline bool drawButtonArtwork(SDL_Renderer* ren,SDL_FRect r,const ButtonArtwork& art,SDL_Color tint,Uint8 alpha) {
    if(!art.texture || art.source.w<=0 || art.source.h<=0)return false;
    Uint8 red=255,green=255,blue=255,oldAlpha=255;
    SDL_BlendMode blend=SDL_BLENDMODE_BLEND;
    SDL_GetTextureColorMod(art.texture,&red,&green,&blue);
    SDL_GetTextureAlphaMod(art.texture,&oldAlpha);
    SDL_GetTextureBlendMode(art.texture,&blend);
    SDL_SetTextureBlendMode(art.texture,SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(art.texture,tint.r,tint.g,tint.b);
    SDL_SetTextureAlphaMod(art.texture,faded(buttonColor,alpha).a);
    const auto src=rect(art.source);
    const float border=std::min({6.f,src.w*.49f,src.h*.49f});
    const float scale=std::min(1.f,std::min(r.w,r.h)/(2*border));
    const bool drawn=SDL_RenderTexture9Grid(ren,art.texture,&src,border,border,border,border,scale,&r);
    SDL_SetTextureColorMod(art.texture,red,green,blue);
    SDL_SetTextureAlphaMod(art.texture,oldAlpha);
    SDL_SetTextureBlendMode(art.texture,blend);
    return drawn;
}
inline void button(SDL_Renderer* ren,SDL_FRect r,bool focused=false,bool destructive=false,Uint8 alpha=255,
                   bool disabled=false,ButtonArtwork art={}) {
    if(!ren||r.w<=0||r.h<=0)return;
    if(!art.texture && skinState.renderer==ren)art=skinState.button;
    const auto tint=buttonTint(focused,destructive,disabled);
    if(art.texture)frost(ren,r,alpha);
    if(!drawButtonArtwork(ren,r,art,tint,alpha)) {
        const auto face=focused?focusColor:buttonColor;
        bevel(ren,r,SDL_Color{Uint8(unsigned(face.r)*tint.r/255),Uint8(unsigned(face.g)*tint.g/255),Uint8(unsigned(face.b)*tint.b/255),face.a},alpha);
    }
    if(focused&&!disabled)rounded(ren,inset(r,1.f),0,SDL_Color{0,0,0,0},faded(textColor,alpha));
}
inline void button(SDL_Renderer* ren,const SDL_Rect& r,bool focused=false,bool destructive=false,Uint8 alpha=255,
                   bool disabled=false,ButtonArtwork art={}) {
    button(ren,rect(r),focused,destructive,alpha,disabled,art);
}
enum class Icon { Play, Settings, Edit, Back, Forward, Close, Check, ToggleOn, ToggleOff,
    Refresh, Search, Save, Folder, Globe, User, Trophy, Speaker, Music, Display, Controller,
    Plus, Minus, Up, Down, Lock, Info, Warning, Trash, Copy, Layers, Grid, Puzzle, Upload, Download,
    Clock, Filter, Heart, Server, Experiment, Pause, Move, Star, List, Coin, Count };
inline bool has(std::string_view s,std::string_view term) { return s.find(term)!=std::string_view::npos; }
inline bool prefix(std::string_view s,std::string_view p) { return s.substr(0,p.size())==p; }
// Stable command/target mapping, not translated label text or arbitrary server data.
// Unknown mod commands still receive a navigable default icon.
inline Icon forAction(std::string_view command,std::string_view arg={},std::string_view label={}) {
    if(command=="back"||label=="Back"||label=="BACK")return Icon::Back;
    if(command=="exit"||command=="quit"||command=="cancel"||command=="close"||label=="Cancel"||label=="CANCEL")return Icon::Close;
    if(command=="pause")return Icon::Pause;
    if(command=="resume"||command=="start"||command=="play"||command=="saved"||command=="quick_resume"||command=="hardmode"||command=="hardmode_practice"||command=="quick_level"||command=="save_play")return Icon::Play;
    if(command=="restart"||command=="mod_restart"||command=="refresh_levels"||command=="mod_scan"||command=="reroll_feature_experiments"||command=="account_repair")return Icon::Refresh;
    if(command=="inc"||command=="create"||command=="grow"||command=="create_level"||command=="increase"||label=="+")return Icon::Plus;
    if(command=="dec"||command=="decrease"||label=="-")return Icon::Minus;
    if(command=="toggle"||command=="mod_toggle"||command=="toggle_feature_experiments")return Icon::ToggleOff;
    if(command=="override_feature_experiment")return Icon::Experiment;
    if(command=="level_page")return has(arg,"prev")?Icon::Back:Icon::Forward;
    if(command=="level_search"||command=="level_search_clear")return Icon::Search;
    if(command=="level_filter")return Icon::Filter;
    if(command=="vote_online_level")return Icon::Heart;
    if(command=="rate_online_level")return Icon::Star;
    if(command=="delete_level"||command=="delete_save"||command=="remove_saved_level"||command=="delete")return Icon::Trash;
    if(command=="copy"||command=="backup_path"||command=="mod_path")return Icon::Copy;
    if(command=="save_backup"||command=="save_restore"||(command=="account_edit"&&arg=="password"))return Icon::Lock;
    if(command=="save_slot"||command=="select_save"||command=="save_resume"||command=="save_exit")return Icon::Save;
    if(command=="edit_level"||command=="rename_level"||command=="resize_level"||command=="edit")return Icon::Edit;
    if(command=="upload_level"||(command=="character_file"&&arg=="export"))return Icon::Upload;
    if(command=="update_online_level"||command=="updater"||command=="character_import"||command=="mod_import"||(command=="character_file"&&arg=="import"))return Icon::Download;
    if(command=="mod_folder")return Icon::Folder;
    if(command=="account_logout")return Icon::Close;
    if(prefix(command,"account_")||command=="creator_profile"||prefix(command,"character"))return Icon::User;
    if(prefix(command,"local_server_"))return Icon::Server;
    if(command=="level_creator"||command=="level_detail"||command=="get")return Icon::List;
    if(command=="world")return Icon::Globe;
    if(command=="bind")return Icon::Controller;
    if(command=="music_volume")return Icon::Music;
    if(command=="sfx_volume"||command=="cycle_ios_background_audio")return Icon::Speaker;
    if(command=="update_channel")return Icon::Download;
    if(command=="apply"||command=="ok"||command=="android_retirement_continue")return Icon::Check;
    if(command=="pan")return Icon::Move;
    if(command=="tiles")return Icon::Grid;
    if(command=="objects")return Icon::Layers;
    if(command=="config"||command=="object_config")return Icon::Settings;
    if(command=="popup"||command=="menu") {
        if(arg=="exit")return Icon::Close;
        if(arg=="mainplay"||arg=="worldselect"||arg=="hardmode"||arg=="hardmodepractice"||arg=="saveplay")return Icon::Play;
        if(arg=="mainedit"||prefix(arg,"editor"))return Icon::Edit;
        if(arg=="quicklaunch")return Icon::Up;
        if(arg=="settingsdisplay")return Icon::Display;
        if(arg=="settingsaudio")return Icon::Speaker;
        if(arg=="settingscontrols")return Icon::Controller;
        if(arg=="settingsexperiments")return Icon::Experiment;
        if(arg=="settingsmods")return Icon::Puzzle;
        if(arg=="settingsserver")return Icon::Server;
        if(arg=="settingsaccount"||prefix(arg,"character"))return Icon::User;
        if(arg=="settingsupdater")return Icon::Download;
        if(arg=="achievements"||prefix(arg,"achievement:"))return Icon::Trophy;
        if(arg=="onlinelevels")return Icon::Globe;
        if(arg=="savedlevels"||arg=="savesettings")return Icon::Save;
        if(arg=="locallevels")return Icon::Folder;
        if(arg=="savedelete")return Icon::Trash;
        if(prefix(arg,"settingsabout")||prefix(arg,"android")||prefix(arg,"update3"))return Icon::Info;
        if(prefix(arg,"settings")||arg=="mainsetting")return Icon::Settings;
    }
    return Icon::Forward;
}
inline bool destructive(Icon icon) { return icon==Icon::Trash||icon==Icon::Close; }
// Shared light glyphs on the neutral button face, with restrained action tints.
inline SDL_Color buttonInk(Icon glyph,bool disabled=false) {
    if(disabled)return muted;
    if(glyph==Icon::Play||glyph==Icon::Edit)return {203,247,193,255};
    return destructive(glyph)?SDL_Color{255,206,206,255}:textColor;
}

// Original normalized line glyphs. Each icon is batched into one geometry call,
// so scaling them to desktop or mobile does not require fonts, atlases or I/O.
inline void icon(SDL_Renderer* ren,Icon kind,SDL_FRect bounds,SDL_Color ink=accent) {
    if(!ren||bounds.w<=0||bounds.h<=0)return;
    const float size=std::min(bounds.w,bounds.h);
    const float ox=bounds.x+(bounds.w-size)*.5f,oy=bounds.y+(bounds.h-size)*.5f;
    const float stroke=std::max(.9f,size*.065f);
    std::array<SDL_Vertex,256> verts{};std::array<int,384> indices{};int nv=0,ni=0;
    auto line=[&](float ax,float ay,float bx,float by) {
        if(nv+4>int(verts.size())||ni+6>int(indices.size()))return;
        ax=ox+ax*size; ay=oy+ay*size; bx=ox+bx*size;by=oy+by*size;
        const float dx=bx-ax,dy=by-ay,len=std::sqrt(dx*dx+dy*dy);
        if(len<=.001f)return;
        const float x=-dy/len*stroke*.5f,y=dx/len*stroke*.5f;
        const SDL_FPoint pts[]={{ax+x,ay+y},{bx+x,by+y},{bx-x,by-y},{ax-x,ay-y}};
        for(int i=0;i<4;++i){verts[nv+i].position=pts[i];verts[nv+i].color=color(ink);}
        for(int i:{0,1,2,0,2,3})indices[ni++]=nv+i;
        nv+=4;
    };
    auto path=[&](std::initializer_list<SDL_FPoint> pts) {
        if(pts.size()<2)return;auto last=pts.begin();for(auto it=last+1;it!=pts.end();++it){line(last->x,last->y,it->x,it->y);last=it;}
    };
    auto box=[&](float x,float y,float w,float h){path({{x,y},{x+w,y},{x+w,y+h},{x,y+h},{x,y}});};
    auto arc=[&](float cx,float cy,float radius,float from,float to,int segments=12) {
        for(int i=0;i<segments;++i){float a=from+(to-from)*i/segments,b=from+(to-from)*(i+1)/segments;
            line(cx+std::cos(a)*radius,cy+std::sin(a)*radius,cx+std::cos(b)*radius,cy+std::sin(b)*radius);}
    };
    constexpr float pi=3.14159265359f;
    switch(kind) {
        case Icon::Play: path({{.30f,.15f},{.83f,.5f},{.30f,.85f},{.30f,.15f}});break;
        case Icon::Pause: box(.24f,.18f,.17f,.64f);box(.59f,.18f,.17f,.64f);break;
        case Icon::Settings: arc(.5f,.5f,.28f,0,2*pi);arc(.5f,.5f,.11f,0,2*pi,8);for(int i=0;i<8;++i){float a=i*pi/4;line(.5f+.29f*std::cos(a),.5f+.29f*std::sin(a),.5f+.42f*std::cos(a),.5f+.42f*std::sin(a));}break;
        case Icon::Edit: path({{.16f,.84f},{.22f,.61f},{.68f,.15f},{.85f,.32f},{.39f,.78f},{.16f,.84f}});line(.58f,.25f,.75f,.42f);break;
        case Icon::Back: path({{.55f,.19f},{.23f,.5f},{.55f,.81f}});line(.23f,.5f,.88f,.5f);break;
        case Icon::Forward: path({{.45f,.19f},{.77f,.5f},{.45f,.81f}});line(.12f,.5f,.77f,.5f);break;
        case Icon::Close: line(.23f,.23f,.77f,.77f);line(.23f,.77f,.77f,.23f);break;
        case Icon::Check: path({{.15f,.52f},{.40f,.77f},{.86f,.24f}});break;
        case Icon::ToggleOn: case Icon::ToggleOff: box(.12f,.28f,.76f,.44f);arc(kind==Icon::ToggleOn?.66f:.34f,.5f,.13f,0,2*pi,10);break;
        case Icon::Refresh: arc(.5f,.5f,.32f,.2f,5.6f);path({{.82f,.12f},{.82f,.41f},{.55f,.41f}});break;
        case Icon::Search: arc(.43f,.43f,.27f,0,2*pi);line(.62f,.62f,.87f,.87f);break;
        case Icon::Save: path({{.16f,.15f},{.72f,.15f},{.86f,.29f},{.86f,.85f},{.16f,.85f},{.16f,.15f}});box(.31f,.15f,.36f,.22f);box(.30f,.58f,.40f,.27f);break;
        case Icon::Folder: path({{.12f,.28f},{.12f,.19f},{.41f,.19f},{.50f,.30f},{.88f,.30f},{.88f,.83f},{.12f,.83f},{.12f,.28f},{.88f,.28f}});break;
        case Icon::Globe: arc(.5f,.5f,.37f,0,2*pi);line(.14f,.5f,.86f,.5f);path({{.5f,.13f},{.33f,.34f},{.30f,.5f},{.33f,.66f},{.5f,.87f},{.67f,.66f},{.70f,.5f},{.67f,.34f},{.5f,.13f}});break;
        case Icon::User: arc(.5f,.31f,.17f,0,2*pi);arc(.5f,.83f,.32f,pi,2*pi);line(.18f,.83f,.82f,.83f);break;
        case Icon::Trophy: path({{.27f,.14f},{.73f,.14f},{.70f,.44f},{.60f,.59f},{.40f,.59f},{.30f,.44f},{.27f,.14f}});path({{.27f,.24f},{.10f,.24f},{.16f,.47f},{.34f,.48f}});path({{.73f,.24f},{.90f,.24f},{.84f,.47f},{.66f,.48f}});line(.5f,.59f,.5f,.82f);line(.28f,.84f,.72f,.84f);break;
        case Icon::Speaker: path({{.14f,.38f},{.31f,.38f},{.55f,.18f},{.55f,.82f},{.31f,.62f},{.14f,.62f},{.14f,.38f}});arc(.53f,.5f,.27f,-.8f,.8f,6);arc(.53f,.5f,.43f,-.8f,.8f,6);break;
        case Icon::Music: path({{.37f,.70f},{.37f,.21f},{.78f,.12f},{.78f,.60f}});line(.37f,.33f,.78f,.24f);arc(.25f,.72f,.12f,0,2*pi,9);arc(.66f,.62f,.12f,0,2*pi,9);break;
        case Icon::Display: box(.12f,.18f,.76f,.53f);line(.5f,.71f,.5f,.85f);line(.31f,.85f,.69f,.85f);break;
        case Icon::Controller: path({{.18f,.29f},{.82f,.29f},{.92f,.65f},{.78f,.77f},{.62f,.61f},{.38f,.61f},{.22f,.77f},{.08f,.65f},{.18f,.29f}});line(.20f,.46f,.40f,.46f);line(.30f,.36f,.30f,.56f);arc(.72f,.44f,.05f,0,2*pi,6);arc(.81f,.54f,.05f,0,2*pi,6);break;
        case Icon::Plus: line(.5f,.2f,.5f,.8f);[[fallthrough]];
        case Icon::Minus: line(.2f,.5f,.8f,.5f);break;
        case Icon::Up: path({{.19f,.60f},{.50f,.28f},{.81f,.60f}});break;
        case Icon::Down: path({{.19f,.40f},{.50f,.72f},{.81f,.40f}});break;
        case Icon::Lock: box(.23f,.44f,.54f,.42f);arc(.5f,.43f,.20f,pi,2*pi);line(.5f,.59f,.5f,.73f);break;
        case Icon::Info: arc(.5f,.5f,.37f,0,2*pi);line(.5f,.44f,.5f,.71f);line(.5f,.28f,.5f,.32f);break;
        case Icon::Warning: path({{.5f,.10f},{.91f,.86f},{.09f,.86f},{.5f,.10f}});line(.5f,.36f,.5f,.60f);line(.5f,.72f,.5f,.75f);break;
        case Icon::Trash: path({{.25f,.30f},{.30f,.85f},{.70f,.85f},{.75f,.30f}});line(.16f,.25f,.84f,.25f);path({{.38f,.25f},{.38f,.13f},{.62f,.13f},{.62f,.25f}});line(.42f,.4f,.42f,.72f);line(.58f,.4f,.58f,.72f);break;
        case Icon::Copy: box(.30f,.26f,.53f,.59f);path({{.63f,.26f},{.63f,.14f},{.16f,.14f},{.16f,.72f},{.30f,.72f}});break;
        case Icon::Layers: path({{.5f,.12f},{.9f,.36f},{.5f,.60f},{.1f,.36f},{.5f,.12f}});path({{.1f,.53f},{.5f,.77f},{.9f,.53f}});path({{.1f,.70f},{.5f,.94f},{.9f,.70f}});break;
        case Icon::Grid: box(.17f,.17f,.66f,.66f);line(.5f,.17f,.5f,.83f);line(.17f,.5f,.83f,.5f);break;
        case Icon::Puzzle: path({{.17f,.19f},{.42f,.19f},{.42f,.10f},{.57f,.10f},{.57f,.19f},{.80f,.19f},{.80f,.43f},{.90f,.43f},{.90f,.57f},{.80f,.57f},{.80f,.81f},{.57f,.81f},{.57f,.71f},{.42f,.71f},{.42f,.81f},{.17f,.81f},{.17f,.19f}});break;
        case Icon::Upload: case Icon::Download: path({{.15f,.65f},{.15f,.85f},{.85f,.85f},{.85f,.65f}});line(.5f,.12f,.5f,.69f);if(kind==Icon::Upload)path({{.28f,.34f},{.5f,.12f},{.72f,.34f}});else path({{.28f,.47f},{.5f,.69f},{.72f,.47f}});break;
        case Icon::Clock: arc(.5f,.5f,.36f,0,2*pi);path({{.5f,.26f},{.5f,.5f},{.69f,.61f}});break;
        case Icon::Filter: path({{.12f,.18f},{.88f,.18f},{.61f,.52f},{.61f,.85f},{.39f,.72f},{.39f,.52f},{.12f,.18f}});break;
        case Icon::Heart: path({{.5f,.82f},{.16f,.50f},{.12f,.29f},{.28f,.16f},{.5f,.29f},{.72f,.16f},{.88f,.29f},{.84f,.50f},{.5f,.82f}});break;
        case Icon::Server: box(.14f,.18f,.72f,.27f);box(.14f,.55f,.72f,.27f);line(.24f,.315f,.35f,.315f);line(.24f,.685f,.35f,.685f);break;
        case Icon::Experiment: path({{.34f,.12f},{.66f,.12f}});path({{.40f,.12f},{.40f,.42f},{.17f,.81f},{.83f,.81f},{.60f,.42f},{.60f,.12f}});line(.30f,.59f,.70f,.59f);break;
        case Icon::Move: line(.15f,.5f,.85f,.5f);line(.5f,.15f,.5f,.85f);path({{.30f,.35f},{.15f,.5f},{.30f,.65f}});path({{.70f,.35f},{.85f,.5f},{.70f,.65f}});path({{.35f,.30f},{.5f,.15f},{.65f,.30f}});path({{.35f,.70f},{.5f,.85f},{.65f,.70f}});break;
        case Icon::Star: for(int i=0;i<10;++i){float a=-pi/2+i*pi/5,b=a+pi/5;float r=i%2?.18f:.39f,r2=i%2?.39f:.18f;line(.5f+r*std::cos(a),.5f+r*std::sin(a),.5f+r2*std::cos(b),.5f+r2*std::sin(b));}break;
        case Icon::Coin: arc(.5f,.5f,.36f,0,2*pi);arc(.5f,.5f,.26f,0,2*pi);line(.5f,.35f,.5f,.65f);break;
        case Icon::List: for(int i=0;i<3;++i){float y=.25f+.25f*i;line(.15f,y,.25f,y);line(.37f,y,.86f,y);}break;
        default: break;
    }
    if(nv){PaintState paint(ren);SDL_RenderGeometry(ren,nullptr,verts.data(),nv,indices.data(),ni);}
}
inline void icon(SDL_Renderer* ren,Icon kind,const SDL_Rect& r,SDL_Color ink=accent) {icon(ren,kind,rect(r),ink);}

inline std::string fitLabel(std::string text,int width,int scale) {
    if(width<=0)return {};
    if(MeasureTextWidth(scale,text)<=width)return text;
    const std::string dots="...";
    while(!text.empty()&&MeasureTextWidth(scale,text+dots)>width) {
        auto end=text.size()-1;
        while(end>0&&(static_cast<unsigned char>(text[end])&0xc0)==0x80)--end;
        text.resize(end);
    }
    return MeasureTextWidth(scale,text+dots)<=width?text+dots:std::string{};
}
// Keep the existing hitbox and reserve a bounded icon slot. Very small controls
// use their glyph alone; longer labels shrink before being safely abbreviated.
struct LabelLayout { SDL_Rect glyph{},text{}; };
inline LabelLayout labelLayout(SDL_Rect r) {
    const int pad=std::max(2,std::min(10,r.h/6));
    const int side=std::max(0,std::min({30,r.h-2*pad,(r.w-2*pad)/3}));
    if(r.w<3*pad+side+18) {
        const int size=std::max(0,std::min(r.w,r.h)-2*pad);
        return {{r.x+(r.w-size)/2,r.y+(r.h-size)/2,size,size},{}};
    }
    return {{r.x+pad,r.y+(r.h-side)/2,side,side},
        {r.x+2*pad+side,r.y,std::max(0,r.w-3*pad-side),r.h}};
}
inline void label(SDL_Renderer* ren,const SDL_Rect& r,Icon glyph,const std::string& value,
                  int scale=2,Uint8 alpha=255,bool alignLeft=false,bool disabled=false) {
    const auto layout=labelLayout(r);
    const SDL_Color ink=faded(buttonInk(glyph,disabled),alpha);
    if(value=="+"||value=="-") {
        const int size=std::max(0,std::min(r.w,r.h)-12);
        icon(ren,glyph,SDL_Rect{r.x+(r.w-size)/2,r.y+(r.h-size)/2,size,size},ink);return;
    }
    if(layout.text.w<=0 && r.w>=36 && r.h>=34 && !value.empty() && MeasureTextWidth(1,value)<=r.w-4) {
        const int size=std::max(0,std::min(r.w-8,r.h-16));
        icon(ren,glyph,SDL_Rect{r.x+(r.w-size)/2,r.y+2,size,size},ink);
        DrawTextColored(ren,r.x+(r.w-MeasureTextWidth(1,value))/2,r.y+r.h-12,1,value,faded(disabled?muted:textColor,alpha));
        return;
    }
    icon(ren,glyph,layout.glyph,ink);
    if(layout.text.w<=0||value.empty())return;
    ScopedTextScale fitted(FitTextMultiplier(scale,value,layout.text.w,r.h-4));
    const auto visible=fitLabel(value,layout.text.w,scale);
    const int x=layout.text.x+(alignLeft?0:std::max(0,(layout.text.w-MeasureTextWidth(scale,visible))/2));
    DrawTextColored(ren,x,r.y+std::max(0,(r.h-MeasureTextHeight(scale))/2),scale,visible,faded(disabled?muted:textColor,alpha));
}
inline void tile(SDL_Renderer* ren,const SDL_Rect& r,Icon glyph,const std::string& value,bool focused=false,Uint8 alpha=255,ButtonArtwork art={}) {
    button(ren,r,focused,destructive(glyph),alpha,false,art);
    const auto ink=faded(buttonInk(glyph),alpha);
    if(r.w<60||r.h<46) {
        const int size=std::max(0,int(std::min(r.w,r.h)*.70f));
        icon(ren,glyph,SDL_Rect{r.x+(r.w-size)/2,r.y+(r.h-size)/2,size,size},ink);return;
    }
    const int size=std::max(0,std::min(r.w-16,int(r.h*.45f)));
    icon(ren,glyph,SDL_Rect{r.x+(r.w-size)/2,r.y+std::max(2,int(r.h*.10f)),size,size},ink);
    const int scale=2;
    ScopedTextScale fitted(FitTextMultiplier(scale,value,r.w-10,std::max(1,int(r.h*.24f))));
    DrawTextColored(ren,r.x+(r.w-MeasureTextWidth(scale,value))/2,r.y+r.h-MeasureTextHeight(scale)-std::max(2,r.h/12),scale,value,faded(textColor,alpha));
}
inline void sliderTrack(SDL_Renderer* ren,SDL_FRect track,float fraction,Uint8 alpha=255) {
    bevel(ren,track,trackColor,alpha);
    track=inset(track,std::min(1.f,track.h*.15f));
    track.w*=std::clamp(fraction,0.f,1.f);
    if(track.w>0)rounded(ren,track,0,faded(accent,alpha));
}
inline void sliderThumb(SDL_Renderer* ren,SDL_FRect r,bool focused,Uint8 alpha=255) {
    button(ren,r,focused,false,alpha);
}
inline void scrollbar(SDL_Renderer* ren,const SDL_Rect& track,const SDL_Rect& thumb) {
    bevel(ren,rect(track),trackColor);
    button(ren,thumb);
}

} // namespace UnifiedMenu
