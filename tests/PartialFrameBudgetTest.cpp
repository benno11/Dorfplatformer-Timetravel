#include "PartialFrameBudget.h"
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace PartialFrameBudget;
static void require(bool ok) {
    if (!ok) throw std::runtime_error("Partial frame deadline regression");
}
int main() {
    require(workInterval(0) == workInterval(fallbackInterval));
    require(workInterval(1000000000ULL/30) == 1000000000ULL/30 - maxPresentReserve);
    require(workInterval(1000000) == 875000);

    Tick now = 100;
    int samples = 0;
    const auto clock = [&] { ++samples; return now; };
    Deadline ordinary(false, now, 1000000);
    now += 100000000;
    require(ordinary.allow(clock) && !ordinary.truncated() && samples == 0);

    const Tick started = now;
    Deadline experimental(true, started, 1000000);
    now = started + workInterval(1000000) - 1;
    require(experimental.allow(clock) && !experimental.truncated());
    ++now;
    require(!experimental.allow(clock) && experimental.truncated());
    const int afterCutoff = samples;
    now = started; // Once cut off, later stages cannot restart the same frame.
    require(!experimental.allow(clock) && samples == afterCutoff);

    Deadline next(true, now, 1000000);
    require(next.allow(clock) && !next.truncated());
    // Simulate layers with a fake clock: a timed-out tile loop must not
    // admit later optional particles or HUD, but may still present its prefix.
    std::vector<int> drawn;
    for (int tile=0; tile<10 && next.allow(clock); ++tile) {
        drawn.push_back(tile);
        now += 300000;
    }
    if (next.allow(clock)) drawn.push_back(100); // later effect
    if (next.allow(clock)) drawn.push_back(200); // optional HUD
    drawn.push_back(999); // mandatory finalization/present
    require(next.truncated() && drawn == std::vector<int>({0,1,2,999}));
    std::cout << "Partial frame deadlines, opt-out, latching and mandatory present passed\n";
}
