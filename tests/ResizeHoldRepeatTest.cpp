#include "ResizeHoldRepeat.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
int main() {
    ResizeHoldRepeat hold;
    assert(hold.poll(1000)==0);
    hold.start(1000);
    assert(hold.poll(1349)==0);
    assert(hold.poll(1350)==1);
    assert(hold.poll(1416)==0);
    assert(hold.poll(1417)==1);
    assert(hold.poll(1417)==0);
    assert(hold.poll(2349)==13); // 15 total in the first repeating second
    assert(hold.poll(3349)==15);
    hold.cancel();
    assert(hold.poll(10000)==0);
    hold.start(10000);
    int repeats=0;
    for (unsigned t=10000;t<11350;t+=7) repeats+=hold.poll(t);
    repeats+=hold.poll(11349);
    assert(repeats==15);
    assert(hold.poll(900000)==400);
    hold.cancel();
    hold.start(900001);
    assert(hold.poll(900350)==0);
    assert(hold.poll(900351)==1);
}
