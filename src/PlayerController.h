#pragma once

#include "TileMap.h"
#include "Player.h"
#include <functional>

enum class PlayerUpdateResult {
    Normal,
    RenderOnly,
    Reloaded
};

struct MovementConfig {
    float accelInWater = 700.0f;
    float accelGround = 1200.0f;
    float maxSpeedInWater = 400.0f;
    float maxSpeedGround = 700.0f;
    float frictionInWater = 160.0f;
    float frictionGround = 320.0f;
    float gravityInWater = 900.0f;
    float gravityGround = 2000.0f;
    float jumpSpeed = 900.0f;
    float jumpHoldGravity = 300.0f;
    float jumpHoldMax = 0.42f;
    float jumpCutSpeed = 220.0f;
    float swimUpSpeed = 380.0f;
    float swimRise = 900.0f;
    float maxRiseSpeed = 3600.0f;
    float maxFallSpeed = 3600.0f;
    float maxFallSpeedInWater = 420.0f;
    bool fixJumpCancellation = false; // Preserve legacy air-cancel techniques by default.
};

struct KeyboardBindings {
    SDL_Scancode moveLeft = SDL_SCANCODE_A;
    SDL_Scancode moveRight = SDL_SCANCODE_D;
    SDL_Scancode moveDown = SDL_SCANCODE_SPACE; // Slide; legacy field retained for saves/mods.
    SDL_Scancode jump = SDL_SCANCODE_W;
    SDL_Scancode pause = SDL_SCANCODE_ESCAPE;
};

// Only migrate the old default pair. Explicit custom assignments stay intact.
inline void MigrateLegacySlideBindings(KeyboardBindings& bindings) {
    if (bindings.moveDown == SDL_SCANCODE_S &&
        (bindings.jump == SDL_SCANCODE_SPACE || bindings.jump == SDL_SCANCODE_W)) {
        bindings.moveDown = SDL_SCANCODE_SPACE;
        bindings.jump = SDL_SCANCODE_W;
    }
}

bool RectHitsSolid(const TileMap& map, float x, float y, int w, int h);
bool RectHitsBossSolid(const TileMap& map, float x, float y, int w, int h);
bool EjectPlayerFromSolid(Player& player, const TileMap& map);
void SetHorizontalWrapCollision(bool enabled);
void SetVerticalWrapCollision(bool enabled);

PlayerUpdateResult UpdatePlayerMovement(
    Player& player,
    const TileMap& map,
    float dt,
    const MovementConfig& movement,
    float touchMove,
    bool touchDown,
    bool touchJump,
    float gamepadMove,
    bool gamepadDown,
    bool gamepadJump,
    bool gamepadFreeMove,
    bool allowFreeMove,
    const KeyboardBindings& keybinds,
    float& inputMove,
    bool& inputDown,
    const std::vector<SDL_FRect>* dynamicSolids = nullptr,
    const std::function<void(const SDL_FRect&)>& onSlideContact = {}
);
