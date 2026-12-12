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
    check(facing.totalCoverage >= 6);
    check(!RequiresBackward(right, facing.orientation));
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
        check(!RequiresBackward(path, facing.orientation));
    }
    facing = ChooseFacing(back, ahead, 0);
    // Facing all three enemies would require backing up. Sideways coverage
    // loses one enemy but is the only admitted way to retain this route.
    check(facing.minimumCoverage == 2);
    check(!RequiresBackward(back, facing.orientation));
    check(RequiresBackward(back, 0));

    // Carry old mobs while advancing to a new pack: equal coverage must choose
    // a running lateral facing rather than preserve a slow backward-facing turn-zero.
    std::vector<Point> const forward{{0, 0, 0}, {2, 0, 0}};
    facing = ChooseFacing(forward, {{-2, 0, 0}}, Pi);
    check(facing.minimumCoverage == 1);
    check(!RequiresBackward(forward, facing.orientation));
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

    // No attackers must not preserve an initial or preferred facing that backs up.
    facing = ChooseFacing(back, {}, 0);
    check(!RequiresBackward(back, facing.orientation));
    facing = ChooseFacing(back, {}, Pi, &preferred);
    check(!RequiresBackward(back, facing.orientation));
    check(std::fabs(std::cos(facing.orientation)) < 0.0001f);

    // The no-backward rule applies before coverage, for every straight heading.
    for (unsigned direction = 0; direction < 8; ++direction)
        for (unsigned initial = 0; initial < 8; ++initial)
        {
            float const heading = float(direction) * Pi / 4.0f;
            std::vector<Point> const route{{0, 0, 0}, {2 * std::cos(heading), 2 * std::sin(heading), 0}};
            float const orientation = float(initial) * Pi / 4.0f;
            for (auto const& threats : {std::vector<Point>(), ahead, packs})
                check(!RequiresBackward(route, ChooseFacing(route, threats, orientation).orientation));
        }

    // A bend with a common forward half-plane keeps a legal fixed preference.
    std::vector<Point> const turn{{0, 0, 0}, {2, 0, 0}, {2, 2, 0}};
    check(!RequiresBackward(turn, ChooseFacing(turn, ahead, Pi).orientation));
    check(!RequiresBackward(turn, ChooseFacing(turn, {}, Pi).orientation));

    // A complete square has no fixed facing that permits all four legs. Begin
    // forward on the first moving leg; the shared core turns with later segments.
    std::vector<Point> const loop{{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}, {0, 0, 0}};
    for (auto const& threats : {std::vector<Point>(), ahead})
    {
        facing = ChooseFacing(loop, threats, Pi);
        check(Turn(facing.orientation, 0) < 0.0001f);
        check(!RequiresBackward(forward, facing.orientation));
        check(RequiresBackward(loop, facing.orientation));
    }
    std::vector<Point> const repeatedStart{{0, 0, 0}, {0, 0, 0}, {0, 2, 0}, {-2, 2, 0}, {-2, 0, 0}, {0, 0, 0}};
    facing = ChooseFacing(repeatedStart, ahead, Pi);
    check(Turn(facing.orientation, Pi * 0.5f) < 0.0001f);

    // Prefix follows a bend and samples its arclength midpoint, with no corner cutting.
    std::vector<Point> const bent{{0, 0, 0}, {1, 0, 0}, {1, 3, 0}};
    auto const prefix = ShortPrefix(bent, 2.0f);
    check(prefix.size() == 3);
    check(std::fabs(prefix.back().x - 1) < 0.0001f && std::fabs(prefix.back().y - 1) < 0.0001f);
    check(std::fabs(PathLength(prefix) - 2) < 0.0001f);
    auto const samples = Samples(prefix);
    check(std::fabs(samples[1].x - 1) < 0.0001f && std::fabs(samples[1].y) < 0.0001f);
    check(PathLength(ShortPrefix(bent)) <= 5.0f);
    check(std::fabs(PathLength(ShortPrefix(bent)) - 4.0f) < 0.0001f);
    check(ShortPrefix(bent, 0).empty());
    check(ShortPrefix(std::vector<Point>{{0, 0, 0}, {0, 0, 0}}).empty());

    // Default side steps truncate long routes at five yards along the checked
    // bends. Even a caller requesting a larger limit cannot exceed that cap.
    std::vector<Point> const longRoute{{0, 0, 0}, {3, 0, 0}, {3, 9, 0}};
    auto const defaultStep = ShortPrefix(longRoute);
    check(defaultStep.size() == 3);
    check(PathLength(defaultStep) <= 5.0f);
    check(std::fabs(PathLength(defaultStep) - 5.0f) < 0.0001f);
    check(std::fabs(defaultStep.back().x - 3) < 0.0001f && std::fabs(defaultStep.back().y - 2) < 0.0001f);
    check(std::fabs(PathLength(ShortPrefix(longRoute, 20.0f)) - 5.0f) < 0.0001f);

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
    // Warriors and bears require a new post-arrival cast even with secured
    // threat. White swings/periodic increases cannot change the cast sequence.
    state = State();
    state.spline = 20;
    check(Advance(state, {20, false, false, true, true}, 100, true, true) == Progress::Moving);
    check(Advance(state, {20, true, true, false, true}, 100, true, true) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, true, true) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, true, true) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 100, true, false) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 101, true, false) == Progress::Threat);
    check(Advance(state, {20, true, true, false, true}, 101, true, true) == Progress::Ready);

    // Protection paladins can immediately begin the next small step on secured
    // threat, without a new cast and without a compulsory stationary update.
    state = State();
    state.spline = 21;
    check(Advance(state, {21, false, false, true, true}, 100, false, true) == Progress::Moving);
    check(Advance(state, {21, true, true, false, true}, 100, false, true) == Progress::Ready);
    check(!state.spline && !state.needsThreat);
    state.spline = 22;
    check(Advance(state, {22, true, true, false, true}, 100, false, false) == Progress::Threat);
    check(Advance(state, {22, true, true, false, true}, 101, false, false) == Progress::Threat);
    check(Advance(state, {22, true, true, false, true}, 101, false, true) == Progress::Ready);

    // Secured threat never takes movement from a higher owner. A continuous
    // step can resume when control returns, without paying an unused cast beat.
    state = State();
    state.spline = 23;
    check(Advance(state, {23, true, true, false, false}, 100, false, true) == Progress::Threat);
    check(Advance(state, {24, false, false, false, false}, 101, false, true) == Progress::Threat);
    check(Advance(state, {24, true, true, false, true}, 101, false, true) == Progress::Ready);
    check(!state.threatDeferred);

    // No living carried enemy requires no threat beat, for any tank. If a
    // living enemy is acquired while waiting, the fresh-cast rule applies again.
    state = State();
    state.needsThreat = true;
    state.threatSequence = 100;
    check(Advance(state, {}, 100, false, true) == Progress::Ready);
    state.needsThreat = true;
    check(Advance(state, {}, 100, true, true) == Progress::Threat);
    check(Advance(state, {}, 101, true, true) == Progress::Ready);
    std::cout << "TankCarryPolicy: " << checks << " checks passed\n";
}
