#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/BotMovement.h"
#include "Entities/DynamicObject.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "playerbot/HealingStrategy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include <algorithm>
#include <map>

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
        constexpr Point Pack{398,-721,-9.17f};
        // GetDistance2d(x,y,DIST_CALC_NONE) returns squared yards.
        constexpr float PackRadiusSq=8.f*8.f;
        // Lane zero (paladin first) covers the high-X approach.
        constexpr Point Posts[] = {{413,-716,-7.40f}, {382,-716.5f,-13.24f}};
        constexpr Point InterceptTrap{416,-716,-7.44f};
        constexpr unsigned Middle = 2;
        // Navmesh samples around Pack. Movement and facing stay with MoveToPoint.
        constexpr Point Ring[] = {
            {402.50f,-721.f,-8.01f}, {401.18f,-717.82f,-8.29f}, {398.f,-716.50f,-9.10f},
            {394.82f,-717.82f,-10.05f}, {393.50f,-721.f,-10.48f}, {394.82f,-724.18f,-10.15f},
            {398.f,-725.50f,-9.24f}, {401.18f,-724.18f,-8.30f}
        };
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
        ObjectGuid boss, loose;
        Point center=Pack;
        std::map<unsigned, unsigned> healers;
        std::vector<unsigned> openingHealers, directOrder;
        unsigned dedicated[2]{};
        std::map<unsigned, uint32> lastGrave;
        std::vector<unsigned> hunters, refused;
        unsigned main = 0, tank[2]{}, hunter[3]{}, blizzard[3]{};
        bool firstField = false;
        int ringStep = -1;
        uint32 checked = 0;
        std::map<ObjectGuid, unsigned> side, incoming;
        uint32 lastSpawn=0;
        std::vector<ObjectGuid> globules;
        bool returning[2]{}, trap[3]{}, shouted[2]{};
        bool paladin[2]{};
        bool packHeld = true;
        uint32 retreat = 0;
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

        enum class Circle { Return, Hold, Moving };
        Circle CirclePack(PlayerbotAI* ai, State& s)
        {
            Player* bot = ai->GetBot();
            auto* field = Consecration(bot);
            if (!field || field->GetDuration() < 1000 || (!At(bot, Pack) && s.ringStep < 0)
                || !partypos::ReachedPoint2d(field, Pack.x, Pack.y, botmove::MoveOptions{}.tolerance)
                || !ai->CanMove() || ai->IsJumping()) return Circle::Return;

            bool slowed = true;
            Creature* face = nullptr;
            float nearest = PackRadiusSq;
            std::vector<Creature*> close;
            for (auto const& pair : s.side)
            {
                Creature* add = bot->GetMap()->GetCreature(pair.first);
                if (!add || !add->IsAlive() || add->GetVictim() != bot) continue;
                float const distance = add->GetDistance(bot, true, DIST_CALC_NONE);
                if (distance > PackRadiusSq) continue;
                if (add->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) >= 0) slowed = false;
                if (add->CanReachWithMeleeAttack(bot)) close.push_back(add);
                if (!face || distance < nearest) { face = add; nearest = distance; }
            }
            if (!face) return Circle::Return;
            auto holdFacing = [&]()
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                if (!bot->HasInArc(face, 0.5f)) botmove::Face(bot, face);
                return Circle::Hold;
            };
            if (!slowed) return holdFacing();
            // Use the same legal forward/strafe facing the core will send.
            auto safe = [&](Point const& goal)
            {
                float const facing = Movement::MoveSplineInit::PlayerMovementFacing(
                    {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()},
                    {goal.x,goal.y,goal.z}, bot->GetAngle(face));
                for (Creature* add : close)
                    if (std::cos(bot->GetAngle(add) - facing) < -0.001f) return false;
                return true;
            };
            if (s.ringStep < 0)
            {
                for (int i = 0; i < 8; ++i)
                    if (safe(Ring[i])) { s.ringStep = i; break; }
                if (s.ringStep < 0) return holdFacing();
            }
            if (At(bot, Ring[s.ringStep])) s.ringStep = (s.ringStep + 1) % 8;
            auto const& goal = Ring[s.ringStep];
            if (!safe(goal)) return holdFacing();
            auto inside = [field](Movement::PointsArray const& path)
            {
                return std::all_of(path.begin(), path.end(), [field](auto const& p)
                {
                    return field->GetDistance(p.x,p.y,p.z,DIST_CALC_NONE) <= field->GetRadius()*field->GetRadius();
                });
            };
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            botmove::Reserve(bot, MovementOwner::BossMechanic);
            if (!encounterposition::MoveToPoint(bot, goal, inside, face)) return holdFacing();
            dpsfsm::TickTankMovingInstants(ai,true);
            return Circle::Moving;
        }

        void RefreshTraps(Creature* boss, State& s, bool const (&needed)[3])
        {
            std::vector<unsigned> available;
            if (!needed[0] && !needed[1] && !needed[Middle])
            {
                s.hunter[0] = s.hunter[1] = s.hunter[Middle] = 0;
                return;
            }
            auto const* trap = sSpellTemplate.LookupEntry<SpellEntry>(13809);
            if (trap)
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
                        available.push_back(id);
                }
            AssignTraps(s.hunter, needed, available);
        }

        bool CoverSlow(PlayerbotAI* ai, State& s)
        {
            Player* bot = ai->GetBot();
            if (s.incoming.empty() || !encountercombat::HasImprovedBlizzard(bot)) return false;
            for (unsigned lane : {Middle, 0u, 1u})
            {
                if (lane == Middle ? !s.firstField : s.returning[lane]) continue;
                if (lane != Middle && (s.trap[lane] || s.hunter[lane])) continue;
                if (s.blizzard[lane])
                {
                    Player* mage = bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, s.blizzard[lane]));
                    Spell* cast = mage ? mage->GetCurrentSpell(CURRENT_CHANNELED_SPELL) : nullptr;
                    if (cast && sSpellMgr.GetFirstSpellInChain(cast->m_spellInfo->Id) == 10)
                    {
                        if (mage == bot) return true;
                        continue;
                    }
                    s.blizzard[lane] = 0;
                }
                if (bot->IsMoving() || bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()
                    || bot->IsNonMeleeSpellCasted(false, false, true)) continue;
                std::vector<Creature*> fish;
                for (auto const& pair : s.incoming)
                    if (lane == Middle || pair.second == lane)
                        if (Creature* add = bot->GetMap()->GetCreature(pair.first); add && add->IsAlive())
                            fish.push_back(add);
                auto const& post = lane == Middle ? Pack : Posts[lane];
                if (fish.size() >= 2 && encountercombat::TryBlizzardSlow(ai, fish, post.x, post.y, post.z, true))
                {
                    s.blizzard[lane] = bot->GetGUIDLow();
                    return true;
                }
            }
            return false;
        }

        void Observe(Creature* boss, State& s)
        {
            uint32 const now = WorldTimer::getMSTime();
            if (s.checked && WorldTimer::getMSTimeDiff(s.checked,now) < 200) return;
            s.checked = now;
            RefreshHealers(boss,s);
            if (s.retreat && (Available(boss,s,0) || Available(boss,s,1)
                || WorldTimer::getMSTimeDiff(s.retreat,now)>=8000)) s.retreat=0;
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
                        s.incoming.clear();
                        s.refused.clear();
                        s.firstField = false;
                        s.ringStep = -1;
                        s.hunter[Middle] = s.blizzard[Middle] = 0;
                        s.trap[Middle] = false;
                        s.center=Pack;
                        for (unsigned lane=0;lane<2;++lane)
                        {
                            s.returning[lane]=s.trap[lane]=s.shouted[lane]=false;
                            s.hunter[lane]=s.blizzard[lane]=0;
                        }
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
            // Both collectors carry their existing mobs to the same loose add.
            // A fresh approach is not a leak until it reaches the raid or its victim.
            Creature* loose=nullptr;
            unsigned best=0;
            unsigned seen[2]{}, held[2]{};
            s.packHeld=true;
            for (auto const& pair:s.side)
            {
                Creature* add=boss->GetMap()->GetCreature(pair.first);
                if (!add || !add->IsAlive()) continue;
                Unit* victim=add->GetVictim();
                bool const tanked=victim && victim->IsPlayer() &&
                    (victim->GetGUIDLow()==s.tank[0] || victim->GetGUIDLow()==s.tank[1]);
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
            if (loose) s.center={loose->GetPositionX(),loose->GetPositionY(),loose->GetPositionZ()};
            else if (s.side.empty()) { s.center=Pack; s.retreat=0; s.firstField=false; s.ringStep=-1; }
            for (unsigned i=0;i<2;++i)
            {
                if (!seen[i]) s.trap[i]=s.shouted[i]=false;
                if (loose || (seen[i] && held[i]==seen[i])) s.returning[i]=true;
                else if (!seen[i]) s.returning[i]=false;
            }
            RallyInConsecration(boss,s);
            bool const needed[3] = {seen[0] && !s.returning[0] && !s.trap[0],
                                    seen[1] && !s.returning[1] && !s.trap[1],
                                    s.firstField && !s.incoming.empty() && !s.trap[Middle]};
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
        if (!s->loose.IsEmpty())
        {
            Creature* add=bot->GetMap()->GetCreature(s->loose);
            return !add || !bot->IsWithinDistInMap(add,8.f);
        }
        if (lane == 0 && s->firstField) return !At(bot, Pack);
        if (intercept ? !At(bot,Posts[lane]) : (!At(bot,Posts[lane]) && !At(bot,s->center))) return true;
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
        if (s->retreat) return boss; // Don't immediately break the rescue root.
        // Let the shared AoE admission check each spell's actual footprint.
        PackCount counts;
        for (auto const& pair:s->side)
        {
            Creature* add=bot->GetMap()->GetCreature(pair.first);
            if (!add || !add->IsAlive()) continue;
            Unit* tank=add->GetVictim();
            if (!tank || !tank->IsPlayer()) continue;
            int const lane=s->Lane(static_cast<Player*>(tank));
            if (lane < 0) continue;
            bool const middle=add->GetDistance2d(s->center.x,s->center.y,DIST_CALC_NONE)<=PackRadiusSq;
            bool const nearTank=add->GetDistance2d(tank->GetPositionX(),tank->GetPositionY(),DIST_CALC_NONE)<=PackRadiusSq;
            if ((!middle && !nearTank) || AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(),bot,add)) continue;
            if (counts.Add(lane,middle,nearTank)) { areaReady=true; break; }
        }
        return boss;
    }

    bool RescueNova(Player* bot, Unit* target)
    {
        if (!bot || bot->GetMapId()!=Map || bot->getClass()!=CLASS_MAGE) return false;
        auto s=encountergroup::TideState(bot);
        if (!s || !Active(bot,*s) || s->side.empty()) return false;
        for (unsigned id : s->tank)
        {
            Player* tank=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
            if (!tank || !tank->IsAlive() || !Tomb(tank)) return false;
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
        Observe(boss,*s);
        if (id!=s->main && s->Lane(bot)<0 && !s->side.empty())
        {
            // One rank-one root per double grave. Leave the collectors and MT in place.
            if (!s->retreat && bot->getClass()==CLASS_MAGE && bot->HasSpell(122)
                && bot->IsSpellReady(122) && !bot->HasGCD(nullptr) && RescueNova(bot))
            {
                bot->InterruptNonMeleeSpells(false);
                if (ai->CastSpell(122u,bot)) s->retreat=WorldTimer::getMSTime();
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
            if (Creature* loose=LooseTarget(bot))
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
            if (lane == 0 && s->firstField && s->loose.IsEmpty() && !s->side.empty())
            {
                Circle const action = CirclePack(ai, *s);
                if (action != Circle::Return) return action == Circle::Moving;
                s->ringStep = -1;
                if (Move(ai,Pack)) return true;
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
                Point const& trap = i==Middle ? Pack :
                    (i==0 && s->paladin[0] && Available(bot,*s,1) ? InterceptTrap : Posts[i]);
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
