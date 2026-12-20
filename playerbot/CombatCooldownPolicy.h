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

    struct Relief
    {
        bool available = false;
        double delay = 0, cost = 0;
    };
    // Gruul: a high-output caster generates about 5% of max HP as threat.
    // Two trips to the same line cost 2x the line for a wipe, 1.5x for a half drop.
    inline bool ReliefDue(Fight const& f, double maxHealth, bool halfDrop)
    {
        return f.controlled && f.tank > 0 && maxHealth > 0
            && f.mine >= maxHealth / (halfDrop ? 30.0 : 40.0);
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
        // Keep the opening buffer for stacked damage cooldowns separate from ordinary casts.
        constexpr double burstThreatLead = 15000.0;
        if (f.controlled && f.ownDps > 0 && Ceiling(f, f.tank) - f.mine < burstThreatLead) return false;
        double const horizon = std::max(15.0, b.duration);
        if (b.cost + horizon > b.window) return false;
        double const boostedDps = b.group ? f.teamDps : f.ownDps;
        if (boostedDps <= 0 || boostedDps * b.gain * b.duration <=
            std::max(0.0, f.ownDps - f.residualDps) * b.cost) return false;
        double const duringCast = std::max(0.0, f.teamDps - f.ownDps) + f.residualDps;
        return f.health >= duringCast * b.cost + f.teamDps * horizon + boostedDps * b.gain * b.duration;
    }
    // Immunity does not erase threat. Cancel only when a real next action fits.
    inline bool CanLeaveBlock(Fight const& f, double nextAction)
    {
        return !f.controlled || (f.tank > 0
            && Ceiling(f, f.tank)-f.mine >= std::max(f.nextThreat, f.ownTps*std::max(f.action,nextAction)));
    }
}}}
