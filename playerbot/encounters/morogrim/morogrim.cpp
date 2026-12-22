#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "playerbot/HealingStrategy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include <map>

namespace ai::morogrim
{
    namespace
    {
        using Point = spread::Point;
        constexpr Point Main{393,-705,-7.80f}, Rear{382,-712,-13.16f};
        // Keep the raid inside the pickup Consecration, including east-side leaks.
        // GetDistance2d(x,y,DIST_CALC_NONE) returns squared yards.
        constexpr float PackRadiusSq=8.f*8.f;
        // Shared handoff and solo coverage when the other tank is unavailable.
        constexpr Point Pack{373,-720,-13.74f};
        constexpr Point RampSide{386,-697,-11.58f};
        // The low-X pack crosses y=-721.5 before it reaches the healers.
        // Place the slow just upstream of the paladin on the walkable bank.
        constexpr Point Intercept{356,-720,-13.77f}, InterceptTrap{354,-720,-13.84f};
        constexpr Point Posts[] = {{370,-722,-13.84f}, {384,-719,-12.6f}};
        // B1 ramp. All four locations have LoS to the tank and all graves.
        constexpr Point Raid[] = {{371,-720,-13.81f}, {372,-720,-13.65f},
                                  {371,-719,-13.84f}, {372,-719,-13.70f}};
        constexpr unsigned Globule = 21913;
        bool Tomb(Unit* u)
        {
            return u->HasAura(37850) || u->HasAura(38023) || u->HasAura(38024) || u->HasAura(38025);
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
        ObjectGuid boss;
        std::map<unsigned, unsigned> healers;
        std::vector<unsigned> openingHealers;
        std::map<unsigned, uint32> lastGrave;
        unsigned main = 0, tank[2]{}, hunter[2]{};
        uint32 checked = 0;
        std::map<ObjectGuid, unsigned> side, incoming;
        uint32 lastSpawn=0;
        std::vector<ObjectGuid> globules;
        bool returning[2]{}, trap[2]{}, shouted[2]{};
        bool paladin[2]{};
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
        unsigned hunters = 0;
        for (auto const& r : roster)
        {
            if (!r.human && r.member.classId == CLASS_HUNTER && hunters < 2)
                s->hunter[hunters++] = r.member.guid;
        }
        // Keep the two shaman available for the pack and raid when possible.
        std::vector<unsigned> healers;
        for (bool shaman : {false,true})
            for (auto const& r : roster)
                if (r.member.healer && !r.human && (r.member.classId==CLASS_SHAMAN)==shaman)
                    healers.push_back(r.member.guid);
        for (unsigned i=0;i<healers.size();++i)
            s->healers[healers[i]]=i<healing::PressureHealers ? mainTank :
                i==healing::PressureHealers ? s->tank[0] : 0;
        // Keep two direct healers in range while the other pair crosses the ramp.
        // The druid can maintain instant HoTs while relocating.
        for (auto const& r:roster)
            if (s->openingHealers.size()<2 && r.member.classId!=CLASS_DRUID &&
                s->healers.count(r.member.guid) && s->healers.at(r.member.guid)==mainTank)
                s->openingHealers.push_back(r.member.guid);
        return s;
    }

    namespace
    {
        Creature* Active(Player* bot, State const& s)
        {
            Creature* boss = bot->GetMap()->GetCreature(s.boss);
            return boss && boss->IsAlive() && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode() ? boss : nullptr;
        }

        bool Available(Player* bot, State const& s, unsigned lane)
        {
            Player* tank=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s.tank[lane]));
            // A grave victim is still away from the pack after the stun
            // expires. Hand the lane back when the tank reaches the ramp.
            return tank && tank->IsAlive() && !Tomb(tank) && !tank->IsFalling()
                && tank->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE)<=22.f*22.f;
        }

        void Observe(Creature* boss, State& s)
        {
            uint32 const now = WorldTimer::getMSTime();
            if (s.checked && WorldTimer::getMSTimeDiff(s.checked,now) < 200) return;
            s.checked = now;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,{Lurker,Globule},85.0f);
            s.globules.clear();
            for (Creature* add : nearby)
            {
                if (!add->IsAlive() || add->GetSpawnerGuid() != s.boss) continue;
                if (add->GetEntry() == Globule) s.globules.push_back(add->GetObjectGuid());
                else if (s.side.emplace(add->GetObjectGuid(),add->GetPositionX() < 390.f ? 0u : 1u).second)
                {
                    // Each pair of summons is a burst. A survivor from an older
                    // wave still needs damage, but cannot satisfy a new pickup.
                    if (!s.lastSpawn || WorldTimer::getMSTimeDiff(s.lastSpawn,now)>10000)
                    {
                        s.incoming.clear();
                        for (unsigned lane=0;lane<2;++lane)
                            s.returning[lane]=s.trap[lane]=s.shouted[lane]=false;
                    }
                    s.lastSpawn=now;
                    s.incoming.emplace(add->GetObjectGuid(),s.side.at(add->GetObjectGuid()));
                }
            }
            for (auto it = s.side.begin(); it != s.side.end();)
            {
                Creature* add = boss->GetMap()->GetCreature(it->first);
                if (!add || !add->IsAlive()) {s.incoming.erase(it->first); it=s.side.erase(it);}
                else ++it;
            }
            for (unsigned i=0;i<2;++i)
            {
                unsigned seen=0, held=0;
                for (auto const& pair : s.incoming)
                {
                    if (pair.second != i) continue;
                    ++seen;
                    Creature* add = boss->GetMap()->GetCreature(pair.first);
                    Unit* victim = add->GetVictim();
                    if (victim && victim->IsPlayer() && add->IsWithinDistInMap(victim,12.f) &&
                        (victim->GetGUIDLow()==s.tank[0] || victim->GetGUIDLow()==s.tank[1]))
                        ++held;
                }
                if (!seen) s.returning[i]=s.trap[i]=s.shouted[i]=false;
                else if (2*held>=seen) s.returning[i]=true;
            }
        }
    }

    bool HealDuty(Player* bot, Player*& tank, bool& pressure)
    {
        if (bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        if (!s || !Active(bot,*s)) return false;
        auto it=s->healers.find(bot->GetGUIDLow());
        if (it==s->healers.end()) return false;
        tank=it->second ? bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,it->second)) : nullptr;
        if (tank && !tank->IsAlive()) tank=nullptr;
        pressure=tank && it->second==s->main;
        return true;
    }

    bool Engaged(Player* bot)
    {
        if (!bot || bot->GetMapId()!=Map) return false;
        auto s=encountergroup::TideState(bot);
        return s && Active(bot,*s);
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
        // Once both groups reach the rear, let the paladin take over the pack.
        if (!s->tank[lane] || (s->paladin[0] && !s->paladin[1] && target->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE)<=PackRadiusSq))
            lane=0;
        if (!Available(bot,*s,lane) && Available(bot,*s,1-lane)) lane=1-lane;
        return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,s->tank[lane]));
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
                    add->IsWithinDistInMap(bot,12.f) && Owner(bot,add)==bot) targets.push_back(add);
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
        if (intercept ? !At(bot,Intercept) : (!At(bot,Posts[lane]) && !At(bot,Pack))) return true;
        for (auto const& pair:s->side)
            if (Creature* add=bot->GetMap()->GetCreature(pair.first); add && add->IsAlive() &&
                bot->IsWithinDistInMap(add,30.f)) return false;
        return true;
    }

    Creature* DamageFocus(Player* bot, bool& areaReady)
    {
        if (bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss) return nullptr;
        areaReady=false;
        // Let the shared AoE admission check each spell's actual footprint.
        unsigned ready=0;
        for (auto const& pair:s->side)
        {
            Creature* add=bot->GetMap()->GetCreature(pair.first);
            if (!add || !add->IsAlive() || add->GetDistance2d(Pack.x,Pack.y,DIST_CALC_NONE)>PackRadiusSq) continue;
            Unit* tank=add->GetVictim();
            if (tank && tank->IsPlayer() && (tank->GetGUIDLow()==s->tank[0] || tank->GetGUIDLow()==s->tank[1])
                && !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(),bot,add)) ++ready;
        }
        areaReady=ready>=3;
        return boss;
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
        Observe(boss,*s);
        if (id==s->main)
        {
            if (boss->GetVictim()!=bot || boss->getThreatManager().getThreat(bot)<=0.f) return false;
            return Move(ai,Main);
        }
        int const lane=s->Lane(bot);
        if (lane>=0)
        {
            if (bot->GetPositionX()>388.f && bot->GetPositionY()>-696.f)
                return Move(ai,RampSide);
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
            // With just one available tank intercept both lanes at the raid.
            bool const cover=!s->side.empty() && !Available(bot,*s,1-lane);
            bool incoming=cover;
            for (auto const& pair:s->incoming)
                if (pair.second==unsigned(lane)) {incoming=true;break;}
            if (cover || (incoming && !s->returning[lane]))
            {
                Point const& post=cover ? Pack : (lane==0 && s->paladin[0] ? Intercept : Posts[lane]);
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
                if (Move(ai,Point{387,-709,-11.0f})) return true;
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
            else if (Move(ai,s->side.empty() ? Rear : Pack)) return true;
            if (s->paladin[lane] && !s->side.empty() && !bot->HasGCD(nullptr))
            {
                // The GCD ends well before the ground effect's own cooldown.
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id","consecration")->Get();
                return id && bot->IsSpellReady(id) && !HoldConsecration(bot)
                    && ai->CastSpell("consecration",bot);
            }
            return false;
        }
        if (bot->getClass()==CLASS_HUNTER)
            for (unsigned i=0;i<2;++i)
                if (s->hunter[i]==id && !s->trap[i] && !s->returning[i])
                    for (auto const& pair:s->incoming)
                        if (pair.second==i)
                        {
                            Point const& trap=i==0 && s->paladin[0] && Available(bot,*s,1) ? InterceptTrap : Posts[i];
                            if (Move(ai,trap)) return true;
                            if (At(bot,trap) && ai->CastSpell("frost trap",bot)) {s->trap[i]=true;return true;}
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
            if (PlayerbotAI::IsHeal(bot) && bot->GetCurrentSpell(CURRENT_GENERIC_SPELL)) return false;
            // From the pull ledge the direct path can run through the main
            // tank and the frontal wave. Enter along the side of the ramp.
            if (bot->GetPositionX()>388.f && bot->GetPositionY()>-696.f)
                return Move(ai,RampSide);
            return Move(ai,Raid[id%4]);
        }
        // A fixed point on the slope can be in XY reach but outside actual
        // attack range. Leave melee approach and rear chase to CloseToMelee.
        // In particular, do not reserve BossMechanic movement at Rear.
        return false;
    }
}
