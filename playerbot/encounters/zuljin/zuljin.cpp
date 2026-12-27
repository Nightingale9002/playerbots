#include "playerbot/EncounterPositioning.h"
#include "Entities/Pet.h"
#include "Movement/MoveSpline.h"
#include "MotionGenerators/MovementGenerator.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/strategy/values/HazardsValue.h"
// Migrated from playerbot/ZuljinTactics.h (file-architecture move only).
#include "playerbot/encounters/zuljin/zuljin.h"

namespace ai::zuljin {

Creature* ActiveBoss(Player* bot) {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->IsAlive()
            || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        // Eagle can have no victim after a knockback. Keep using the encounter GUID.
        auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_ZULJIN, true) : nullptr;
        return boss && boss->IsInWorld() && boss->IsAlive() && boss->IsInCombat()
            && boss->IsInMap(bot) && bot->GetDistance(boss) < 65.0f ? boss : nullptr;
    }

bool Eagle(Player* bot) {
        Creature* boss = ActiveBoss(bot);
        return boss && boss->HasAura(EagleForm);
    }

bool HoldForThreatReset(Player* bot, Unit* target) {
        if (!bot || !target || target->GetEntry() != Boss || target->GetMapId() != 568
            || !target->IsInCombat() || !target->IsAlive()) return false;
        // Shapes drop before the spirit channel. The opening troll has no shape
        // either, and the transition into Eagle needs no tank pickup.
        float const health = target->GetHealthPercent();
        if (health >= 80.0f || (health <= 60.0f && health >= 40.0f)) return false;
        return !target->HasAura(BearForm) && !target->HasAura(EagleForm)
            && !target->HasAura(LynxForm) && !target->HasAura(DragonhawkForm)
            && !PlayerbotAI::IsTank(bot);
    }

bool ReserveDirectDamage(Unit* target, unsigned lifetimeMs) {
        if (!target || target->GetEntry() != Boss || target->GetMapId() != 568
            || !target->IsInCombat() || !target->IsAlive() || !lifetimeMs) return false;
        // A pending DoT tick can take the first melee hit even if casting
        // stopped during the spirit channel. Estimate health loss in percentage
        // points per second for the three phases that lead to a tank pickup.
        float const health = target->GetHealthPercent();
        float const seconds = float(lifetimeMs) / 1000.0f;
        if (target->HasAura(EagleForm))
            return health >= 40.0f && health - 40.0f <= 0.08f * seconds;
        if (target->HasAura(LynxForm))
            return health >= 20.0f && health - 20.0f <= 0.20f * seconds;
        return health >= 80.0f && !target->HasAura(BearForm) && !target->HasAura(DragonhawkForm)
            && health - 80.0f <= 0.30f * seconds;
    }

bool AllowsPetSpell(Player* owner, uint32 spellId) {
        // All six Lightning Breath ranks learned by PlayerbotFactory.
        return (spellId != 24844 && (spellId < 25008 || spellId > 25012)) || !Eagle(owner);
    }

bool RecallPet(Player* bot, Unit* target) {
        if (!bot || !bot->GetPlayerbotAI() || bot->getClass() != CLASS_HUNTER || !bot->IsInWorld() || bot->GetMapId() != 568)
            return false;
        Pet* pet = bot->GetPet();
        if (!pet || !pet->IsAlive() || !pet->IsInMap(bot) || !Eagle(bot)) return false;

        // PetAI may assist again in the same update that launched MoveFollow.
        // Let that trip finish, even if the pet has just crossed out of the wind.
        MotionMaster* motion = pet->GetMotionMaster();
        if (!pet->GetVictim() && !pet->movespline->Finalized() && motion
            && motion->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE
            && motion->GetCurrent()->GetCurrentTarget() == bot) return true;

        // The hunter FSM already checks both positions on its untargeted call.
        // Apply the same snapshot to autonomous assists and direct attack orders.
        return target && (!partypos::SafeFromHazards(bot, pet->GetPositionX(), pet->GetPositionY())
            || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()));
    }

Creature* RecoveryBoss(Player* bot) {
        if (!bot || bot->getClass() != CLASS_PALADIN || !bot->IsInWorld() || bot->GetMapId() != 568
            || !PlayerbotAI::IsTank(bot)) return nullptr;
        Creature* boss = ActiveBoss(bot);
        if (!boss) return nullptr;
        bool const eagle = boss->HasAura(EagleForm);
        if (!eagle && !tanksplit::HeldByPeer(bot, boss)) return nullptr;
        // A stunned savage may have no current victim. Only the eight linked
        // spawns count here, not the approach mobs with the same entry.
        for (uint32 dbGuid = 5680479; dbGuid <= 5680486; ++dbGuid)
            if (Creature* add = boss->GetMap()->GetCreature(dbGuid))
                if (add->GetEntry() == 23889 && add->IsAlive() && add->IsInMap(boss)) return nullptr;
        if (eagle) return boss;
        // Before the opening pack is dead, keep normal rescue and pickup decisions.
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && !member->IsGameMaster() && member->IsInWorld() && member->IsInMap(bot))
                for (Unit* enemy : member->getAttackers())
                    if (enemy && enemy != boss && enemy->IsAlive() && bot->CanAttack(enemy)) return nullptr;
        return boss;
    }

bool EagleCurseTarget(Player* bot, Unit* target) {
        return bot && target && target->GetEntry() == Boss && target->IsInMap(bot) && Eagle(bot);
    }

std::vector<Creature*> Vortexes(Player* bot) {
        std::vector<Creature*> result;
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568) return result;
        auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_ZULJIN) : nullptr;
        if (!boss) return result;
        // Only share the boss-centred set of GUIDs within one map update.
        // Positions, chases, active auras and each player's danger stay live.
        struct Sources { uint32 tick = 0; std::vector<ObjectGuid> ids; };
        uint32 const now = WorldTimer::tickTime();
        auto& store = encounterstate::SharedStore<Sources>();
        encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
            bot->GetInstanceId(), boss->GetGUIDLow()};
        auto found = store.Find(key, now);
        auto sources = found ? std::move(found) : store.Get(key, now);
        if (!sources->tick || sources->tick != now)
        {
            CreatureList creatures;
            auto check = [boss](Creature* c)
            {
                return c && c->GetEntry() == Vortex && c->IsAlive() && c->IsInWorld()
                    && c->GetDistance(boss, true, DIST_CALC_NONE) <= 60.0f * 60.0f;
            };
            MaNGOS::CreatureListSearcher<decltype(check)> searcher(creatures, check);
            Cell::VisitAllObjects(boss, searcher, 60.0f, true);
            sources->ids.clear();
            for (Creature* c : creatures) sources->ids.push_back(c->GetObjectGuid());
            sources->tick = now;
        }
        result.reserve(sources->ids.size());
        for (ObjectGuid guid : sources->ids)
            if (Creature* c = bot->GetMap()->GetCreature(guid); c && c->IsAlive() && c->IsInWorld()
                && c->HasAura(VortexAura)) result.push_back(c);
        return result;
    }

bool CastFits(float distance, float radius, float speed, uint32 castMs, uint32 marginMs) {
        return speed > 0 && distance > radius + speed * (float(castMs) + float(marginMs)) / 1000.0f;
    }

// Judge the role by repeatable actions. A large emergency heal can justify a
// Zap but is not a safe filler. Check learned chains, not whether a DoT is
// already up, a cast is on cooldown, or a runner happens to be moving.
enum class EagleDuty { Melee, Wall, Runner };

static EagleDuty Duty(Player* bot) {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        if (!ai || PlayerbotAI::IsTank(bot)) return EagleDuty::Melee;
        if (PlayerbotAI::IsHeal(bot))
        {
            // Renew, Rejuvenation and Lifebloom are supported by HealZuljinEagle.
            auto knows = [bot](uint32 id)
            {
                for (; id; id = sSpellMgr.GetNextSpellInChain(id))
                    if (bot->HasSpell(id)) return true;
                return false;
            };
            bool const hot = (bot->getClass() == CLASS_PRIEST && knows(139))
                || (bot->getClass() == CLASS_DRUID && (knows(774) || knows(33763)));
            return hot ? EagleDuty::Wall : EagleDuty::Runner;
        }
        if (bot->getClass() == CLASS_HUNTER) return EagleDuty::Wall;
        if (ai->IsMelee(bot)) return EagleDuty::Melee;
        if (bot->HasSpell(5019))
            if (Item* weapon = bot->GetWeaponForAttack(RANGED_ATTACK, true, true))
                if (weapon->GetProto()->SubClass == ITEM_SUBCLASS_WEAPON_WAND) return EagleDuty::Wall;

        // Use the DPS selector's learned candidates, including triggered
        // channels. Scan once on approach and once for the actual form.
        Creature* boss = ActiveBoss(bot);
        if (!boss) return EagleDuty::Runner;
        struct Filler { ObjectGuid boss; uint32 wave = 0; bool safe = false; };
        auto const* form = boss->GetSpellAuraHolder(EagleForm);
        uint32 const wave = form ? form->GetAuraApplyTime() : 0;
        auto filler = encounterstate::SharedStore<Filler>().Get(
            {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()},
            WorldTimer::tickTime());
        if (filler->boss != boss->GetObjectGuid() || filler->wave != wave)
        {
            auto const spells = EagleDamageSpells(bot, boss, false);
            filler->safe = std::any_of(spells.begin(), spells.end(), PeriodicOffense);
            filler->boss = boss->GetObjectGuid();
            filler->wave = wave;
        }
        return filler->safe ? EagleDuty::Wall : EagleDuty::Runner;
    }

bool EagleSpread(Player* bot) { return Duty(bot) != EagleDuty::Melee; }
bool WallRole(Player* bot) { return Duty(bot) == EagleDuty::Wall; }

Unit* ChasingVortex(Player* bot) {
        EagleDuty const duty = Duty(bot);
        if (duty == EagleDuty::Melee) return nullptr;
        Unit* first = nullptr;
        unsigned count = 0;
        for (Unit* enemy : bot->getAttackers())
            if (enemy && enemy->GetEntry() == Vortex && enemy->IsAlive() && enemy->GetVictim() == bot
                && enemy->HasAura(VortexAura))
            {
                if (!first || enemy->GetObjectGuid() < first->GetObjectGuid()) first = enemy;
                ++count;
            }
        // A single pursuit still uses short dodges at the ranged seats.
        // Take stacked fixates along the platform before they pin a neighbour.
        if (!first || (duty == EagleDuty::Wall && count < 2)) return nullptr;
        // The slot can interrupt a cast. Finish a safe large heal already in flight.
        if (Spell const* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL))
            if (EagleBigHeal(cast->m_spellInfo) && CastWindow(bot, cast->GetCastedTime())) return nullptr;
        return first;
    }

// Clockwise from the fire gate. The bridge route leaves room for a second
// circuit around the platform when a vortex cuts across the left entrance.
static constexpr EaglePoint bridge[] = {
    {120,692,46}, {128.4f,689.79f,46}, {132,683.17f,48}, {127,675.45f,52},
    {130.8f,667.72f,52}, {127.2f,662.21f,52}, {120,660,52}, {112.8f,662.21f,52},
    {109.2f,667.72f,52}, {108,675.45f,50}, {108,683.17f,48}, {111.6f,689.79f,46}
};
static constexpr EaglePoint platform[] = {
    {120,723.5f,45}, {127.6f,721.83f,45}, {133.16f,717.25f,45}, {135.2f,711,45},
    {133.16f,704.75f,45}, {127.6f,700.17f,45}, {120,698.5f,45}, {112.4f,700.17f,45},
    {106.84f,704.75f,45}, {104.8f,711,45}, {106.84f,717.25f,45}, {112.4f,721.83f,45}
};

// A short dodge past the last bridge turn can leave the next knockback
// against scenery outside the walkable surface. Rank inward exits first.
bool InsideBridgeTurn(float y) { return y >= bridge[6].y; }

bool PreferBridgeInterior(Player* bot)
{
    return bot->GetMapId() == 568 && bot->GetPositionY() < bridge[4].y && Eagle(bot);
}

// Soft insets from the fire gate and the two wings. A wind can pin
// players against those walls for its next pulse. Never veto an exit.
float PlatformEdgePenalty(float x, float y)
{
    float const dx = std::fabs(x - platform[0].x);
    float const middle = std::max({0.0f, dx - 17.0f, y - 724.0f, 695.0f - y});
    float const wings = std::max({0.0f, dx - 30.0f, std::fabs(y - 706.0f) - 7.0f});
    return std::min(middle, wings);
}

// A knockback behind the upper east corner can leave only a partial path
// to the east waiting spot. Rejoin the existing bridge leg before returning.
EaglePoint const* BridgeReturnBend(Player* bot, float seatX, float seatY)
{
    auto const& east = EagleEntries[0];
    if (seatX != east.x || seatY != east.y) return nullptr;
    auto const& bend = bridge[3];
    return bot->GetPositionX() > bend.x && bot->GetPositionY() < bridge[4].y
        && partypos::SafeFromHazards(bot, bend.x, bend.y) ? &bend : nullptr;
}

bool KitePoint(Player* bot, Unit* vortex, EaglePoint& out) {
        struct Leg { size_t next = 0; bool entering = false, lower = false; uint32 last = 0; };
        uint32 const now = WorldTimer::tickTime();
        auto state = encounterstate::SharedStore<Leg>().Get(
            {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()}, now);
        // Losing just one of several pursuers must not reset the next leg.
        bool const newChase = !state->last || uint32(now - state->last) > 2000;
        state->last = now;
        if (newChase)
        {
            // Keep the platform circuit for runners already down there or
            // when a wind is approaching from the bridge side of their entry.
            state->lower = WallRole(bot) || bot->GetPositionY() >= platform[6].y
                || (vortex->GetPositionY() < bot->GetPositionY()
                    && bot->GetPositionY() >= bridge[0].y);
        }
        auto const& circuit = state->lower ? platform : bridge;
        auto distance = [bot](EaglePoint const& p)
        { return std::hypot(p.x - bot->GetPositionX(), p.y - bot->GetPositionY()); };
        constexpr size_t count = sizeof(bridge) / sizeof(bridge[0]);
        bool const reset = newChase || distance(circuit[state->next]) > (state->entering ? 25.0f : 12.0f);
        if (reset)
        {
            state->entering = std::any_of(std::begin(EagleEntries), std::end(EagleEntries),
                [bot](WallSeat const& p) { return partypos::ReachedPoint2d(bot, p.x, p.y, 6.0f); });
            state->next = std::min_element(std::begin(circuit), std::end(circuit),
                [&](auto const& a, auto const& b) { return distance(a) < distance(b); }) - std::begin(circuit);
        }
        auto const& next = circuit[state->next];
        auto const& after = circuit[(state->next + 1) % count];
        auto passed = [&](Player* runner)
        {
            // On joining, the nearest vertex can already be behind the runner.
            return partypos::ReachedPoint2d(runner, next.x, next.y, 1.5f)
                || (runner->GetPositionX() - next.x) * (after.x - next.x)
                 + (runner->GetPositionY() - next.y) * (after.y - next.y) > 0.0f;
        };
        bool advance = passed(bot);
        // Turn together with nearby runners. Do not wait for another fixate.
        if (!advance)
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* peer = ref->getSource();
                if (!peer || peer->IsGameMaster() || peer == bot || !peer->IsInWorld() || !peer->IsAlive() || !peer->IsInMap(bot)
                    || !partypos::ReachedPoint2d(peer, bot->GetPositionX(), bot->GetPositionY(), 5.0f)
                    || !passed(peer) || !ChasingVortex(peer)) continue;
                advance = true;
                break;
            }
        if (advance) state->next = (state->next + 1) % count;
        if (advance && !reset) state->entering = false;
        // While joining, allow a later clockwise entry when both usual points are blocked.
        // Check the approach as well. The common movement layer still validates the path.
        for (size_t i = 0; i < (state->entering ? 4u : 2u); ++i)
        {
            size_t const index = (state->next + i) % count;
            auto const& p = circuit[index];
            if (!partypos::SafeFromHazards(bot, p.x, p.y)) continue;
            // Try the next clockwise point if the approach cuts through a wind.
            // The movement layer checks the actual navmesh legs again.
            if (!EagleReturnSafe(bot, {{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()},
                                       {p.x, p.y, p.z}})) continue;
            if (i >= 2 && (distance(p) > 24.0f || !partypos::SafeFromHazards(bot,
                (bot->GetPositionX() + p.x) * 0.5f, (bot->GetPositionY() + p.y) * 0.5f))) continue;
            state->next = index;
            out = p;
            return true;
        }
        return false;
    }

// PlayerbotAI records the native launch point even if knockback lands against
// a wall. The ordinary return action can clear its request on the landing tick.
static bool RecentPush(Player* bot, ai::spread::Point* origin = nullptr)
{
    struct Impact { uint32 tick = 0, at = 0; ai::spread::Point from; };
    uint32 const now = WorldTimer::getMSTime();
    auto& store = encounterstate::SharedStore<Impact>();
    encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
        bot->GetInstanceId(), bot->GetGUIDLow()};
    auto found = store.Find(key, now);
    auto impact = found ? std::move(found) : store.Get(key, now);
    uint32 const tick = WorldTimer::tickTime();
    if (!impact->tick || impact->tick != tick)
    {
        impact->tick = tick;
        auto const& back = combatmovement::StateOf(bot).knockback;
        if (back.at && back.map == bot->GetMapId() && back.instance == bot->GetInstanceId())
        {
            impact->at = back.at;
            impact->from = back.origin;
        }
    }
    if (!impact->at || WorldTimer::getMSTimeDiff(impact->at, now) > 2000) return false;
    if (origin) *origin = impact->from;
    return true;
}

// A healthy melee attacker can take one fixate. A vortex crossing the same
// position counts even if it is already chasing a different player.
static Unit* TakeOwnVortex(Player* bot, Creature* boss, std::vector<Creature*> const& winds, float reach)
{
    if (RecentPush(bot) || bot->GetHealthPercent() < 50.0f || !bot->movespline->Finalized()) return nullptr;
    EagleDuty const duty = Duty(bot);
    if (duty != EagleDuty::Melee || !bot->CanReachWithMeleeAttack(boss)) return nullptr;

    Unit* own = nullptr;
    for (Creature* wind : winds)
    {
        if (wind->GetVictim() == bot)
        {
            if (own) return nullptr;
            own = wind;
        }
        else if (VortexPathNear(wind, bot->GetPositionX(), bot->GetPositionY(), reach,
            2000 + bot->GetMap()->GetCurrentUpdateDiff())) return nullptr;
    }
    return own;
}

// A hit can change the victim immediately, and it need not knock us back.
// Use the same damage packet a player sees, including hits from passing winds.
struct WindHit { uint32 at = 0; };

void ObserveWindHit(Player* bot, WorldPacket const& packet)
{
    if (!bot || bot->GetMapId() != 568 || !bot->IsInCombat()
        || packet.size() < 10 || (packet.read<uint8>(0) & 0x80)) return;
    WorldPacket data(packet);
    data.rpos(0);
    ObjectGuid target, source;
    data >> target.ReadAsPacked();
    if (target != bot->GetObjectGuid()) return;
    data >> source.ReadAsPacked();
    if (!source.IsCreature() || source.GetEntry() != Vortex) return;
    uint32 spell;
    data >> spell;
    if (spell != VortexDamage) return;
    uint32 const now = WorldTimer::getMSTime();
    auto hit = encounterstate::SharedStore<WindHit>().Get(
        {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()}, now);
    hit->at = now;
}

bool RecentWindHit(Player* bot)
{
    uint32 const now = WorldTimer::getMSTime();
    auto hit = encounterstate::SharedStore<WindHit>().Find(
        {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()}, now);
    // Cover the next one-second pulse including the landing update.
    return hit && uint32(now - hit->at) <= 1500;
}

static float VortexClearance(Player* bot, bool recent)
{
    float const reach = VortexRadius() + bot->GetObjectBoundingRadius() + hazard::HAZARD_MARGIN;
    return recent ? std::max(6.0f, reach) : reach;
}

void VortexHazards(Player* bot, std::list<HazardPosition>& hazards)
{
    Creature* boss = ActiveBoss(bot);
    if (!boss || !boss->HasAura(EagleForm)) return;
    // Replace the generic aura snapshot once, before the planner tests any
    // candidate. Do not keep a vanished GUID or a previous centre/radius.
    hazards.remove_if([](HazardPosition const& zone)
    {
        return zone.info.kind == hazard::HazardKind::SelfAuraAoe && zone.info.spell == VortexAura;
    });
    auto const winds = Vortexes(bot);
    if (winds.empty()) return;
    bool const recent = RecentWindHit(bot);
    float const reach = VortexClearance(bot, recent);
    Unit* take = recent ? nullptr : TakeOwnVortex(bot, boss, winds, reach);
    for (Creature* wind : winds)
    {
        if (wind == take) continue;
        HazardPosition zone;
        zone.first = WorldPosition(wind);
        zone.info.kind = hazard::HazardKind::SelfAuraAoe;
        zone.info.source = wind->GetObjectGuid();
        zone.info.spell = VortexAura;
        zone.info.x = wind->GetPositionX();
        zone.info.y = wind->GetPositionY();
        zone.info.z = wind->GetPositionZ();
        zone.second = zone.info.radius = reach - hazard::HAZARD_MARGIN;
        hazards.push_back(zone);
    }
}

float VortexRadius() {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(VortexDamage);
        return spell ? GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[0])) : 0.0f;
    }

bool VortexPathNear(Unit* vortex, float x, float y, float radius, uint32 horizonMs) {
        G3D::Vector3 from(vortex->GetPositionX(), vortex->GetPositionY(), vortex->GetPositionZ());
        auto segmentWithinRadius = [&](G3D::Vector3 const& to)
        {
            float const dx = to.x - from.x, dy = to.y - from.y;
            float const lengthSq = dx * dx + dy * dy;
            float const t = lengthSq > 0 ? std::max(0.0f, std::min(1.0f,
                ((x - from.x) * dx + (y - from.y) * dy) / lengthSq)) : 0.0f;
            return std::hypot(x - from.x - t * dx, y - from.y - t * dy) <= radius;
        };
        if (segmentWithinRadius(from)) return true;
        Movement::MoveSpline const& movement = *vortex->movespline;
        if (movement.Finalized() || !horizonMs) return false;
        int32 elapsed = 0;
        // Follow the native chase's corners and timing, rather than extending
        // the facing vector or drawing a line through arena walls.
        for (int32 i = movement._currentSplineIdx() + 1; i <= movement._Spline().last(); ++i)
        {
            G3D::Vector3 to = movement._Spline().getPoint(i);
            int32 const arrives = movement.ComputeTimeToIndex(i);
            if (arrives > int32(horizonMs))
                to = from + (to - from) * (float(int32(horizonMs) - elapsed) / float(arrives - elapsed));
            if (segmentWithinRadius(to)) return true;
            if (arrives >= int32(horizonMs)) break;
            from = to;
            elapsed = arrives;
        }
        return false;
    }

// After stacked knockback, hold while two winds are within one pulse's
// travel of the impact point. A lone departing wind must not stall melee.
bool HoldEagleLanding(Player* bot, float x, float y)
{
    ai::spread::Point origin;
    if (!RecentPush(bot, &origin) || ChasingVortex(bot)) return false;
    float const reach = VortexClearance(bot, RecentWindHit(bot));
    if (std::hypot(x - origin.x, y - origin.y) > reach) return false;
    unsigned nearCount = 0;
    for (Creature* wind : Vortexes(bot))
        if (std::hypot(x - wind->GetPositionX(), y - wind->GetPositionY())
            <= reach + wind->GetSpeed(MOVE_RUN) && ++nearCount == 2) return true;
    return false;
}

bool EagleReturnSafe(Player* bot, Movement::PointsArray const& path) {
    if (!Eagle(bot)) return true;
    if (path.size() < 2) return false;
    float const speed = bot->GetSpeed(MOVE_RUN);
    if (speed <= 0) return false;
    float length = 0;
    for (size_t i = 1; i < path.size(); ++i) length += (path[i] - path[i-1]).length();
    uint32 const horizon = uint32(length / speed * 1000) + 1000 + bot->GetMap()->GetCurrentUpdateDiff();
    float const radius = VortexClearance(bot, RecentWindHit(bot));
    auto const& end = path.back();
    if (HoldEagleLanding(bot, end.x, end.y)) return false;
    if (!bot->movespline->Finalized() && Duty(bot) != EagleDuty::Melee && !ChasingVortex(bot))
    {
        // Losing one fixate must not reverse a safe escape halfway through the leg.
        auto const& goal = bot->movespline->FinalDestination();
        auto isGoal = [&](EaglePoint const& p)
        { return partypos::Dist2d(goal.x, goal.y, p.x, p.y) <= 1.5f; };
        if (partypos::Dist2d(end.x, end.y, goal.x, goal.y) > 1.5f
            && (std::any_of(std::begin(platform), std::end(platform), isGoal)
                || std::any_of(std::begin(bridge), std::end(bridge), isGoal))
            && partypos::SafeFromHazards(bot, goal.x, goal.y)) return false;
    }
    for (Creature* vortex : Vortexes(bot))
    {
        if (VortexPathNear(vortex, end.x, end.y, radius, horizon)) return false;
        // Validate the actual navmesh legs, including a wind that changed target.
        for (size_t i = 1; i < path.size(); ++i)
        {
            auto const& a = path[i - 1];
            auto const& b = path[i];
            if (!pathsafety::NonIntrudingSegment2D(a.x, a.y, b.x, b.y,
                vortex->GetPositionX(), vortex->GetPositionY(), radius)) return false;
        }
    }
    return true;
}

bool CastWindow(Player* bot, uint32 castMs) {
        float const radius = VortexRadius() + bot->GetObjectBoundingRadius() + 1.0f;
        uint32 const margin = 1000 + bot->GetMap()->GetCurrentUpdateDiff();
        for (Creature* vortex : Vortexes(bot))
        {
            if (VortexPathNear(vortex, bot->GetPositionX(), bot->GetPositionY(), radius, castMs + margin)) return false;
            float const distance = std::sqrt(bot->GetDistance(vortex, true, DIST_CALC_NONE));
            if (distance <= radius) return false;
            if (vortex->GetVictim() == bot
                && !CastFits(distance, radius, vortex->GetSpeed(MOVE_RUN), castMs, margin)) return false;
        }
        return true;
    }

std::vector<Player*> ParalysisTargets(Player* bot) {
        std::vector<Player*> result;
        if (!bot || !bot->GetGroup()) return result;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && !member->IsGameMaster() && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && member->HasAura(Paralysis)) result.push_back(member);
        return result;
    }

std::vector<G3D::Vector3> DispelCenters(std::vector<G3D::Vector3> const& points, float radius) {
        std::vector<G3D::Vector3> result = points;
        if (points.empty() || radius <= 0) return result;
        G3D::Vector3 mean(0, 0, 0);
        for (auto const& point : points) mean += point;
        mean /= float(points.size());
        result.push_back(mean);
        for (size_t i = 0; i < points.size(); ++i)
            for (size_t j = i + 1; j < points.size(); ++j)
            {
                float const dx = points[j].x - points[i].x, dy = points[j].y - points[i].y;
                float const d = std::hypot(dx, dy);
                if (d < 0.01f || d > 2 * radius) continue;
                float const h = std::sqrt(std::max(0.0f, radius * radius - d * d / 4));
                for (float sign : {-1.0f, 1.0f})
                    result.emplace_back((points[i].x + points[j].x) / 2 - sign * h * dy / d,
                        (points[i].y + points[j].y) / 2 + sign * h * dx / d, mean.z);
            }
        return result;
    }

bool HealingSpell(SpellEntry const* spell) {
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (spell->Effect[i] == SPELL_EFFECT_HEAL || spell->Effect[i] == SPELL_EFFECT_HEAL_PCT
                || spell->Effect[i] == SPELL_EFFECT_HEAL_MAX_HEALTH
                || spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL) return true;
        return false;
    }

bool PureHot(SpellEntry const* spell) {
        bool hot = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (spell->Effect[i] == SPELL_EFFECT_HEAL || spell->Effect[i] == SPELL_EFFECT_HEAL_PCT
                || spell->Effect[i] == SPELL_EFFECT_HEAL_MAX_HEALTH) return false;
            if (spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL) hot = true;
        }
        return hot;
    }

bool EagleNeedsDirectHeal(float hpPct, float emergencyHp) {
        return hpPct < emergencyHp;
    }

char const* EagleBigHealName(uint8 playerClass) {
        switch (playerClass)
        {
            case CLASS_PRIEST: return "greater heal";
            case CLASS_DRUID: return "healing touch";
            case CLASS_PALADIN: return "holy light";
            case CLASS_SHAMAN: return "healing wave";
            default: return nullptr;
        }
    }

bool EagleBigHeal(SpellEntry const* spell) {
        // Native spell chains: Greater Heal, Healing Touch, Holy Light, Healing Wave.
        switch (sSpellMgr.GetFirstSpellInChain(spell->Id))
        {
            case 2060: case 5185: case 635: case 331: return true;
            default: return false;
        }
    }

bool PeriodicOffense(SpellEntry const* spell) {
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            switch (spell->EffectApplyAuraName[i])
            {
                case SPELL_AURA_PERIODIC_DAMAGE:
                case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                case SPELL_AURA_PERIODIC_LEECH: return true;
                case SPELL_AURA_PERIODIC_TRIGGER_SPELL:
                    // The trigger aura itself is not proof of damage. Keep
                    // damaging channels (including Arcane Missiles) eligible.
                    if (auto const* tick = sSpellTemplate.LookupEntry<SpellEntry>(spell->EffectTriggerSpell[i]))
                        for (uint32 j = 0; j < MAX_EFFECT_INDEX; ++j)
                            if (IsSpellEffectDamage(*tick, SpellEffectIndex(j))) return true;
                    break;
                default: break;
            }
        return false;
    }

static bool EagleSpellAdmitted(Player* bot, SpellEntry const* spell) {
        if (HealingSpell(spell))
        {
            // One large heal amortizes Energy Storm's Zap; fast direct heals do not.
            if (!PureHot(spell) && !EagleBigHeal(spell)) return false;
            // Only the highest learned rank of the admitted big heal or HoT.
            for (uint32 next = sSpellMgr.GetNextSpellInChain(spell->Id); next;
                next = sSpellMgr.GetNextSpellInChain(next))
                if (bot->HasSpell(next)) return false;
            if (!PureHot(spell))
            {
                // The native cast gate runs again at completion. A finished
                // heal needs no second full cast window in front of the wind.
                Spell const* active = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                if (active && active->m_spellInfo == spell && active->IsExecutedCurrently()
                    && active->getState() == SPELL_STATE_CASTING && active->GetCastTime() > 0
                    && active->GetCastedTime() == 0 && !IsChanneledSpell(spell))
                    return true;
                Spell probe(bot, spell, false);
                uint32 const castMs = IsChanneledSpell(spell) ? std::max(0, GetSpellDuration(spell))
                    : GetSpellCastTime(spell, bot, &probe);
                if (castMs && !CastWindow(bot, castMs)) return false;
            }
            return true;
        }
        // Mirror Spell::PrepareMasksForProcSystem. Even a magic-class ability
        // (e.g. Thunder Clap) can use the ability rather than spell proc flag.
        if (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE || spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED
            || spell->HasAttribute(SPELL_ATTR_IS_ABILITY) || spell->HasAttribute(SPELL_ATTR_EX3_SUPPRESS_CASTER_PROCS))
            return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            // Mixed direct-hit + DoT spells still trigger Zap on the direct hit.
            if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE || spell->Effect[i] == SPELL_EFFECT_HEALTH_LEECH
                || spell->Effect[i] == SPELL_EFFECT_POWER_BURN) return false;
        }
        // Restrict direct spell damage, not the rest of the ordinary rotation.
        // Recovery, buffs and utility (Life Tap, Evocation, aspects, etc.) must
        // remain available; healing retains its separate policy above.
        return true;
    }

bool AllowsEagleSpell(Player* bot, SpellEntry const* spell) {
        return !spell || !Eagle(bot) || EagleSpellAdmitted(bot, spell);
    }

std::vector<SpellEntry const*> EagleDamageSpells(Player* bot, Unit* target, bool missingOnly) {
        std::vector<SpellEntry const*> result;
        if (!bot || !target) return result;
        for (auto const& learned : bot->GetSpellMap())
        {
            if (learned.second.state == PLAYERSPELL_REMOVED || learned.second.disabled) continue;
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(learned.first);
            if (!spell || IsPassiveSpell(spell) || IsPositiveSpell(spell, bot, target)
                || !EagleSpellAdmitted(bot, spell) || (!PeriodicOffense(spell)
                    && spell->DmgClass != SPELL_DAMAGE_CLASS_RANGED && spell->DmgClass != SPELL_DAMAGE_CLASS_MELEE)) continue;
            if (spell->Dispel == DISPEL_CURSE
                && !raiddebuff::AllowsAutomaticCurse(bot, target, spell->SpellName[0])) continue;
            bool skip = false;
            for (uint32 next = sSpellMgr.GetNextSpellInChain(spell->Id); next; next = sSpellMgr.GetNextSpellInChain(next))
                if (bot->HasSpell(next)) { skip = true; break; }
            if (skip) continue;
            if (missingOnly && !IsChanneledSpell(spell) && PeriodicOffense(spell))
            {
                if (!PlayerbotAI::IsTank(bot))
                {
                    int32 const duration = GetSpellDuration(spell);
                    if (duration > 0 && ReserveDirectDamage(target, uint32(duration) + GetSpellCastTime(spell, bot))) continue;
                }
                for (auto const& item : target->GetSpellAuraHolderMap())
                {
                    SpellAuraHolder* existing = item.second;
                    if (existing->GetCasterGuid() != bot->GetObjectGuid()) continue;
                    // Preserve an active damage DoT, including mutually
                    // exclusive damage curses. A utility curse can yield to
                    // the Eagle phase's available periodic damage instead.
                    if (existing->GetId() == spell->Id || sSpellMgr.IsSpellAnotherRankOfSpell(spell->Id, existing->GetId())
                        || (PeriodicOffense(existing->GetSpellProto())
                            && !sSpellStacker.IsSpellStackableWithSpell(spell, existing->GetSpellProto(), target)))
                    { skip = true; break; }
                }
            }
            if (!skip) result.push_back(spell);
        }
        return result;
    }

Player* ProtectionTarget(Player* bot) {
        Creature* boss = ActiveBoss(bot);
        if (!boss || !boss->HasAura(LynxForm)) return nullptr;
        Player* bleeding = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member->IsGameMaster() || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(bot) || member->HasAura(25771)) continue;
            // Only the current strike train needs immediate immunity. The
            // longer mark is not a second reason to spend another cooldown.
            if (ClawPulse(member)) return member;
            if (member->GetHealthPercent() >= 35.0f || !RushBleed(member)) continue;
            if (!bleeding || member->GetHealthPercent() < bleeding->GetHealthPercent())
                bleeding = member;
        }
        return bleeding;
    }

} // ai::zuljin

namespace ai::encountercombat
{
    bool CastPenalty(Player* bot) { return zuljin::Eagle(bot); }
    unsigned CastPenaltyDamage(Player* bot)
    {
        if (!CastPenalty(bot)) return 0;
        auto const* zap = sSpellTemplate.LookupEntry<SpellEntry>(43137);
        return zap ? uint32(zap->CalculateSimpleValue(EFFECT_INDEX_0)) : 0;
    }
    bool OwnCurseOnly(Player* bot, Unit* target) { return zuljin::EagleCurseTarget(bot, target); }
    bool NeedsDirectHeal(float hp, float emergency) { return zuljin::EagleNeedsDirectHeal(hp, emergency); }
    bool PureHot(SpellEntry const* spell) { return zuljin::PureHot(spell); }
    char const* EmergencyHeal(unsigned playerClass) { return zuljin::EagleBigHealName(uint8(playerClass)); }
    Player* ProtectionTarget(Player* bot) { return zuljin::ProtectionTarget(bot); }
    void TraceProtection(Player* bot, Player* target, unsigned spell)
    {
        sLog.outError("[ZULJIN-PROTECTION] caster=%u target=%u spell=%u claw=%u rush=%u",
            bot->GetGUIDLow(), target->GetGUIDLow(), spell,
            uint32(target->HasAura(zuljin::ClawRage)), uint32(target->HasAura(zuljin::LynxRush)));
    }

    static Player* MassDispeller(Player* bot, std::vector<Player*> const& affected, LastGroupDispel lastCast)
    {
        if (affected.size() < 2) return nullptr;
        time_t wave = time(nullptr);
        for (Player* member : affected)
            if (auto* aura = member->GetSpellAuraHolder(zuljin::Paralysis))
                wave = std::min(wave, time_t(aura->GetAuraApplyTime()));
        Player* selected = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* priest = ref->getSource();
            if (!priest || priest->IsGameMaster() || !priest->IsAlive() || !priest->IsInWorld() || !priest->IsInMap(bot)
                || priest->getClass() != CLASS_PRIEST || !priest->GetPlayerbotAI()) continue;
            if (lastCast(priest) >= wave) return nullptr;
            SpellEntry const* spell = sServerFacade.LookupSpellInfo(zuljin::MassDispel);
            if (spell && priest->HasSpell(spell->Id) && priest->IsSpellReady(spell->Id)
                && !priest->hasUnitState(UNIT_STAT_STUNNED | UNIT_STAT_FLEEING | UNIT_STAT_CONFUSED)
                && !priest->HasAuraType(SPELL_AURA_MOD_SILENCE)
                && priest->GetPower(POWER_MANA) >= Spell::CalculatePowerCost(spell, priest)
                && (!selected || priest->GetGUIDLow() < selected->GetGUIDLow())) selected = priest;
        }
        return selected;
    }

    static bool MassCasting(Player* bot)
    {
        if (!bot->GetGroup()) return false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && !member->IsGameMaster() && member->IsAlive() && member->IsInMap(bot))
                if (Spell* cast = member->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                    cast && cast->m_spellInfo->Id == zuljin::MassDispel) return true;
        return false;
    }

    static DispelPoint MassDispelPoint(PlayerbotAI* ai, std::vector<Player*> const& affected)
    {
        Player* bot = ai->GetBot();
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(zuljin::MassDispel);
        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[0]));
        bot->ApplySpellMod(spell->Id, SPELLMOD_RADIUS, radius, false);
        std::vector<G3D::Vector3> points;
        for (Player* member : affected)
            points.emplace_back(member->GetPositionX(), member->GetPositionY(), member->GetPositionZ());
        auto centers = zuljin::DispelCenters(points, std::max(0.0f, radius - 0.25f));
        return BestDispelPoint(points, centers, radius, [&](G3D::Vector3 const& point)
        {
            SpellCastResult result = SPELL_CAST_OK;
            return ai->CanCastSpell(spell->Id, point.x, point.y, point.z,
                0, true, nullptr, false, false, false, &result) || result == SPELL_FAILED_SPELL_IN_PROGRESS;
        });
    }

    unsigned ReservedDispelAura(Player* bot, LastGroupDispel lastCast)
    {
        auto const affected = zuljin::ParalysisTargets(bot);
        return !affected.empty() && (MassCasting(bot) || MassDispeller(bot, affected, lastCast))
            ? zuljin::Paralysis : 0;
    }

    DispelPlan PlanGroupDispel(PlayerbotAI* ai, bool instantOnly, LastGroupDispel lastCast)
    {
        Player* bot = ai->GetBot();
        Creature* boss = zuljin::ActiveBoss(bot);
        if (!boss || !boss->HasAura(zuljin::BearForm)) return {};
        DispelPlan plan;
        plan.affected = zuljin::ParalysisTargets(bot);
        if (plan.affected.empty()) return {};
        Player* mass = MassDispeller(bot, plan.affected, lastCast);
        auto const action = ChooseDispel(mass != nullptr, mass == bot, instantOnly);
        if (action == DispelAction::None || MassCasting(bot)) return {};
        if (action == DispelAction::Area)
        {
            plan.area = MassDispelPoint(ai, plan.affected);
            if (plan.area.covered < 2) return {};
        }
        else
        {
            if (bot->IsNonMeleeSpellCasted(false, false, true)) return {};
            std::sort(plan.affected.begin(), plan.affected.end(), [](Player* a, Player* b)
            {
                return a->GetSpellAuraHolder(zuljin::Paralysis)->GetAuraDuration()
                    < b->GetSpellAuraHolder(zuljin::Paralysis)->GetAuraDuration();
            });
        }
        plan.boss = boss;
        return plan;
    }

    void TraceDispel(Player* bot, DispelPlan const& plan, Player* single)
    {
        if (single)
            sLog.outError("[ZULJIN-SINGLE-DISPEL] caster=%u target=%u remaining=%u",
                bot->GetGUIDLow(), single->GetGUIDLow(), uint32(plan.affected.size()));
        else
            sLog.outError("[ZULJIN-MASS-DISPEL] caster=%u affected=%u covered=%u xyz=%.2f,%.2f,%.2f",
                bot->GetGUIDLow(), uint32(plan.affected.size()), plan.area.covered,
                plan.area.x, plan.area.y, plan.area.z);
    }

    std::vector<DamageCandidate> PenaltyCasts(Player* bot, Unit* target,
        std::function<float(SpellEntry const*)> const& damage)
    {
        std::vector<DamageCandidate> candidates;
        for (SpellEntry const* spell : zuljin::EagleDamageSpells(bot, target))
        {
            bool const channel = IsChanneledSpell(spell);
            Spell probe(bot, spell, false);
            uint32 const occupied = channel ? uint32(std::max(1000, GetSpellDuration(spell)))
                : std::max(1500u, GetSpellCastTime(spell, bot, &probe));
            int const priority = CastPriority(zuljin::PeriodicOffense(spell), channel);
            candidates.push_back({spell, priority, damage(spell) / float(occupied)});
        }
        std::stable_sort(candidates.begin(), candidates.end(), PreferCast);
        return candidates;
    }
}

namespace ai::encounterposition
{
    SlotRoute CheckReturn(Player* bot)
    {
        if (!zuljin::Eagle(bot)) return SlotRoute::Default;
        Movement::PointsArray remaining{{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()}};
        for (int32 i = bot->movespline->_currentSplineIdx() + 1; i <= bot->movespline->_Spline().last(); ++i)
            remaining.push_back(bot->movespline->_Spline().getPoint(i));
        return zuljin::EagleReturnSafe(bot, remaining) ? SlotRoute::Ready : SlotRoute::Blocked;
    }
}
