#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/CombatControl.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/BotMovement.h"
#include "Entities/DynamicObject.h"
#include "Spells/SpellMgr.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "playerbot/HealingStrategy.h"
#include "playerbot/BossHealPriority.h"
#include "playerbot/strategy/AiObjectContext.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ai::morogrim
{
    namespace
    {
        using Point = spread::Point;
        // B2 tank, B1 ranged and healers. Keep the handoff within one
        // Consecration radius of all four raid positions.
        constexpr Point Main{399,-740,-8.05f}, Rear{395,-731,-10.10f};
        constexpr Point Raid[] = {{396,-714,-9.64f}, {397,-714,-9.35f},
                                  {396,-715,-9.66f}, {397,-715,-9.37f}};
        constexpr Point Pack{397,-717,-9.40f};
        // GetDistance2d(x,y,DIST_CALC_NONE) returns squared yards.
        constexpr float PackRadiusSq=8.f*8.f;
        // Lane zero (paladin first) covers the high-X approach.
        constexpr Point Posts[] = {{413,-716,-7.40f}, {382,-716.5f,-13.24f}};
        constexpr Point InterceptTrap{416,-716,-7.44f};
        constexpr unsigned Middle = 2;
        constexpr unsigned Globule = 21913;
        bool Tomb(Unit* u, bool requirePriority = false)
        {
            for (uint32 aura : {37850u, 38023u, 38024u, 38025u})
                if (u->HasAura(aura) && (!requirePriority || bosshealpriority::Rules().count(aura)))
                    return true;
            return false;
        }

        bool At(Player* p, Point const& point)
        {
            return partypos::ReachedPoint2d(p, point.x, point.y, botmove::MoveOptions{}.tolerance);
        }

        bool Move(PlayerbotAI* ai, Point const& point)
        {
            Player* bot = ai->GetBot();
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (At(bot, point))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }
            if (ai->IsJumping() || !ai->CanMove()) return false;
            botmove::Reserve(bot, MovementOwner::BossMechanic);
            bool const moving = botmove::MoveTo(bot, point.x, point.y, point.z);
            if (moving && PlayerbotAI::IsTank(bot)) dpsfsm::TickTankMovingInstants(ai, true);
            return moving;
        }
    }

    // Lifetime follows the existing ready-check snapshot. The map thread
    // updates the wave; callers only retain GUIDs across world updates.
    struct State
    {
        ObjectGuid boss, loose;
        Point center=Pack;
        std::map<unsigned, unsigned> healers;
        std::vector<unsigned> openingHealers, directOrder;
        unsigned dedicated[2]{};
        std::map<unsigned, uint32> lastGrave;
        std::vector<unsigned> hunters, refused;
        unsigned main = 0, tank[2]{}, hunter[3]{};
        bool firstField = false;
        bool graveTrap = false;
        uint32 checked = 0;
        std::map<ObjectGuid, unsigned> side, incoming;
        encountercombat::waves::Pickups collected;
        uint32 lastSpawn=0, waveStart=0;
        std::vector<ObjectGuid> globules;
        bool returning[2]{}, trap[3]{}, shouted[2]{};
        bool paladin[2]{};
        bool packHeld = true, needsSlow = false;
        uint32 retreat = 0;
        uint32 collectorGrave[2]{};
        bool singleRetreat = false, singleUsed = false;
        int Lane(Player* bot) const
        {
            return tank[0] == bot->GetGUIDLow() ? 0 : tank[1] == bot->GetGUIDLow() ? 1 : -1;
        }
    };

    std::shared_ptr<State> Bind(Creature* boss, unsigned mainTank, std::vector<encountergroup::ReadyMember> const& roster)
    {
        auto s = std::make_shared<State>();
        s->boss = boss->GetObjectGuid();
        s->main = mainTank;
        // Fill distinct posts even with two paladins or no paladin.
        unsigned filled=0;
        for (bool paladin : {true,false})
            for (auto const& r : roster)
                if (filled<2 && r.member.tank && r.member.guid!=mainTank &&
                    (r.member.classId==CLASS_PALADIN)==paladin && r.member.guid!=s->tank[0])
                {
                    s->paladin[filled]=paladin;
                    s->tank[filled++]=r.member.guid;
                }
        for (auto const& r : roster)
            if (!r.human && r.member.classId == CLASS_HUNTER)
                s->hunters.push_back(r.member.guid);
        // Prefer direct heals on the boss and leave chain heal available for the raid.
        unsigned hot=0;
        for (bool shaman : {false,true})
            for (auto const& r : roster)
                if (r.member.healer && !r.human && (r.member.classId==CLASS_SHAMAN)==shaman)
                {
                    unsigned const id=r.member.guid;
                    if (!hot && r.member.classId==CLASS_DRUID) hot=id;
                    else s->directOrder.push_back(id);
                }
        if (hot) s->directOrder.push_back(hot);
        bool packAssigned=false;
        for (unsigned id:s->directOrder)
        {
            if (s->openingHealers.size()<2)
            {
                s->dedicated[s->openingHealers.size()]=id;
                s->openingHealers.push_back(id);
                s->healers[id]=mainTank;
            }
            else if (id==hot) s->healers[id]=mainTank;
            else
            {
                s->healers[id]=packAssigned ? 0 : s->tank[0];
                packAssigned=true;
            }
        }
        // Use a raid healer before taking the healer assigned to the pack.
        if (packAssigned && s->tank[0])
            std::stable_partition(s->directOrder.begin(),s->directOrder.end(),
                [&](unsigned id){ return s->healers.at(id)!=s->tank[0]; });
        return s;
    }

    namespace
    {
        Creature* Active(Player* bot, State const& s)
        {
            Creature* boss = bot->GetMap()->GetCreature(s.boss);
            return boss && boss->IsAlive() && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode() ? boss : nullptr;
        }

        bool Available(Unit* bot, State const& s, unsigned lane)
        {
            Player* tank=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s.tank[lane]));
            // A grave victim is still away from the pack after the stun
            // expires. Hand the lane back when the tank reaches the ramp.
            return tank && tank->IsAlive() && !Tomb(tank) && !tank->IsFalling()
                && (tank->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE)<=22.f*22.f ||
                    tank->GetDistance2d(s.center.x,s.center.y,DIST_CALC_NONE)<=22.f*22.f);
        }

        // Share one choice across healers. Ignore short cast/GCD locks: counting
        // those as absences would rotate assignments on every successful heal.
        void RefreshHealers(Creature* boss, State& s)
        {
            Player* tank=boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s.main));
            if (!tank || !tank->IsAlive()) return;
            unsigned count=0;
            for (unsigned id:s.directOrder)
            {
                Player* p=boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
                if (!p || !p->IsAlive() || Tomb(p) || p->IsFalling() ||
                    p->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL) ||
                    p->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_SILENCED) ||
                    !p->IsWithinDistInMap(tank,dpsfsm::HealingTargetRange(p)) ||
                    !p->IsWithinLOSInMap(tank,true)) continue;
                PlayerbotAI* ai=p->GetPlayerbotAI();
                if (!ai) continue;
                char const* heal=p->getClass()==CLASS_PALADIN ? "flash of light" :
                    p->getClass()==CLASS_PRIEST ? "flash heal" :
                    p->getClass()==CLASS_SHAMAN ? "lesser healing wave" : "regrowth";
                uint32 const spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id",heal)->Get();
                SpellEntry const* info=sSpellTemplate.LookupEntry<SpellEntry>(spell);
                if (!info || p->GetPower(POWER_MANA)<Spell::CalculatePowerCost(info,p)) continue;
                s.dedicated[count++]=id;
                if (count==2) break;
            }
            while (count<2) s.dedicated[count++]=0;
        }

        DynamicObject* Consecration(Player* paladin)
        {
            if (!paladin || !paladin->IsAlive() || !paladin->GetPlayerbotAI()) return nullptr;
            uint32 const id = paladin->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<uint32>("spell id","consecration")->Get();
            DynamicObject* field = id ? paladin->GetDynObject(id) : nullptr;
            return field && field->IsInWorld() && field->GetDuration() && field->GetRadius() > 0.f ? field : nullptr;
        }

        void RallyInConsecration(Creature* boss, State& s)
        {
            if (!s.paladin[0] || s.paladin[1] || s.side.empty() || !s.loose.IsEmpty()) return;
            auto* field = Consecration(boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s.tank[0])));
            if (!field) return;
            if (partypos::ReachedPoint2d(field, Posts[0].x, Posts[0].y, botmove::MoveOptions{}.tolerance))
            {
                // Also recognize a field cast by the ordinary tank rotation.
                s.firstField = true;
                s.center = Pack;
            }
            else if (s.returning[1])
                s.center = {field->GetPositionX(), field->GetPositionY(), field->GetPositionZ()};
        }

        // The bear can chase a leak independently. Keep the paladin's field
        // on the raid for adds already in range, including during a grave.
        bool GuardMiddle(Player* bot, State const& s)
        {
            if (s.Lane(bot) != 0 || !s.paladin[0] || s.paladin[1] || s.side.empty()) return false;
            bool const partner = Available(bot, s, 1);
            if (!s.firstField && partner) return false;
            if (s.loose.IsEmpty() || partner) return true;
            Creature* loose = bot->GetMap()->GetCreature(s.loose);
            return loose && loose->GetDistance2d(Pack.x, Pack.y, DIST_CALC_NONE) <= PackRadiusSq;
        }

        Point const& TrapPoint(Unit* member, State const& s, unsigned lane)
        {
            if (lane == Middle) return Pack;
            return lane == 0 && s.paladin[0] && Available(member, s, 1) ? InterceptTrap : Posts[lane];
        }

        void RefreshTraps(Creature* boss, State& s, bool const (&needed)[3])
        {
            std::vector<TrapRunner> available;
            if (!needed[0] && !needed[1] && !needed[Middle])
            {
                s.hunter[0] = s.hunter[1] = s.hunter[Middle] = 0;
                return;
            }
            auto const* trap = sSpellTemplate.LookupEntry<SpellEntry>(13809);
            if (trap)
            {
                Point const& high = TrapPoint(boss, s, 0);
                for (unsigned id : s.hunters)
                {
                    if (std::find(s.refused.begin(), s.refused.end(), id) != s.refused.end()) continue;
                    Player* hunter = boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, id));
                    if (!hunter || !hunter->IsInWorld() || !hunter->IsAlive() || hunter->isRealPlayer() || !hunter->GetPlayerbotAI()
                        || Tomb(hunter) || hunter->IsFalling() || hunter->hasUnitState(UNIT_STAT_ROOT) || hunter->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                        || !hunter->HasSpell(trap->Id) || hunter->GetGameObject(trap->Id)) continue;
                    // A normal shot's GCD must not change who is running to the post.
                    uint32 spell, category, gcd;
                    bool permanent;
                    hunter->GetCooldownRemainingMs(*trap, spell, category, gcd, permanent);
                    if (!permanent && !spell && !category && hunter->GetPower(POWER_MANA) >= Spell::CalculatePowerCost(trap, hunter))
                    {
                        float const speed = hunter->GetSpeed(MOVE_RUN);
                        if (speed <= 0.f) continue;
                        auto eta = [&](Point const& point)
                        {
                            return std::sqrt(hunter->GetDistance2d(point.x, point.y, DIST_CALC_NONE)) / speed;
                        };
                        available.push_back({id, {eta(high), eta(Posts[1]), eta(Pack)}});
                    }
                }
            }
            AssignTraps(s.hunter, needed, available);
        }

        bool CoverSlow(PlayerbotAI* ai, State& s)
        {
            if (s.side.empty()) return false;
            std::vector<Creature*> fish;
            for (auto const& pair : s.side)
                if (Creature* add = ai->GetBot()->GetMap()->GetCreature(pair.first); add && add->IsAlive())
                    fish.push_back(add);
            return encountercombat::TryPackSlow(ai, fish, s.collected);
        }

        void Observe(Player* member, Creature* boss, State& s)
        {
            uint32 const now = WorldTimer::getMSTime();
            if (s.checked && WorldTimer::getMSTimeDiff(s.checked,now) < 200) return;
            s.checked = now;
            RefreshHealers(boss,s);
            // The explosion removes the grave before the collector lands.
            unsigned trapped = 0;
            for (unsigned lane=0;lane<2;++lane)
            {
                Player* tank=boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s.tank[lane]));
                if (tank && tank->IsAlive() && Tomb(tank))
                {
                    ++trapped;
                    s.collectorGrave[lane]=now;
                }
                else if (s.collectorGrave[lane] && (Available(boss,s,lane)
                    || WorldTimer::getMSTimeDiff(s.collectorGrave[lane],now)>=2500)) s.collectorGrave[lane]=0;
            }
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,{Lurker,Globule},85.0f);
            s.globules.clear();
            for (Creature* add : nearby)
            {
                if (!add->IsAlive() || add->GetSpawnerGuid() != s.boss) continue;
                if (add->GetEntry() == Globule) s.globules.push_back(add->GetObjectGuid());
                else if (s.side.emplace(add->GetObjectGuid(),add->GetPositionX() > Pack.x ? 0u : 1u).second)
                {
                    // Each pair of summons is a burst. A survivor from an older
                    // wave still needs damage, but cannot satisfy a new pickup.
                    if (!s.lastSpawn || WorldTimer::getMSTimeDiff(s.lastSpawn,now)>10000)
                    {
                        s.waveStart=now;
                        s.singleUsed=false;
                        s.incoming.clear();
                        s.refused.clear();
                        s.firstField = false;
                        s.graveTrap = false;
                        s.hunter[Middle] = 0;
                        s.trap[Middle] = false;
                        s.center=Pack;
                        for (unsigned lane=0;lane<2;++lane)
                        {
                            s.returning[lane]=s.trap[lane]=s.shouted[lane]=false;
                            s.hunter[lane]=0;
                        }
                    }
                    s.lastSpawn=now;
                    s.incoming.emplace(add->GetObjectGuid(),s.side.at(add->GetObjectGuid()));
                }
            }
            for (auto it = s.side.begin(); it != s.side.end();)
            {
                Creature* add = boss->GetMap()->GetCreature(it->first);
                if (!add || !add->IsAlive() || !add->IsInCombat() || add->GetCombatManager().IsInEvadeMode())
                {
                    s.collected.erase(it->first);
                    if (add && add->IsAlive()) { ++it; continue; }
                    s.incoming.erase(it->first);
                    it=s.side.erase(it);
                }
                else ++it;
            }
            // Both collectors carry their existing mobs to the same loose add.
            // A fresh approach is not a leak until it reaches the raid or its victim.
            Creature* loose=nullptr;
            unsigned best=0;
            unsigned seen[2]{}, held[2]{};
            s.packHeld=true;
            s.needsSlow=std::any_of(s.side.begin(),s.side.end(),[&](auto const& pair)
            {
                Creature* add=boss->GetMap()->GetCreature(pair.first);
                return add && add->IsAlive() && add->IsInCombat() && !add->GetCombatManager().IsInEvadeMode()
                    && !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))
                    && !tanksplit::WaveHeldByParty(member,add);
            });
            for (auto const& pair:s.side)
            {
                Creature* add=boss->GetMap()->GetCreature(pair.first);
                if (!add || !add->IsAlive()) continue;
                Unit* victim=add->GetVictim();
                bool const tanked=victim && victim->IsPlayer() &&
                    (victim->GetGUIDLow()==s.tank[0] || victim->GetGUIDLow()==s.tank[1]);
                encountercombat::waves::ObservePickup(s.collected, add,
                    tanked ? static_cast<Player*>(victim) : nullptr);
                // A healer walking to Rear can intercept both lanes before
                // Consecration. Keep the raid position until every add is held.
                if (!tanked || !add->IsWithinDistInMap(victim,12.f)) s.packHeld=false;
                if (s.incoming.count(pair.first))
                {
                    ++seen[pair.second];
                    if (tanked && add->IsWithinDistInMap(victim,12.f)) ++held[pair.second];
                }
                if (tanked || !victim || !victim->IsAlive() || !victim->IsPlayer() ||
                    victim->GetGUIDLow()==s.main) continue;
                float const distance=add->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE);
                bool const melee=add->CanReachWithMeleeAttack(victim);
                if (!melee && distance>PackRadiusSq && (!s.returning[pair.second] || distance>22.f*22.f)) continue;
                unsigned const score=(melee ? 4u : 0u) + (PlayerbotAI::IsHeal(static_cast<Player*>(victim)) ? 2u : 0u)
                    + (pair.first==s.loose ? 1u : 0u);
                if (!loose || score>best) { loose=add; best=score; }
            }
            s.loose=loose ? loose->GetObjectGuid() : ObjectGuid();
            if (s.retreat)
            {
                bool const recovered=s.singleRetreat ? (s.packHeld || (Available(boss,s,0) && Available(boss,s,1)))
                    : (Available(boss,s,0) || Available(boss,s,1));
                if (recovered || WorldTimer::getMSTimeDiff(s.retreat,now)>=(s.singleRetreat ? 2500u : 8000u))
                    s.retreat=0;
            }
            if (loose && loose->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE)>PackRadiusSq)
                s.center={loose->GetPositionX(),loose->GetPositionY(),loose->GetPositionZ()};
            else if (loose || (s.firstField && !s.side.empty())) s.center=Pack;
            else if (s.side.empty()) { s.center=Pack; s.retreat=0; s.firstField=false; }
            for (unsigned i=0;i<2;++i)
            {
                if (!seen[i]) s.trap[i]=s.shouted[i]=false;
                if (loose || (seen[i] && held[i]==seen[i])) s.returning[i]=true;
                else if (!seen[i]) s.returning[i]=false;
            }
            RallyInConsecration(boss,s);
            // Two graves can prevent the opening field entirely. Reserve the
            // third hunter after both lanes are known, through the knockback.
            if (trapped == 2 && seen[0] && seen[1] && !s.returning[0] && !s.returning[1])
                s.graveTrap = true;
            if (s.incoming.empty() || (s.returning[0] && s.returning[1])) s.graveTrap = false;
            bool const needed[3] = {seen[0] && !s.returning[0] && !s.trap[0],
                                    seen[1] && !s.returning[1] && !s.trap[1],
                                    (s.firstField || s.graveTrap) && !s.incoming.empty() && !s.trap[Middle]};
            RefreshTraps(boss, s, needed);
        }
    }

    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated)
    {
        if (bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        if (!s || !Active(bot,*s)) return false;
        auto it=s->healers.find(bot->GetGUIDLow());
        if (it==s->healers.end()) return false;
        dedicated=it->first==s->dedicated[0] || it->first==s->dedicated[1];
        unsigned const patient=dedicated ? s->main : it->second;
        tank=patient ? bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,patient)) : nullptr;
        if (tank && !tank->IsAlive()) tank=nullptr;
        pressure=tank && patient==s->main;
        return true;
    }

    uint32 WaveStart(Player* bot)
    {
        auto s=encountergroup::TideState(bot);
        return s ? s->waveStart : 0;
    }

    bool NeedsPackSlow(Player* bot)
    {
        auto s=encountergroup::TideState(bot);
        return s && s->needsSlow;
    }

    bool Engaged(Player* bot)
    {
        if (!bot || bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        return s && Active(bot,*s);
    }

    encountercombat::ThreatDecision PackThreat(Player* bot, Unit* target)
    {
        // Only Tidewalker's own murlocs may keep burning after a verified OT.
        if (!target || target->GetEntry() != Lurker || bot->GetMapId() != Map
            || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || !target->IsInCombat() || target->GetCombatManager().IsInEvadeMode()
            || PlayerbotAI::IsTank(bot) || combatcontrol::IsImmuneToTaunt(target)) return {};
        auto s=encountergroup::TideState(bot);
        if (!s || target->GetSpawnerGuid()!=s->boss || !Active(bot,*s)) return {};
        ObjectGuid const guid=target->GetObjectGuid();
        Unit* victim=target->GetVictim();
        // Admission may see a new pickup between the 200 ms observations.
        if (s->side.count(guid))
        {
            Player* player = victim && victim->IsPlayer() ? static_cast<Player*>(victim) : nullptr;
            encountercombat::waves::ObservePickup(s->collected, target,
                player && s->Lane(player)>=0 ? player : nullptr);
        }
        auto const it = s->collected.find(guid);
        if (it == s->collected.end()) return {encountercombat::ThreatAction::Hold, true};
        return {it->second.clear ? encountercombat::ThreatAction::Allow : encountercombat::ThreatAction::Default, true};
    }

    bool ManagesSummon(Player* bot, Creature* enemy)
    {
        if (enemy->GetMapId()!=Map || (enemy->GetEntry()!=Lurker && enemy->GetEntry()!=Globule)) return false;
        auto s=encountergroup::TideState(bot);
        return s && enemy->GetSpawnerGuid()==s->boss && Active(bot,*s);
    }

    Player* Owner(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetEntry()!=Lurker || bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        if (!s || target->GetSpawnerGuid()!=s->boss) return nullptr;
        auto it=s->side.find(target->GetObjectGuid());
        if (it==s->side.end()) return nullptr;
        unsigned lane=it->second;
        // A loose add keeps its rescuer until it is back on a tank.
        Unit* victim=target->GetVictim();
        bool const held=victim && victim->IsPlayer() &&
            (victim->GetGUIDLow()==s->tank[0] || victim->GetGUIDLow()==s->tank[1]);
        if (!s->tank[lane] || (held && s->paladin[0] && !s->paladin[1] &&
            target->GetDistance2d(s->center.x,s->center.y,DIST_CALC_NONE)<=PackRadiusSq))
            lane=0;
        if (!Available(bot,*s,lane) && Available(bot,*s,1-lane)) lane=1-lane;
        return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s->tank[lane]));
    }

    Creature* LooseTarget(Player* bot)
    {
        if (bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        if (!s || s->Lane(bot)<0 || s->loose.IsEmpty() || !Active(bot,*s)) return nullptr;
        Creature* add=bot->GetMap()->GetCreature(s->loose);
        return add && add->IsAlive() ? add : nullptr;
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        if (bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss) return false;
        if (bot->GetGUIDLow()==s->main) targets.push_back(boss);
        else
            for (auto const& pair:s->side)
                if (Creature* add=bot->GetMap()->GetCreature(pair.first); add && add->IsAlive() &&
                    (pair.first==s->loose || add->IsWithinDistInMap(bot,12.f)) && Owner(bot,add)==bot)
                {
                    if (pair.first==s->loose) targets.insert(targets.begin(),add);
                    else targets.push_back(add);
                }
        return true;
    }

    Creature* RecoveryBoss(Player* bot)
    {
        if (!bot || bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        if (!s || s->Lane(bot)<0 || !s->side.empty() || !s->globules.empty()) return nullptr;
        Creature* boss=Active(bot,*s);
        if (!boss || !boss->GetVictim() || boss->GetVictim()->GetGUIDLow()!=s->main) return nullptr;
        auto& threat=boss->getThreatManager();
        float const lead=threat.getThreat(boss->GetVictim());
        return lead>0.f && threat.getThreat(bot)<AttackAction::ThreatCeiling(bot,lead) ? boss : nullptr;
    }

    bool Collecting(Player* bot)
    {
        if (!bot || bot->GetMapId()!=Map || bot->getClass()!=CLASS_PALADIN) return false;
        auto s=encountergroup::TideState(bot);
        return s && s->Lane(bot)>=0 && !s->side.empty() && Active(bot,*s);
    }

    bool HoldConsecration(Player* bot)
    {
        if (bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        if (!s || s->Lane(bot)<0 || !Active(bot,*s)) return false;
        // Do not spend the first field at the raid while stepping out to intercept.
        int const lane=s->Lane(bot);
        bool const intercept=lane==0 && s->paladin[0] && !s->returning[0] && Available(bot,*s,1)
            && std::any_of(s->incoming.begin(),s->incoming.end(),[](auto const& pair){return pair.second==0;});
        bool const guard = GuardMiddle(bot, *s);
        if (guard)
        {
            if (!At(bot, Pack)) return true;
            if (s->firstField) return false;
        }
        else if (!s->loose.IsEmpty())
        {
            Creature* add=bot->GetMap()->GetCreature(s->loose);
            return !add || !bot->IsWithinDistInMap(add,8.f);
        }
        if (!guard && (intercept ? !At(bot,Posts[lane]) : (!At(bot,Posts[lane]) && !At(bot,s->center)))) return true;
        // The high-X wave reaches 50 yd about 6.8 s after spawn. Its first
        // ticks still hit the approach, while the cooldown finishes near 15 s.
        auto const& targets = intercept ? s->incoming : s->side;
        for (auto const& pair:targets)
        {
            if (intercept && pair.second != 0) continue;
            if (Creature* add=bot->GetMap()->GetCreature(pair.first); add && add->IsAlive() &&
                bot->IsWithinDistInMap(add,intercept ? 50.f : 30.f)) return false;
        }
        return true;
    }

    Creature* DamageFocus(Player* bot, bool& areaReady)
    {
        if (bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss) return nullptr;
        // This only offers an add target. Each spell still needs its own safe
        // footprint; a lone survivor can be finished with a direct attack.
        areaReady=false;
        for (auto const& entry:s->collected)
            if (Creature* add=bot->GetMap()->GetCreature(entry.first); add && add->IsAlive()
                && add->IsInCombat() && !add->GetCombatManager().IsInEvadeMode()
                && !(s->retreat && add->HasAuraType(SPELL_AURA_MOD_ROOT)))
            {
                areaReady=true;
                break;
            }
        return boss;
    }

    // A single grave only warrants a root when multiple fish from the
    // unattended lane are reaching the same healer. Never strand a pickup.
    static bool SingleGraveLeak(Player* bot, State const& s, Player* guard, unsigned missing)
    {
        if (!At(guard,Pack) || guard->IsMoving()) return false;
        float const radius=encountercombat::RescueNovaRadius(bot);
        if (radius<=0.f) return false;
        std::map<unsigned,unsigned> pressure;
        bool rescue=false;
        for (auto const& pair:s.side)
        {
            Creature* add=bot->GetMap()->GetCreature(pair.first);
            if (!add || !add->IsAlive()) continue;
            float const reach=radius+add->GetCombatReach();
            if (bot->GetDistance(add,true,DIST_CALC_NONE)>reach*reach) continue;
            Unit* victim=add->GetVictim();
            if (!victim || !victim->IsAlive() || !victim->IsPlayer()) continue;
            Player* player=static_cast<Player*>(victim);
            if (s.Lane(player)>=0 || player->GetGUIDLow()==s.main)
            {
                if (player!=guard || !add->CanReachWithMeleeAttack(guard)) return false;
                continue;
            }
            if (pair.second!=missing || !s.incoming.count(pair.first) || !PlayerbotAI::IsHeal(player)
                || player->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL) || !add->IsWithinDistInMap(player,10.f)
                || add->HasAuraType(SPELL_AURA_MOD_ROOT) || add->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                || !bot->IsWithinLOSInMap(add,true)) continue;
            if (++pressure[player->GetGUIDLow()]>=2) rescue=true;
        }
        return rescue;
    }

    bool RescueNova(Player* bot, Unit* target)
    {
        if (!bot || bot->GetMapId()!=Map || bot->getClass()!=CLASS_MAGE) return false;
        auto s=encountergroup::TideState(bot);
        if (!s || !Active(bot,*s) || s->side.empty()) return false;
        Player* tanks[2]{};
        for (unsigned i=0;i<2;++i)
        {
            tanks[i]=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s->tank[i]));
            if (!tanks[i] || !tanks[i]->IsAlive()) return false;
        }
        if (!Tomb(tanks[0]) || !Tomb(tanks[1]))
        {
            if (s->singleUsed || s->retreat || (!s->collectorGrave[0] && !s->collectorGrave[1])) return false;
            unsigned const missing=s->collectorGrave[0] ? 0u : 1u;
            if (Available(bot,*s,missing) || !Available(bot,*s,1-missing)) return false;
            // The cast gate below validates the complete ring. A per-target
            // threat query must never grant an exception to an unrelated mob.
            if (target) return s->side.count(target->GetObjectGuid())!=0;
            return SingleGraveLeak(bot,*s,tanks[1-missing],missing);
        }
        // Native target admission runs separately for each victim.
        if (target) return s->side.count(target->GetObjectGuid())!=0;
        if (s->retreat) return false;
        for (auto const& pair:s->side)
        {
            Creature* add=bot->GetMap()->GetCreature(pair.first);
            if (add && add->IsAlive() && !add->HasAuraType(SPELL_AURA_MOD_ROOT)
                && bot->IsWithinDistInMap(add,10.f) && bot->IsWithinLOSInMap(add,true)) return true;
        }
        return false;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (bot->GetMapId()!=Map || !bot->IsAlive() || bot->isRealPlayer() || !bot->GetGroup()) return false;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss) return false;
        unsigned const id=bot->GetGUIDLow();
        if (Tomb(bot))
        {
            if (bot->getClass()!=CLASS_MAGE) return false;
            s->lastGrave[id]=WorldTimer::getMSTime();
            return !bot->HasGCD(nullptr) && !bot->HasAura(45438) && ai->CastSpell("ice block",bot);
        }
        // Blink moves the stun victim but does not cancel the explosion.
        // Wait for actual knockback before using it to break the fall.
        auto grave=s->lastGrave.find(id);
        if (grave!=s->lastGrave.end())
        {
            if (WorldTimer::getMSTimeDiff(grave->second,WorldTimer::getMSTime())>2500 || bot->HasAura(45438))
                s->lastGrave.erase(grave);
            else if (bot->IsFalling() && !bot->HasGCD(nullptr))
            {
                bot->SetFacingTo(bot->GetAngle(Raid[0].x,Raid[0].y));
                if (ai->CastSpell("blink",bot))
                {
                    s->lastGrave.erase(grave);
                    return true;
                }
            }
        }
        Observe(bot,boss,*s);
        if (id!=s->main && s->Lane(bot)<0 && !s->side.empty())
        {
            // Leave the collectors and MT in place. Check the whole footprint
            // before cancelling the mage's current spell.
            if (!s->retreat && bot->getClass()==CLASS_MAGE && bot->HasSpell(122)
                && bot->IsSpellReady(122) && !bot->HasGCD(nullptr) && RescueNova(bot)
                && dpsfsm::CanStartDamageArea(bot,sSpellTemplate.LookupEntry<SpellEntry>(122),bot))
            {
                bot->InterruptNonMeleeSpells(false);
                if (ai->CastSpell(122u,bot))
                {
                    s->singleRetreat=Available(bot,*s,0) || Available(bot,*s,1);
                    if (s->singleRetreat) s->singleUsed=true;
                    s->retreat=WorldTimer::getMSTime();
                }
            }
            if (s->retreat && (PlayerbotAI::IsHeal(bot) || ai->IsRanged(bot)))
            {
                if (bot->IsNonMeleeSpellCasted(false,false,true))
                {
                    if (PlayerbotAI::IsHeal(bot)) return false;
                    if (!At(bot,Rear)) bot->InterruptNonMeleeSpells(false);
                }
                return Move(ai,Rear);
            }
        }
        if (id==s->main)
        {
            if (boss->GetVictim()!=bot || boss->getThreatManager().getThreat(bot)<=0.f) return false;
            return Move(ai,Main);
        }
        int const lane=s->Lane(bot);
        if (lane>=0)
        {
            Creature* recovery=RecoveryBoss(bot);
            if (!recovery && bot->GetVictim()==boss)
                dpsfsm::SuspendOffense(bot);
            // An orb hits one player and stuns for 8 seconds. Do not drag
            // the pack or the raid after it. Intercept from the rear only
            // when free, healthy and already close to the incoming orb.
            if (s->side.empty() && bot->GetHealth()>7437 && ai->CanMove())
                for (ObjectGuid const guid:s->globules)
                {
                    Creature* orb=bot->GetMap()->GetCreature(guid);
                    if (!orb || !orb->IsAlive() || !bot->IsWithinDistInMap(orb,18.f) ||
                        (orb->GetPositionY() < -723.f ? 0 : 1) != lane) continue;
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    if (bot->IsWithinDistInMap(orb,5.f))
                    {
                        botmove::Hold(bot,MovementOwner::BossMechanic);
                        return false;
                    }
                    return botmove::MoveTo(bot,orb,2.f);
                }
            // Keep normal rescue skills available while the encounter owns the chase.
            bool const guard = GuardMiddle(bot, *s);
            if (Creature* loose = guard ? nullptr : LooseTarget(bot))
            {
                auto& motion=*bot->GetMotionMaster();
                MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
                if (!bot->CanReachWithMeleeAttack(loose))
                {
                    if (ai->CanMove() && !ai->IsJumping() &&
                        !(motion.GetCurrentMovementGeneratorType()==CHASE_MOTION_TYPE &&
                          motion.GetCurrent() && motion.GetCurrent()->GetCurrentTarget()==loose) &&
                        partypos::SafeFromHazards(bot,loose->GetPositionX(),loose->GetPositionY()))
                        motion.MoveChase(loose);
                    return dpsfsm::TickTankMovingInstants(ai,true);
                }
                botmove::Hold(bot,MovementOwner::BossMechanic);
            }
            // With just one available tank intercept both lanes at the raid.
            bool const cover=!s->side.empty() && !Available(bot,*s,1-lane);
            bool incoming=cover;
            for (auto const& pair:s->incoming)
                if (pair.second==unsigned(lane)) {incoming=true;break;}
            if (guard)
            {
                if (Move(ai,Pack)) return true;
                if (!At(bot,Pack)) return false;
                if (Unit* victim = bot->GetVictim(); victim && !bot->HasInArc(victim))
                    botmove::Face(bot,victim);
            }
            else if (s->loose.IsEmpty() && !s->returning[lane] && (cover || incoming))
            {
                Point const& post=cover ? Pack : Posts[lane];
                if (Move(ai,post)) return true;
                if (!At(bot,post)) return false;
                bool const bear=bot->getClass()==CLASS_DRUID;
                if ((bear || bot->getClass()==CLASS_WARRIOR) && !s->shouted[lane] && !bot->HasGCD(nullptr))
                {
                    char const* shout=bear ? "demoralizing roar" : "demoralizing shout";
                    uint32 const spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id",shout)->Get();
                    SpellEntry const* info=sSpellTemplate.LookupEntry<SpellEntry>(spell);
                    if (info && bot->GetPower(POWER_RAGE)<Spell::CalculatePowerCost(info,bot))
                    {
                        if (ai->CastSpell(bear ? "enrage" : "bloodrage",bot)) return true;
                    }
                    else if (info)
                    {
                        unsigned close=0;
                        for (auto const& pair:s->incoming)
                            if (cover || pair.second==unsigned(lane))
                                if (Creature* add=bot->GetMap()->GetCreature(pair.first); add && bot->IsWithinDistInMap(add,10.f))
                                    ++close;
                        if (close>=3 && ai->CastSpell(shout,bot))
                        {
                            s->shouted[lane]=true;
                            return true;
                        }
                    }
                }
            }
            else if (recovery)
            {
                if (Move(ai,Rear)) return true;
                // The main tank retains ownership. Bank rage through white swings
                // only, including the first swing after leaving the previous pack.
                if (bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
                    bot->InterruptSpell(CURRENT_MELEE_SPELL,false);
                if (bot->CanAttack(boss) && bot->CanReachWithMeleeAttack(boss))
                {
                    if (!bot->HasInArc(boss)) botmove::Face(bot,boss);
                    if (bot->GetVictim()!=boss || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                        bot->Attack(boss,true);
                }
                return !s->paladin[lane];
            }
            else if (s->loose.IsEmpty() && Move(ai,s->side.empty() ? Rear : s->center)) return true;
            if (s->paladin[lane] && !s->side.empty() && !bot->HasGCD(nullptr))
            {
                // The GCD ends well before the ground effect's own cooldown.
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id","consecration")->Get();
                if (!id || !bot->IsSpellReady(id) || HoldConsecration(bot)
                    || !ai->CastSpell("consecration",bot)) return false;
                if (!lane && !s->paladin[1] && At(bot,Posts[0]) && s->loose.IsEmpty())
                {
                    s->firstField = true;
                    s->center = Pack;
                }
                return true;
            }
            return false;
        }
        if (bot->getClass()==CLASS_MAGE && CoverSlow(ai, *s)) return true;
        if (bot->getClass()==CLASS_HUNTER && !s->incoming.empty())
            for (unsigned i=0;i<3;++i)
            {
                if (s->hunter[i]!=id || s->trap[i] || (i!=Middle && s->returning[i])) continue;
                Point const& trap = TrapPoint(bot, *s, i);
                if (Move(ai,trap)) return true;
                if (!At(bot,trap)) break;
                if (bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()
                    || bot->IsNonMeleeSpellCasted(false, false, true)) return true;
                if (ai->CastSpell("frost trap",bot)) {s->trap[i]=true;return true;}
                s->refused.push_back(id);
                s->hunter[i] = 0;
                break;
            }
        if (std::find(s->openingHealers.begin(),s->openingHealers.end(),id)!=s->openingHealers.end())
        {
            Player* tank=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s->main));
            bool moving=false;
            for (auto const& duty:s->healers)
            {
                if (duty.second!=s->main || std::find(s->openingHealers.begin(),s->openingHealers.end(),duty.first)!=s->openingHealers.end())
                    continue;
                Player* peer=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,duty.first));
                if (peer && peer->IsAlive() && !Tomb(peer) && !At(peer,Raid[duty.first%4])) moving=true;
            }
            if (moving && s->side.empty() && tank && tank->IsAlive() && bot->IsWithinDistInMap(tank,40.f)
                && bot->IsWithinLOSInMap(tank,true))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                dpsfsm::TickStationaryEncounterHealing(ai,true);
                return true;
            }
            if (!moving || !s->side.empty()) s->openingHealers.clear();
        }
        if (PlayerbotAI::IsHeal(bot) || ai->IsRanged(bot))
        {
            if (PlayerbotAI::IsHeal(bot))
            {
                if (bot->IsNonMeleeSpellCasted(false, false, true)) return false;
                if (s->packHeld && bot->GetVictim()==boss && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                {
                    if (dpsfsm::HasPendingEmergencyHeal(ai))
                    {
                        dpsfsm::TickStationaryEncounterHealing(ai,true);
                        if (ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true)) return true;
                        if (bot->GetVictim()!=boss) return false;
                    }
                    return Move(ai,Rear);
                }
            }
            return Move(ai,Raid[id%4]);
        }
        // A fixed point on the slope can be in XY reach but outside actual
        // attack range. Leave melee approach and rear chase to CloseToMelee.
        // In particular, do not reserve BossMechanic movement at Rear.
        return false;
    }
}

bool ai::morogrim::UseMarkedHealRange(Player* bot, Unit* patient)
{
    // The third grave is within direct heal range from the raid posts,
    // but outside the usual working distance for several healers.
    return bot && bot->GetMapId() == morogrim::Map && patient && patient->IsPlayer()
        && patient->IsAlive() && patient->GetHealth() < patient->GetMaxHealth()
        && bot->IsInMap(patient) && morogrim::Tomb(patient, true) && morogrim::Engaged(bot);
}
