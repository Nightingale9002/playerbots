#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <map>

namespace ai::morogrim
{
    namespace
    {
        using Point = spread::Point;
        constexpr Point Main{393,-705,-7.80f}, Rear{382,-712,-13.16f};
        constexpr Point Posts[] = {{376,-712,-13.16f}, {400,-713,-8.43f}};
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
        unsigned main = 0, tank[2]{}, hunter[2]{};
        uint32 checked = 0;
        std::map<ObjectGuid, unsigned> side;
        std::vector<ObjectGuid> globules;
        bool returning[2]{}, trap[2]{};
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
        unsigned hunters = 0;
        for (auto const& r : roster)
        {
            if (r.member.tank && r.member.guid != mainTank)
            {
                unsigned const lane = r.member.classId == CLASS_PALADIN ? 0 : 1;
                if (!s->tank[lane]) s->tank[lane] = r.member.guid;
            }
            if (!r.human && r.member.classId == CLASS_HUNTER && hunters < 2)
                s->hunter[hunters++] = r.member.guid;
        }
        return s;
    }

    namespace
    {
        Creature* Active(Player* bot, State const& s)
        {
            Creature* boss = bot->GetMap()->GetCreature(s.boss);
            return boss && boss->IsAlive() && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode() ? boss : nullptr;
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
                else s.side.emplace(add->GetObjectGuid(),add->GetPositionX() < 390.f ? 0u : 1u);
            }
            for (auto it = s.side.begin(); it != s.side.end();)
            {
                Creature* add = boss->GetMap()->GetCreature(it->first);
                if (!add || !add->IsAlive()) it = s.side.erase(it);
                else ++it;
            }
            for (unsigned i=0;i<2;++i)
            {
                bool seen=false, held=true;
                for (auto const& pair : s.side)
                {
                    if (pair.second != i) continue;
                    seen=true;
                    Creature* add = boss->GetMap()->GetCreature(pair.first);
                    Unit* victim = add->GetVictim();
                    if (!victim || !victim->IsPlayer() ||
                        (victim->GetGUIDLow()!=s.tank[0] && victim->GetGUIDLow()!=s.tank[1]))
                        held=false;
                }
                if (!seen) s.returning[i]=s.trap[i]=false;
                else if (held) s.returning[i]=true;
            }
        }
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
        if (s->returning[0] && s->returning[1] && target->GetDistance2d(Rear.x,Rear.y,DIST_CALC_NONE)<8.f)
            lane=0;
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
                    add->IsWithinDistInMap(bot,30.f) && Owner(bot,add)==bot) targets.push_back(add);
        return true;
    }

    Creature* DamageFocus(Player* bot, bool& areaReady)
    {
        if (bot->GetMapId()!=Map) return nullptr;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss) return nullptr;
        areaReady=false;
        if (s->side.empty()) return boss;
        for (auto const& pair:s->side)
        {
            Creature* add=bot->GetMap()->GetCreature(pair.first);
            if (!add || !add->IsAlive()) continue;
            Unit* tank=add->GetVictim();
            if (!tank || !tank->IsPlayer() || (tank->GetGUIDLow()!=s->tank[0] && tank->GetGUIDLow()!=s->tank[1])
                || add->GetDistance2d(Rear.x,Rear.y,DIST_CALC_NONE)>8.f
                || AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(),bot,add)) return boss;
        }
        areaReady=true;
        return boss;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (bot->GetMapId()!=Map || !bot->IsAlive() || bot->isRealPlayer() || !bot->GetGroup()) return false;
        auto s=encountergroup::TideState(bot);
        Creature* boss=s ? Active(bot,*s) : nullptr;
        if (!boss || Tomb(bot)) return false;
        Observe(boss,*s);
        unsigned const id=bot->GetGUIDLow();
        if (id==s->main)
        {
            if (boss->GetVictim()!=bot || boss->getThreatManager().getThreat(bot)<=0.f) return false;
            return Move(ai,Main);
        }
        int const lane=s->Lane(bot);
        if (lane>=0)
        {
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
            bool incoming=false;
            for (auto const& pair:s->side)
                if (pair.second==unsigned(lane)) {incoming=true;break;}
            if (incoming && !s->returning[lane])
            {
                if (Move(ai,Posts[lane])) return true;
                if (lane==0 && At(bot,Posts[lane]) && !bot->HasGCD(nullptr))
                    for (auto const& pair:s->side)
                        if (Creature* add=bot->GetMap()->GetCreature(pair.first); pair.second==0 && add &&
                            bot->IsWithinDistInMap(add,18.f) && ai->CastSpell("consecration",bot)) return true;
                return false;
            }
            return Move(ai,Rear);
        }
        if (bot->getClass()==CLASS_HUNTER)
            for (unsigned i=0;i<2;++i)
                if (s->hunter[i]==id && !s->trap[i] && !s->returning[i])
                    for (auto const& pair:s->side)
                        if (pair.second==i)
                        {
                            if (Move(ai,Posts[i])) return true;
                            if (At(bot,Posts[i]) && ai->CastSpell("frost trap",bot)) {s->trap[i]=true;return true;}
                            break;
                        }
        if (PlayerbotAI::IsHeal(bot) || ai->IsRanged(bot)) return Move(ai,Raid[id%4]);
        if (boss->GetDistance2d(Rear.x,Rear.y,DIST_CALC_NONE) <= boss->GetCombinedCombatReach(bot,true))
            return Move(ai,Rear);
        return false;
    }
}
