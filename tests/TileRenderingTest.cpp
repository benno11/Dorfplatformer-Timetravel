#include "TileRendering.h"
#include <stdexcept>
#include <iostream>
static void require(bool ok) { if(!ok) throw std::runtime_error("Tile seam or atlas bleed"); }
int main() {
 SDL_Surface* surface=SDL_CreateSurface(128,128,SDL_PIXELFORMAT_RGBA8888);
 SDL_Renderer* renderer=SDL_CreateSoftwareRenderer(surface); require(renderer);
 SDL_Surface* atlas=SDL_CreateSurface(12,12,SDL_PIXELFORMAT_RGBA8888);
 SDL_FillSurfaceRect(atlas,nullptr,SDL_MapSurfaceRGBA(atlas,255,0,255,0));
 SDL_Rect src{2,2,8,8}; SDL_FillSurfaceRect(atlas,&src,SDL_MapSurfaceRGBA(atlas,255,0,0,255));
 SDL_Texture* texture=SDL_CreateTextureFromSurface(renderer,atlas); require(texture);
 SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
 SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
 for(float zoom:{1.5f,1.999f,2.25f,3.0f}) for(bool rotated:{false,true}) for(bool batched:{false,true}) {
  SDL_SetRenderScale(renderer,1,1); SDL_SetRenderDrawColor(renderer,0,255,0,255); SDL_RenderClear(renderer);
  SDL_SetRenderScale(renderer,zoom,zoom);
  if (batched) {
   TileRenderPass pass(renderer);
   for(int y=-1;y<12;++y) for(int x=-1;x<12;++x)
    pass.draw(texture,Frame{src,rotated},SDL_FRect{x*16.0f-0.7f,y*16.0f-0.3f,16,16});
  } else {
   for(int y=-1;y<12;++y) for(int x=-1;x<12;++x)
    renderTileFrame(renderer,texture,Frame{src,rotated},SDL_FRect{x*16.0f-0.7f,y*16.0f-0.3f,16,16});
  }
  float sx=0,sy=0;SDL_GetRenderScale(renderer,&sx,&sy);require(sx==zoom && sy==zoom);
  SDL_RenderPresent(renderer);
  SDL_ScaleMode mode; SDL_GetTextureScaleMode(texture,&mode); require(mode==SDL_SCALEMODE_LINEAR);
  for(int y=1;y<127;++y) for(int x=1;x<127;++x) {
   Uint8 r,g,b,a; require(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
   if (!(r==255 && g==0 && b==0 && a==255)) { std::cerr<<zoom<<" "<<rotated<<" "<<x<<","<<y<<" "<<(int)r<<","<<(int)g<<","<<(int)b<<","<<(int)a<<"\n"; require(false); }
  }
 }
 // Mixed textures, rotated frames, explicit viewports and clipping must
 // produce the same pixels as individual draws, and restore incoming state.
 SDL_Texture* second=SDL_CreateTextureFromSurface(renderer,atlas);require(second);
 SDL_SetTextureBlendMode(second,SDL_BLENDMODE_BLEND);
 SDL_SetTextureColorMod(second,180,255,255);
 SDL_SetTextureAlphaMod(second,180);
 SDL_SetTextureScaleMode(second,SDL_SCALEMODE_NEAREST);
 for(bool viewportSet:{false,true}) for(bool clipped:{false,true}) {
  std::vector<Uint32> expected;
  for(bool batched:{false,true}) {
   SDL_SetRenderScale(renderer,1,1);SDL_SetRenderViewport(renderer,nullptr);SDL_SetRenderClipRect(renderer,nullptr);
   SDL_SetRenderDrawColor(renderer,0,255,0,255);SDL_RenderClear(renderer);
   SDL_SetRenderScale(renderer,1.5f,2.25f);
   const SDL_Rect viewport{3,5,72,48},clip{4,5,59,39};
   if(viewportSet)SDL_SetRenderViewport(renderer,&viewport);
   if(clipped)SDL_SetRenderClipRect(renderer,&clip);
   auto draw=[&](auto render) {
    for(int y=0;y<6;++y)for(int x=0;x<8;++x)
     render((x%3==0)?second:texture,Frame{src,(x+y)%3==0},
            SDL_FRect{x*14.0f-0.7f,y*14.0f-0.3f,16,16});
   };
   if(batched) {
    TileRenderPass pass(renderer);
    draw([&](auto* t,const Frame& f,const SDL_FRect& r){pass.draw(t,f,r);});
   } else draw([&](auto* t,const Frame& f,const SDL_FRect& r){renderTileFrame(renderer,t,f,r);});
   float sx=0,sy=0;require(SDL_GetRenderScale(renderer,&sx,&sy)&&sx==1.5f&&sy==2.25f);
   require(SDL_RenderViewportSet(renderer)==viewportSet&&SDL_RenderClipEnabled(renderer)==clipped);
   SDL_Rect restored{};
   if(clipped){require(SDL_GetRenderClipRect(renderer,&restored));require(restored.x==clip.x&&restored.y==clip.y&&restored.w==clip.w&&restored.h==clip.h);}
   SDL_ScaleMode mode;require(SDL_GetTextureScaleMode(texture,&mode)&&mode==SDL_SCALEMODE_LINEAR);
   require(SDL_GetTextureScaleMode(second,&mode)&&mode==SDL_SCALEMODE_NEAREST);
   SDL_RenderPresent(renderer);
   for(int y=0;y<128;++y)for(int x=0;x<128;++x) {
    Uint8 r,g,b,a;require(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
    const Uint32 pixel=(Uint32(r)<<24)|(Uint32(g)<<16)|(Uint32(b)<<8)|a;
    if(batched)require(pixel==expected[y*128+x]);else expected.push_back(pixel);
   }
  }
 }
 SDL_DestroyTexture(second);
 SDL_DestroyTexture(texture); SDL_DestroySurface(atlas); SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface);
 std::cout<<"Fractional zoom tile seams, rotated atlas frames and sampling restoration passed\n";
}
