#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace ai { namespace combatcooldowns { namespace policy {
    enum class Kind { Ordinary, MinorRelief, MajorRelief, Immunity, Reset, Burst, Resource };
    struct Skill
    {
        Kind kind = Kind::Ordinary;
        // Estimates for effects that cannot be reduced to a single DBC percent
        // (crit, energy, summons). Direct percent/haste effects use native data.
        double gain = 0.0;
        unsigned attacks = 0; // Consumed by attacks rather than a timed buff.
        bool group = false;
    };
    inline Skill Classify(std::string const& name)
    {
        if (name == "feign death" || name == "fade") return {Kind::MinorRelief};
        if (name == "soulshatter" || name == "invisibility" || name == "vanish") return {Kind::MajorRelief};
        if (name == "ice block") return {Kind::Immunity};
        if (name == "cold snap" || name == "readiness" || name == "preparation") return {Kind::Reset};
        if (name == "shadowfiend" || name == "innervate" || name == "evocation"
            || name == "shamanistic rage" || name == "inner focus"
            || name == "nature's swiftness") return {Kind::Resource};
        if (name == "bloodlust" || name == "heroism") return {Kind::Burst, .30, 0, true};
        if (name == "arcane power" || name == "icy veins" || name == "rapid fire"
            || name == "bestial wrath" || name == "death wish" || name == "avenging wrath"
            || name == "blade flurry" || name == "blood fury" || name == "berserking")
            return {Kind::Burst, .20};
        if (name == "combustion") return {Kind::Burst, .20, 3};
        if (name == "presence of mind") return {Kind::Burst, 1.0, 1};
        if (name == "cold blood") return {Kind::Burst, .50, 1};
        if (name == "elemental mastery") return {Kind::Burst, .50, 1};
        if (name == "adrenaline rush") return {Kind::Burst, .50};
        if (name == "recklessness") return {Kind::Burst, .50};
        if (name == "sweeping strikes") return {Kind::Burst, .50, 5};
        if (name == "summon water elemental" || name == "fire elemental totem"
            || name == "force of nature" || name == "summon infernal" || name == "inferno")
            return {Kind::Burst, .25};
        return {};
    }

    struct Fight
    {
        double health = 0, teamDps = 0, ownDps = 0;
        double mine = 0, tank = 0, ownTps = 0, tankTps = 0;
        double hold = 1.0, action = 1.5, nextThreat = 0;
        double residualDps = 0, residualTps = 0;
        bool controlled = true;
        bool paused = false;
        bool valid = false;
    };
    inline double Ceiling(Fight const& f, double tankThreat)
    {
        return f.hold * tankThreat;
    }
    struct Forecast
    {
        double remaining = 0, ownDamage = 0, margin = 0, deficit = 0;
        double hit = std::numeric_limits<double>::infinity();
    };
    struct Rates
    {
        std::uint32_t at = 0;
        double health = 0, mine = 0, tank = 0;
        double damage = 0, periodic = 0, previousDamage = 0, previousPeriodic = 0;
        double dps = 0, dots = 0, tps = 0, tankTps = 0, teamDps = 0;
        bool sampled = false;
    };
    inline Fight Observe(Fight f, Rates& t, std::uint32_t now)
    {
        if (t.at && std::uint32_t(now-t.at)>=2000)
        {
            double const dt=std::uint32_t(now-t.at)/1000.0;
            double const damage=std::max(0.0,t.damage-t.previousDamage);
            bool const rebased=f.health>t.health || f.mine<t.mine || f.tank<t.tank;
            if (!rebased)
            {
                double const team=(t.health-f.health)/dt;
                bool const holding=f.controlled && f.mine>=Ceiling(f, f.tank);
                if (team>0 || !holding)
                    t.teamDps=team+((holding || f.paused) ? std::max(0.0,t.dps-damage/dt) : 0);
                if (damage>0 && !holding && !f.paused)
                {
                    t.dps=damage/dt;
                }
                t.dots=std::max(0.0,t.periodic-t.previousPeriodic)/dt;
                if (f.mine>t.mine && !holding && !f.paused) t.tps=(f.mine-t.mine)/dt;
                t.tankTps=std::max(0.0,(f.tank-t.tank)/dt);
                t.sampled=t.teamDps>0;
            }
        }
        if (!t.at || std::uint32_t(now-t.at)>=2000)
        {
            t.at=now;t.health=f.health;t.mine=f.mine;t.tank=f.tank;
            t.previousDamage=t.damage;t.previousPeriodic=t.periodic;
        }
        f.teamDps=t.teamDps;f.ownDps=std::min(t.dps,t.teamDps);
        f.ownTps=t.tps;f.tankTps=t.tankTps;
        f.residualDps=std::min(f.ownDps,t.dots);
        f.residualTps=t.dps>0 ? t.tps*f.residualDps/t.dps : 0;
        f.valid=t.sampled && f.teamDps>0 && (!f.controlled || f.ownDps<=0 || f.ownTps>0);
        return f;
    }
    inline Forecast Predict(Fight const& f)
    {
        Forecast p;
        if (!f.valid || f.health <= 0 || f.teamDps <= 0) return p;
        p.remaining = f.health / f.teamDps;
        p.ownDamage = f.ownDps * p.remaining;
        p.margin = Ceiling(f, f.tank) - f.mine;
        if (!f.controlled) return p;
        double const slope = f.ownTps - f.hold * f.tankTps;
        p.deficit = std::max(0.0, slope * p.remaining - p.margin);
        if (p.margin <= 0) p.hit = 0;
        else if (slope > 0) p.hit = p.margin / slope;
        return p;
    }

    // Exact integration of a constant-rate segment, including ordinary threat
    // waiting at the ceiling. Other members continue doing damage while we wait.
    struct Segment { double seconds = 0, health = 0, mine = 0, tank = 0, damage = 0; };
    inline Segment Advance(Fight const& f, double seconds, double scale = 1.0, bool pause = false)
    {
        Segment out;
        out.health = f.health; out.mine = f.mine; out.tank = f.tank;
        double const d = pause ? f.residualDps : f.ownDps * scale;
        double const q = pause ? f.residualTps : f.ownTps * scale;
        double const residualD=std::min(d,f.residualDps);
        double const residualQ=std::min(q,f.residualTps);
        double const others = std::max(0.0, f.teamDps - f.ownDps);
        auto part = [&](double t, double fraction)
        {
            double const dealt=residualD+(d-residualD)*fraction;
            double const threat=residualQ+(q-residualQ)*fraction;
            double const rate = others + dealt;
            if (rate > 0) t = std::min(t, out.health / rate);
            t = std::max(0.0, t);
            out.health = std::max(0.0, out.health - rate * t);
            out.damage += dealt * t;
            out.mine += threat * t;
            out.tank += f.tankTps * t;
            out.seconds += t;
        };
        if (!f.controlled || pause || q <= 0) { part(seconds, 1); return out; }
        double const tankRate = f.hold * f.tankTps;
        double const margin = Ceiling(f, f.tank) - f.mine;
        if (margin < 0 && tankRate > residualQ)
        {
            part(std::min(seconds, -margin / (tankRate-residualQ)), 0);
            if (out.seconds >= seconds || out.health <= 0) return out;
        }
        else if (margin < 0) { part(seconds, 0); return out; }
        double const room = std::max(0.0, Ceiling(f, out.tank) - out.mine);
        double const full = q > tankRate ? room / (q - tankRate) : seconds;
        part(std::min(seconds - out.seconds, full), 1);
        if (out.health > 0 && out.seconds < seconds)
            part(seconds - out.seconds, q>residualQ
                ?std::max(0.0,std::min(1.0,(tankRate-residualQ)/(q-residualQ))):0.0);
        return out;
    }
    inline Fight After(Fight f, Segment const& s)
    { f.health=s.health; f.mine=s.mine; f.tank=s.tank; return f; }
    inline double Finish(Fight const& f)
    {
        if (f.health <= 0) return 0;
        // No arbitrary fight-length cutoff. Zero progress is explicitly infinite.
        double const others = std::max(0.0, f.teamDps - f.ownDps);
        double const residualD=std::min(f.ownDps,f.residualDps);
        double const residualQ=std::min(f.ownTps,f.residualTps);
        double const available=f.hold*f.tankTps-residualQ;
        double const fraction = !f.controlled || f.ownTps<=0 ? 1.0
            : (f.ownTps>residualQ?std::max(0.0,std::min(1.0,available/(f.ownTps-residualQ))):0.0);
        double const floor = others + residualD+(f.ownDps-residualD)*fraction;
        double const catchup=f.controlled && available>0
            ? std::max(0.0,(f.mine-Ceiling(f, f.tank))/available) : 0;
        double const horizon = catchup + (floor > 0 ? f.health / floor + f.action :
            (f.teamDps > 0 ? f.health / f.teamDps + f.action : 0));
        Segment const end = Advance(f, horizon);
        return end.health <= .001 ? end.seconds : std::numeric_limits<double>::infinity();
    }
    struct Relief
    {
        bool available = false;
        double keep = 1.0, delay = 0, cost = 0;
    };
    // Compare preserving a major against spending it just before the next ceiling.
    // A large deficit alone is insufficient if the target dies during the action.
    inline bool ReliefDue(Fight const& f, Relief const& r)
    {
        Forecast const p = Predict(f);
        if (!f.valid || !f.controlled || !r.available || r.keep >= 1
            || p.deficit <= 0 || p.remaining <= r.delay + r.cost) return false;
        if (p.hit > r.delay + f.action) return false;
        Segment const wait = Advance(f, r.delay + r.cost, 1.0, true);
        Fight after = After(f, wait);
        after.mine *= std::max(0.0, r.keep);
        double const spent = wait.seconds + Finish(after);
        return spent + .05 < Finish(f);
    }
    struct Burst
    {
        double gain = 0, duration = 0, cost = 0;
        bool group = false;
        double window = std::numeric_limits<double>::infinity();
    };

    // A short buff still needs 15 seconds of uninterrupted work. Only its
    // real duration gets the damage multiplier. Never count a future threat drop.
    inline bool BurstAllowed(Fight const& f, Burst const& b)
    {
        if (!f.valid || f.paused || b.gain <= 0 || b.duration <= 0 || f.teamDps <= 0) return false;
        double const horizon = std::max(15.0, b.duration);
        if (b.cost + horizon > b.window) return false;
        double const boostedDps = b.group ? f.teamDps : f.ownDps;
        if (boostedDps <= 0 || boostedDps * b.gain * b.duration <=
            std::max(0.0, f.ownDps - f.residualDps) * b.cost) return false;
        Fight const active = After(f, Advance(f, b.cost, 1.0, true));
        if (active.health < f.teamDps * horizon + boostedDps * b.gain * b.duration) return false;
        if (!f.controlled) return true;
        if (f.tank <= 0 || (f.ownDps > 0 && f.ownTps <= 0)) return false;
        double const scale = 1.0 + b.gain;
        double const first = std::max(f.nextThreat, f.ownTps * f.action) * scale;
        double const margin = Ceiling(active, active.tank) - active.mine;
        double const slope = f.hold * f.tankTps - f.ownTps;
        double const end = margin + (slope - f.ownTps * b.gain) * b.duration;
        return margin > first && end > 0 && end + slope * (horizon - b.duration) > 0;
    }

    inline bool ReliefBeforeBurst(Fight const& f, Burst b, Relief const& r)
    {
        if (!f.controlled || !r.available || r.keep >= 1 || f.mine <= 0 || BurstAllowed(f, b)) return false;
        double const delay = r.delay + r.cost;
        Fight after = After(f, Advance(f, delay, 1.0, true));
        b.window -= delay;
        // Waiting for the same time without using a cooldown may already suffice.
        if (BurstAllowed(after, b)) return false;
        after.mine *= std::max(0.0, r.keep);
        return BurstAllowed(after, b);
    }
    // Immunity does not erase threat. Cancel only when a real next action fits.
    inline bool CanLeaveBlock(Fight const& f, double nextAction)
    {
        return !f.controlled || (f.tank > 0
            && Ceiling(f, f.tank)-f.mine >= std::max(f.nextThreat, f.ownTps*std::max(f.action,nextAction)));
    }
}}}
