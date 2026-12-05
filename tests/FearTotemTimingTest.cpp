#include "playerbot/FearTotemTiming.h"
#include <cassert>

int main()
{
    using ai::feartotem::Plan;
    // Nightbane: a 2.5s cast, an immediate initial pulse, then 3s pulses.
    auto shortCast=Plan(2500,3000,false,0);
    assert(shortCast.wait==0 && shortCast.breakDelay==500 && !shortCast.keepExisting);
    // Late observation cannot be repaired by repeatedly restarting the pulse.
    auto late=Plan(700,3000,false,0);
    assert(late.wait==0 && late.breakDelay==2300);
    // Longer casts leave time to align the next pulse just after application.
    auto longCast=Plan(5000,3000,false,0);
    assert(longCast.wait==2100 && longCast.breakDelay==100);
    assert(Plan(2900,3000,false,0).wait==0);
    // Keep a live totem whose next (or subsequent) pulse beats a replacement.
    assert(Plan(2500,3000,true,2700).keepExisting);
    assert(Plan(5000,3000,true,2150).keepExisting);
    assert(!Plan(5000,3000,true,2000).keepExisting);
    assert(!Plan(2500,3000,true,2000).keepExisting);
    assert(!Plan(2500,3000,true,2500).keepExisting);
    // Bad data must never cause a modulo-by-zero or a repeated summon.
    assert(Plan(2500,0,false,0).keepExisting);
}
