#include "playerbot/PullbackTrail.h"
#include <cstdlib>
#include <iostream>

struct Point { float x = 0, y = 0, z = 0; };
static int checks = 0;
static void require(bool value)
{
    if (++checks && !value) { std::cerr << "failed check " << checks << '\n'; std::exit(1); }
}
static bool same(Point a, Point b)
{ return a.x == b.x && a.y == b.y && a.z == b.z; }

int main()
{
    ai::PullbackTrail<Point> trail;
    std::vector<Point> route;
    // A pull fires halfway through the second leg of an L. Preserve its corner,
    // but never reverse through the unwalked remaining approach or target.
    trail.Begin({0,0,0});
    trail.Observe(1, {{0,0,0},{10,0,0},{10,10,0},{20,10,0}}, 0);
    trail.Finish({10,4,0});
    require(trail.Size() == 3);
    require(trail.ReturnPath({10,4,0}, route) && same(route[1], {10,0,0}));
    require(route.size() == 3 && same(route.back(), {0,0,0})); // One continuous reverse spline.
    // Movement interrupted mid-return must resume the same leg, never jump home.
    require(trail.ReturnPath({10,2,0}, route) && same(route[1], {10,0,0}));
    require(trail.ReturnPath({10,0,0}, route) && same(route[1], {0,0,0}));
    require(!trail.ReturnPath({0,0,0}, route));

    // Chase replans after traversing a corner between AI ticks. Its new start
    // proves the passed prefix of the cached old spline; preserve both corners.
    trail.Begin({0,0,0});
    trail.Observe(2, {{0,0,0},{10,0,0},{10,10,0}}, 0);
    trail.Observe(3, {{10,4,0},{14,4,0},{14,14,0}}, 0);
    trail.Finish({14,8,0});
    require(trail.ReturnPath({14,8,0}, route) && same(route[1], {14,4,0}));
    require(route.size() == 5 && same(route.back(), {0,0,0}));
    require(trail.ReturnPath({14,4,0}, route) && same(route[1], {10,4,0}));
    require(trail.ReturnPath({10,4,0}, route) && same(route[1], {10,0,0}));
    require(trail.ReturnPath({10,0,0}, route) && same(route[1], {0,0,0}));

    // An interrupted full return can already have passed several corners.
    trail.Begin({0,0,0});
    trail.Observe(30, {{0,0,0},{10,0,0},{10,10,0}}, 1);
    trail.Finish({10,8,0});
    require(trail.ReturnPath({10,8,0}, route) && route.size() == 3);
    require(trail.ReturnPath({5,0,0}, route) && route.size() == 2 && same(route.back(), {0,0,0}));
    require(!trail.ReturnPath({5,5,0}, route)); // An external displacement is not the recorded route.

    // A naturally finished spline's raw index is last-1. Finish records its
    // actual final position as well, without extrapolation past the destination.
    trail.Begin({0,0,0});
    trail.Observe(4, {{0,0,0},{0,4,2},{4,4,2}}, 1);
    trail.Finish({4,4,2});
    require(trail.ReturnPath({4,4,2}, route) && same(route[1], {0,4,2}));
    require(trail.ReturnPath({0,4,2}, route) && same(route[1], {0,0,0}));

    // Missing movement/teleport must not turn a gap into a claimed walked line.
    trail.Begin({0,0,0});
    trail.Observe(5, {{0,0,0},{10,0,0}}, 0);
    trail.Observe(6, {{20,20,0},{20,30,0}}, 0);
    trail.Finish({20,25,0});
    require(trail.ReturnPath({20,25,0}, route) && same(route[1], {20,20,0}));
    require(!trail.ReturnPath({20,20,0}, route));

    // Commands are isolated, including a new command with no approach movement.
    trail.Begin({7,8,9});
    trail.Finish({7,8,9});
    require(!trail.ReturnPath({7,8,9}, route));
    trail.Clear();
    require(trail.Size() == 0);
    trail.Begin({0,0,0});
    trail.Observe(60, {{10,10,0},{10,20,0}}, 0); // Movement before the first observed chase.
    trail.Finish({10,15,0});
    require(trail.ReturnPath({10,15,0}, route) && same(route.back(), {10,10,0}));
    require(!trail.ReturnPath({10,10,0}, route));
    std::vector<Point> many;
    for (std::size_t i = 0; i < trail.MaxPoints + 200; ++i) many.push_back({float(i),0,0});
    trail.Begin(many.front());
    trail.Observe(7, many, many.size()-1);
    require(trail.Size() <= trail.MaxPoints);
    trail.Finish(many.back());
    require(trail.Size() <= trail.MaxPoints);
    std::cout << "PASS " << checks << " pullback trail checks\n";
}
