#include "TileMap.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

template<class Tile>
static void collectTileRects(
    const std::vector<Tile>& layer,
    int w,
    int h,
    int tileSize,
    float camX,
    float camY,
    int viewW,
    int viewH,
    std::vector<SDL_FRect>& out
) {
    int minX = std::max(0, (int)std::floor(camX / tileSize) - 1);
    int maxX = std::min(w - 1, (int)std::floor((camX + (float)viewW) / tileSize) + 1);
    int minY = std::max(0, (int)std::floor(camY / tileSize) - 1);
    int maxY = std::min(h - 1, (int)std::floor((camY + (float)viewH) / tileSize) + 1);
    if (maxX < minX || maxY < minY) return;

    int visibleTiles = (maxX - minX + 1) * (maxY - minY + 1);
    out.reserve(visibleTiles);
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            if (!layer[y * w + x]) continue;
            out.push_back(SDL_FRect{
                x * tileSize - camX,
                y * tileSize - camY,
                (float)tileSize,
                (float)tileSize
            });
        }
    }
}

TileMap::TileMap() {
    resize(w,h);
    for(int x=0;x<w;x++) setSolid(x,h-1,1);
}

void TileMap::resize(int W,int H){
    if(W<=0 || H<=0 || W>std::numeric_limits<int>::max()/H)
        throw std::length_error("Invalid tile map dimensions");
    const auto count=static_cast<size_t>(W)*static_cast<size_t>(H);
    // Construct all layers before replacing any existing storage/dimensions.
    std::vector<unsigned char> newSolid(count),newSemi(count),newWater(count);
    std::vector<unsigned short> newTiles(count),newBg(count);
    solid.swap(newSolid);semisolid.swap(newSemi);water.swap(newWater);
    tileIds.swap(newTiles);bg.swap(newBg);w=W;h=H;
}

unsigned char TileMap::getSolid(int x,int y) const{
    if(x<0||x>=w) return 1;
    if(y<0) y=0;
    else if(y>=h) y=h-1;
    return solid[y*w+x];
}

unsigned char TileMap::getBossSolid(int x, int y) const {
    if (getSolid(x, y)) return 1;
    if (x < 0 || x >= w || h <= 0) return 0;
    y = std::clamp(y, 0, h - 1);
    return tileIds[y * w + x] == TileIds::BossBarrier;
}

unsigned char TileMap::getSemiSolid(int x,int y) const{
    if(x<0||x>=w) return 0;
    if(y<0) y=0;
    else if(y>=h) y=h-1;
    return semisolid[y*w+x];
}

unsigned char TileMap::getWater(int x,int y) const{
    if(x<0||x>=w) return 0;
    if(y<0) y=0;
    else if(y>=h) y=h-1;
    return water[y*w+x];
}

void TileMap::setSolid(int x,int y,unsigned char v){
    if(x<0||y<0||x>=w||y>=h) return;
    solid[y*w+x]=v;
}

void TileMap::setSemiSolid(int x,int y,unsigned char v){
    if(x<0||y<0||x>=w||y>=h) return;
    semisolid[y*w+x]=v;
}

void TileMap::setWater(int x,int y,unsigned char v){
    if(x<0||y<0||x>=w||y>=h) return;
    water[y*w+x]=v;
}

void TileMap::setBlockDefinition(int index, char definition) {
    if (index < 0 || (size_t)index >= solid.size() || (size_t)index >= semisolid.size() ||
        (size_t)index >= water.size()) return;
    // Boss barriers never become player solids, platforms, or water, even if
    // an external definition file assigns this reserved tile another attribute.
    if ((size_t)index < tileIds.size() && tileIds[index] == TileIds::BossBarrier) definition = 0;
    // blockdefined.txt: # is solid, = is a one-way platform, ^ is water.
    // Empty or unrecognized definitions are air. Always clear the other flags.
    solid[index] = definition == '#';
    semisolid[index] = definition == '=';
    water[index] = definition == '^';
}

template<class Tile>
static void renderTileLayer(const TileMap& map, const std::vector<Tile>& layer,
                            SDL_Renderer* renderer, float camX, float camY,
                            Uint8 red, Uint8 green, Uint8 blue) {
    int viewW = 0, viewH = 0;
    SDL_GetRendererOutputSize(renderer, &viewW, &viewH);
    if (viewW <= 0 || viewH <= 0) return;

    std::vector<SDL_FRect> rects;
    collectTileRects(layer, map.w, map.h, map.tileSize, camX, camY, viewW, viewH, rects);
    if (rects.empty()) return;
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRectsF(renderer, rects.data(), (int)rects.size());
}

void TileMap::renderBgDebug(SDL_Renderer* r, float camX, float camY) const {
    renderTileLayer(*this, bg, r, camX, camY, 30, 30, 40);
}

void TileMap::renderSolid(SDL_Renderer* r, float camX, float camY) const {
    renderTileLayer(*this, solid, r, camX, camY, 60, 60, 70);
}

void TileMap::renderSemiSolid(SDL_Renderer* r, float camX, float camY) const {
    renderTileLayer(*this, semisolid, r, camX, camY, 90, 110, 150);
}

void TileMap::renderWater(SDL_Renderer* r, float camX, float camY) const {
    renderTileLayer(*this, water, r, camX, camY, 40, 90, 160);
}
