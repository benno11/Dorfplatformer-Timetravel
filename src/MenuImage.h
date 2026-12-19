#pragma once
#include "GameSupport.h"
#include "MenuScriptTemplate.h"

namespace MenuImage {
class Cache {
    std::unordered_map<std::string,SDL_Texture*> textures;
public:
    Cache()=default;
    Cache(const Cache&)=delete;
    Cache& operator=(const Cache&)=delete;
    ~Cache() { for(const auto& entry:textures) if(entry.second) SDL_DestroyTexture(entry.second); }
    SDL_Texture* load(SDL_Renderer* renderer,const std::string& path) {
        auto found=textures.find(path);
        if(found!=textures.end()) return found->second;
        auto* texture=loadTextureSafe(renderer,path);
        if(texture) SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
        textures.emplace(path,texture);
        return texture;
    }
};

// Resolve a frame in this menu's atlas, or load a local image once per menu session.
// Render only the image: no button background, hover effects or hitbox.
template<class FrameLookup>
bool draw(SDL_Renderer* renderer,const MenuScript::Image& image,bool lite,
          const SDL_Rect& bounds,Cache& cache,FrameLookup lookup) {
    if(!image.valid() || bounds.w<=0 || bounds.h<=0) return false;
    const auto& source=image.sourceFor(lite);
    if(!MenuScript::validImageSource(source)) return false;
    SDL_Texture* texture=nullptr;
    const Frame* frame=nullptr;
    float w=0,h=0;
    if(MenuScript::isAssetImage(source)) {
        texture=cache.load(renderer,source);
        if(!texture || !SDL_GetTextureSize(texture,&w,&h)) return false;
    } else {
        frame=lookup(source,texture);
        if(!texture || !frame) return false;
        w=float(frame->rotated?frame->rect.h:frame->rect.w);
        h=float(frame->rotated?frame->rect.w:frame->rect.h);
    }
    const auto r=MenuScript::fitImage({bounds.x,bounds.y,bounds.w,bounds.h},w,h);
    if(r.w<=0 || r.h<=0) return false;
    const SDL_Rect dst{r.x,r.y,r.w,r.h};
    if(frame) renderFrame(renderer,texture,*frame,dst);
    else SDL_RenderTexture(renderer,texture,static_cast<const SDL_Rect*>(nullptr),&dst);
    return true;
}
}
