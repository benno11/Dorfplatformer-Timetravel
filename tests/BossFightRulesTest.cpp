#include "BossFightRules.h"
#include <iostream>
#include <stdexcept>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    using namespace BossFightRules;
    require(world5Health == 20, "World 5 needs 20 health");
    require(harmlessContact(5, false) && contactAttacksFromAllDirections(5, false),
        "World 5 contact must attack the boss from any direction without hurting the player");
    require(!harmlessContact(4, false) && !harmlessContact(7, false) &&
        !harmlessContact(5, true), "Do not waive damage for other or secret bosses");
    require(!contactAttacksFromAllDirections(4, false) && !contactAttacksFromAllDirections(7, false),
        "Other bosses retain their directional attack rules");
    require(restoreWorld5Health(4, 4) == 20 && restoreWorld5Health(2, 4) == 18 &&
        restoreWorld5Health(0, 4) == 0 && restoreWorld5Health(13, 20) == 13,
        "Resume old World 5 saves without undoing previous hits or reviving a defeated boss");
    require(flashingImmune(4, false, 3.f, 0.f) && flashingImmune(4, false, 0.f, .18f),
        "World 4 must be immune during both flash effects");
    require(!flashingImmune(4, false, 0.f, 0.f) &&
        !flashingImmune(5, false, 3.f, .18f) &&
        !flashingImmune(4, true, 3.f, .18f),
        "Immunity ends with the flash and applies only to World 4");
    require(mainFinalBoss(7, false) && !mainFinalBoss(7, true) &&
        !mainFinalBoss(6, false), "Only the main ending profile uses offscreen flight");

    constexpr BossTeleport::Bounds view{96.f, 32.f, 496.f, 232.f};
    constexpr float halfW = 28.f, halfH = 40.f;
    int samples = 0;
    auto random = [&] { ++samples; return samples == 1 ? .25f : .75f; };
    auto flight = advanceFinalFlight(FinalFlight{{0,0},0,false}, view, halfW, halfH, .016f, random);
    require(flight.entered && flight.center.x == 210.f && flight.center.y - halfH > view.bottom &&
        flight.vy == -finalSpeed && samples == 1, "Entry is random and fully below the screen");
    flight = advanceFinalFlight(flight, view, halfW, halfH, .25f, random);
    require(flight.center.y == 193.f && flight.center.x == 210.f && samples == 1,
        "The boss rises vertically without teleporting at the lower screen edge");
    knockDown(flight.vy);
    flight = advanceFinalFlight(flight, view, halfW, halfH, .2f, random);
    require(flight.center.y == 257.f && flight.vy == finalSpeed && samples == 1,
        "A hit reverses the boss downward, without teleporting while still visible");
    flight = advanceFinalFlight(flight, view, halfW, halfH, .1f, random);
    require(flight.center.y - halfH > view.bottom && flight.center.x == 382.f &&
        flight.vy == -finalSpeed && samples == 2, "Fully offscreen below: restart at a new random X");
    flight = {{240.f, view.top - halfH + 1.f}, -finalSpeed, true};
    flight = advanceFinalFlight(flight, view, halfW, halfH, .001f, random);
    require(flight.center.y < view.top && samples == 2, "Do not teleport while any sprite remains visible");
    flight = advanceFinalFlight(flight, view, halfW, halfH, .01f, random);
    require(flight.center.y - halfH > view.bottom && flight.vy == -finalSpeed && samples == 3,
        "Fully offscreen above: teleport below");
    const auto size = finalSpriteSize(28, 40);
    require(size.w == 56 && size.h == 80, "Flight bounds match scaled visible sprite");
    std::cout << "Boss fight rule tests passed\n";
}
