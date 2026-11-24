#include "playerbot/TankCarryPolicy.h"
#include <cassert>
#include <iostream>

using namespace ai::tankcarry;

int main()
{
    unsigned checks = 0;
    auto check = [&](bool result) { assert(result); ++checks; };
    std::vector<Point> const right{{0, 0, 0}, {0, 2, 0}};
    std::vector<Point> const left{{0, 0, 0}, {0, -2, 0}};
    std::vector<Point> const back{{0, 0, 0}, {-2, 0, 0}};

    // New and old packs on opposite sides: choose one facing over the whole short step.
    std::vector<Point> const packs{{-5, 0, 0}, {-5, 0.5f, 0}, {5, 0, 0}, {5, 0.5f, 0}};
    Facing facing = ChooseFacing(right, packs, 0);
    check(facing.minimumCoverage >= 2);
    check(facing.totalCoverage >= 8);
    for (Point const& sample : Samples(right))
    {
        std::size_t covered = 0;
        for (Point const& enemy : packs) if (InFront(sample, enemy, facing.orientation)) ++covered;
        check(covered >= facing.minimumCoverage);
    }

    // Lateral movement retains a useful current facing and uses run rather than back speed.
    std::vector<Point> const ahead{{6, 0, 0}, {6, 1, 0}, {6, -1, 0}};
    for (auto const& path : {right, left})
    {
        facing = ChooseFacing(path, ahead, 0);
        check(facing.minimumCoverage == ahead.size());
        check(Turn(facing.orientation, 0) < 0.0001f);
        check(!facing.backward);
    }
    facing = ChooseFacing(back, ahead, 0);
    check(facing.minimumCoverage == ahead.size());
    check(facing.backward);
    check(RequiresBackward(back, 0));

    // Carry old mobs while advancing to a new pack: equal coverage must choose
    // a running lateral facing rather than preserve a slow backward-facing turn-zero.
    std::vector<Point> const forward{{0, 0, 0}, {2, 0, 0}};
    facing = ChooseFacing(forward, {{-2, 0, 0}}, Pi);
    check(facing.minimumCoverage == 1);
    check(!facing.backward);
    check(std::fabs(std::cos(facing.orientation)) < 0.0001f);

    // Angles spanning zero share a small forward arc, not a spurious half-turn.
    std::vector<Point> const acrossZero{{10, 0.1f, 0}, {10, -0.1f, 0}};
    facing = ChooseFacing(right, acrossZero, 2 * Pi - 0.02f);
    check(facing.minimumCoverage == 2);
    check(Turn(facing.orientation, 0) < 0.0001f);
    check(Turn(0.01f, 2 * Pi - 0.01f) < 0.021f);
    check(Normalize(-0.1f) > 6.0f);

    // No threat preserves facing unless a valid preferred target supplies an anchor.
    facing = ChooseFacing(right, {}, 0.3f);
    check(Turn(facing.orientation, 0.3f) < 0.0001f);
    Point const preferred{10, 1, 0};
    facing = ChooseFacing(right, {}, Pi, &preferred);
    check(Turn(facing.orientation, 0) < 0.0001f);

    // Prefix follows a bend and samples its arclength midpoint, with no corner cutting.
    std::vector<Point> const bent{{0, 0, 0}, {1, 0, 0}, {1, 3, 0}};
    auto const prefix = ShortPrefix(bent);
    check(prefix.size() == 3);
    check(std::fabs(prefix.back().x - 1) < 0.0001f && std::fabs(prefix.back().y - 1) < 0.0001f);
    check(std::fabs(PathLength(prefix) - 2) < 0.0001f);
    auto const samples = Samples(prefix);
    check(std::fabs(samples[1].x - 1) < 0.0001f && std::fabs(samples[1].y) < 0.0001f);
    check(ShortPrefix(bent, 20).size() == prefix.size());
    check(ShortPrefix(bent, 0).empty());
    check(ShortPrefix(std::vector<Point>{{0, 0, 0}, {0, 0, 0}}).empty());

    // A cast during movement is not the post-arrival threat beat.
    State state;
    state.spline = 7;
    check(Advance(state, {7, false, false, true, true}, 11) == Progress::Moving);
    check(!state.needsThreat);
    check(Advance(state, {7, true, true, false, true}, 11) == Progress::Threat);
    check(state.needsThreat && state.threatSequence == 11 && !state.spline);
    check(Advance(state, {7, true, true, false, true}, 11) == Progress::Threat);
    check(Advance(state, {7, true, true, false, true}, 12) == Progress::Ready);
    check(!state.needsThreat);

    // Higher-owner movement cancels only our state; interruption is not arrival.
    state.spline = 8;
    check(Advance(state, {9, false, false, false, false}, 20) == Progress::Ready);
    check(!state.spline && !state.needsThreat);
    state.spline = 10;
    check(Advance(state, {10, true, false, false, true}, 21) == Progress::Ready);
    check(!state.needsThreat);
    state.spline = 11;
    check(Advance(state, {11, false, false, false, false}, 21) == Progress::Ready);
    check(!state.spline);

    // Threat casts under a higher owner do not release a waiting step after control returns.
    state.spline = 12;
    check(Advance(state, {12, true, true, false, true}, 30) == Progress::Threat);
    check(Advance(state, {13, false, false, false, false}, 31) == Progress::Threat);
    check(Advance(state, {13, true, true, false, true}, 32) == Progress::Threat);
    check(state.threatSequence == 32);
    check(Advance(state, {13, true, true, false, true}, 32) == Progress::Threat);
    check(Advance(state, {13, true, true, false, true}, 33) == Progress::Ready);

    // Sequence wrap is a new cast too; equality rather than ordering is intentional.
    state.needsThreat = true;
    state.threatSequence = 0xffffffffu;
    check(Advance(state, {}, 0) == Progress::Ready);
    check(Advance(state, {}, 0) == Progress::Ready);
    // Long-cooldown tanks can renew threat through ongoing native damage instead
    // of a fresh cast, but neither signal permits leaving an unsecured pack.
    state = State();
    state.spline = 20;
    check(Advance(state, {20, false, false, true, true}, 100, true, true) == Progress::Moving);
    check(Advance(state, {20, true, true, false, true}, 100, true, true) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, false, true) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, true, false) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 101, false, false) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, true, true) == Progress::Ready);
    state.needsThreat = true;
    state.threatSequence = 100;
    check(Advance(state, {21, false, false, false, false}, 100, true, true) == Progress::Threat);
    check(Advance(state, {21, true, true, false, true}, 100, true, true) == Progress::Threat);
    check(Advance(state, {21, true, true, false, true}, 100, false, true) == Progress::Threat);
    check(Advance(state, {21, true, true, false, true}, 100, true, true) == Progress::Ready);
    std::cout << "TankCarryPolicy: " << checks << " checks passed\n";
}
