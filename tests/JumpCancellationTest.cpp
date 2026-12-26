#include "PlayerController.h"
#include "Bumper.h"
#include <SDL3/SDL.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>

#ifdef GAMEPLAY_STANDALONE_TEST
extern "C" const bool* SDLCALL SDL_GetKeyboardState(int*) {
    static bool keys[SDL_SCANCODE_COUNT]{};
    return keys;
}
#endif

static void step(Player& p, const TileMap& map, const MovementConfig& cfg, bool jump = false, bool pad = false) {
    float move = 0;
    bool down = false;
    assert(UpdatePlayerMovement(p, map, 1.0f / 120, cfg,
        0, false, jump, 0, false, pad, false, false, {}, move, down) == PlayerUpdateResult::Normal);
}

int main() {
#ifndef GAMEPLAY_STANDALONE_TEST
    assert(SDL_Init(SDL_INIT_EVENTS));
#endif
    TileMap map;
    map.resize(32, 32);
    MovementConfig legacy, fixed;
    fixed.fixJumpCancellation = true;
    // Simulate a spring/bumper or knockback followed by a jump press/release.
    Player a;
    a.x = a.y = 400;
    a.externalVerticalImpulse(-1800);
    Player b = a;
    step(a, map, legacy, true);
    step(b, map, fixed, true);
    step(a, map, legacy);
    step(b, map, fixed);
    assert(a.vy > -legacy.jumpCutSpeed);
    assert(b.vy < -1700 && !b.jumpAscent);
    // Without input, a non-jump launch should use ordinary gravity, not the
    // extra short-hop gravity. Default behavior is intentionally unchanged.
    a = b = Player{};
    a.x = a.y = b.x = b.y = 400;
    a.externalVerticalImpulse(-1000);
    b.externalVerticalImpulse(-1000);
    step(a, map, legacy);
    step(b, map, fixed);
    assert(a.vy > b.vy);
    assert(std::fabs(b.vy - (-1000 + fixed.gravityGround / 120)) < 0.02f);
    // Real ground jumps still support normal variable jump height, for both
    // touch and gamepad inputs (the same combined input path as the keyboard).
    for (bool pad : {false, true}) {
        a = b = Player{};
        a.x = a.y = b.x = b.y = 400;
        a.onGround = b.onGround = true;
        step(a, map, legacy, !pad, pad);
        step(b, map, fixed, !pad, pad);
        assert(a.jumpAscent && b.jumpAscent && a.vy == b.vy);
        step(a, map, legacy);
        step(b, map, fixed);
        assert(a.vy == b.vy && b.vy > -fixed.jumpCutSpeed);
        assert(b.jumpAscent);
    }
    // A real jump followed by an external launch cannot carry stale eligibility.
    assert(Bumper::bounce(b, map, b.y, -1200));
    assert(!b.jumpAscent);
    b.jumpWasDown = true;
    step(b, map, fixed);
    assert(b.vy < -1150);
    // Buffered tap on landing remains a short jump, even with no held input.
    b = Player{};
    b.x = b.y = 400;
    b.onGround = true;
    b.jumpBufferTime = 0.1f;
    step(b, map, fixed);
    assert(b.jumpAscent && b.vy > -fixed.jumpCutSpeed && b.vy < 0);
    // At the apex, the jump source expires.
    b.vy = 0;
    step(b, map, fixed);
    assert(!b.jumpAscent);
#ifndef GAMEPLAY_STANDALONE_TEST
    SDL_Quit();
#endif
}
