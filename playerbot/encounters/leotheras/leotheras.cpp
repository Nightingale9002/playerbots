#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/CombatResourcePolicy.h"
#include "playerbot/BotMovement.h"
#include "playerbot/PartySupply.h"
#include "playerbot/HunterMisdirection.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/TankSplit.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/coilfang_reservoir/serpent_shrine/serpent_shrine.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include <chrono>
#include "MotionGenerators/TargetedMovementGenerator.h"

namespace ai::leotheras
{
    namespace
    {
        constexpr unsigned MapId=548, Leo=21215, Shadow=21875, Inner=21857;
        constexpr unsigned Binder=21806, Banished=37546;
        constexpr unsigned Spin=37640, Whisper=37676, Demon=37673;
        constexpr int StopBeforeResetMs=2500;

        bool Splitting(Creature* boss)
        {
            return boss->GetHealthPercent()<15.f && boss->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_UNINTERACTIBLE);
        }

        Creature* Active(Player* bot, bool includeSplit=false)
        {
            if (!bot || bot->GetMapId()!=MapId || !bot->GetGroup() || !bot->IsInWorld()) return nullptr;
            auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Leo,true) : nullptr;
            return boss && boss->IsAlive() && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode()
                // The transformation clears the victim and threat values.
                // Membership survives even when the amount is zero.
                && ((includeSplit && Splitting(boss) && boss->getThreatManager().HasThreat(bot))
                    || partypos::EngagedByParty(bot,boss)) ? boss : nullptr;
        }

        // Spell 37641 uses SpellRadius 13 (10 yd). Look for a neighbour
        // in the same sweep, including a destination already being taken.
        constexpr float Sweep=10.f;
        bool Flank(Player* bot, Unit* source, G3D::Vector3& side)
        {
            float const dx=bot->GetPositionX()-source->GetPositionX();
            float const dy=bot->GetPositionY()-source->GetPositionY();
            float const length=std::hypot(dx,dy);
            if (length<1.f) return false;
            float best=2.f*Sweep;
            float sign=0.f;
            for (GroupReference* it=bot->GetGroup()->GetFirstMember();it;it=it->next())
            {
                Player* p=it->getSource();
                if (!p || p==bot || !p->IsAlive() || !p->IsInMap(bot) || p->IsGameMaster()) continue;
                auto const pos=p->movespline->Finalized()
                    ? G3D::Vector3(p->GetPositionX(),p->GetPositionY(),p->GetPositionZ())
                    : p->movespline->FinalDestination();
                float const x=pos.x-bot->GetPositionX(), y=pos.y-bot->GetPositionY();
                float const across=(dx*y-dy*x)/length;
                float const distance=std::hypot(x,y);
                if (std::abs(across)>=Sweep || distance>=best) continue;
                best=distance;
                bool const left=std::abs(across)<0.1f ? bot->GetGUIDLow()<p->GetGUIDLow() : across<0.f;
                sign=left ? 1.f : -1.f;
            }
            if (!sign) return false;
            side=G3D::Vector3(-sign*dy/length,sign*dx/length,0.f);
            return true;
        }

        botmove::HazardEscape Retreat(Player* bot, Unit* source, std::vector<hazard::Hazard> const& hazards)
        {
            // Reuse the live route between planning frames. A new retreat
            // starts at the nearest exit after a successful retreat.
            if (!movementplanning::Frame::Allowed())
                return botmove::EscapeFromHazards(bot,hazards);
            botmove::HazardEscapeSearch search;
            search.maxQueries=3;
            G3D::Vector3 side;
            if (Flank(bot,source,side))
            {
                // 'towards' selects a half plane. Prefer a flank over the
                // shared radial exit, retaining ordinary safe paths as fallback.
                G3D::Vector3 const center(source->GetPositionX(),source->GetPositionY(),source->GetPositionZ());
                G3D::Vector3 const here(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
                side=center+side*Sweep-(here-center)*0.06f;
                search.towards=&side;
            }
            auto const result=botmove::EscapeFromHazards(bot,hazards,{},search);
            if (result==botmove::HazardEscape::Moving)
                combatmovement::StateOf(bot).escapeHazards.searchCursor=0;
            return result;
        }

        // Only observed aura edges set the origin. Use elapsed local time,
        // never the server's private schedule, to predict the next transition.
        uint32 LocalMs()
        {
            using namespace std::chrono;
            return uint32(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        // Earliest possible starts, measured locally from observed transitions.
#ifdef PRENERF_2_0_3
        constexpr uint32 FirstSpinMin=15000u, RepeatSpinMin=25000u;
#else
        constexpr uint32 FirstSpinMin=18000u, RepeatSpinMin=32000u;
#endif
        constexpr uint32 ReturnSpinMin=1000u, SpreadLead=7000u;

        struct Phase
        {
            uint32 start=0, lastSpin=0;
            bool known=false, demon=false, returning=false, spinning=false, split=false;
        };

        Phase Observe(Unit* boss, uint32 now)
        {
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(boss->GetMap()),
                boss->GetInstanceId(),boss->GetGUIDLow()};
            auto state=encounterstate::SharedStore<Phase>().Get(key,now);
            bool const demon=boss->HasAura(Demon);
            if (boss->HasAura(37546) || !boss->IsInCombat())
                *state=Phase{};
            else
            {
                if (!state->known || state->demon!=demon)
                {
                    bool const returning=state->known && state->demon;
                    *state=Phase{now,0,true,demon,returning,false};
                }
                if (!state->split && boss->GetHealthPercent()<15.f)
                    *state=Phase{now,0,true,demon,true,false,true};
                bool const spin=Whirling(boss);
                if (spin && !state->spinning) state->lastSpin=now;
                state->spinning=spin;
            }
            return *state;
        }

        enum class Forecast { Form, Whirl };
        bool Remaining(Unit* boss, Forecast event, uint32& ms)
        {
            if (!Humanoid(boss)) return false;
            uint32 const now=LocalMs();
            Phase const phase=Observe(boss,now);
            if (!phase.known) return false;
            uint32 elapsed=now-phase.start;
            uint32 duration=60000u;
            if (event==Forecast::Form)
            {
                if (boss->GetHealthPercent()<=15.f) return false;
            }
            else if (phase.lastSpin)
            {
                elapsed=now-phase.lastSpin;
                duration=RepeatSpinMin;
            }
            else
                // First spin after demon form is random. Prepare immediately.
                duration=phase.returning ? ReturnSpinMin : FirstSpinMin;
            ms=elapsed>=duration ? 0u : duration-elapsed;
            return true;
        }

        bool PrepareSpin(Unit* boss)
        {
            uint32 left;
            return Remaining(boss,Forecast::Whirl,left) && left<=SpreadLead;
        }

        // Spread around the open floor. A random pursuit can lead back
        // into the room without asking the new tank to drag the boss.
        constexpr spread::Point RoomCenter{360.f,-410.f,27.35f};
        constexpr float OpeningRadius=30.f, HumanAvoidance=26.f;
        // Reserve room for the tank to move and for hunters to redirect.
        float SectorRadius(Player* p)
        {
            auto* ai=p->GetPlayerbotAI();
            if (PlayerbotAI::IsHeal(p)) return 25.f;
            if (!ai || !ai->IsRanged(p) || p->getClass()==CLASS_HUNTER)
                return OpeningRadius;
            return std::clamp(partypos::RangedRotationRange(p,30.f)-2.f,OpeningRadius,33.f);
        }

        struct Sector
        {
            spread::Point point{};
            bool started=false, staged=false;
        };
        struct Opening
        {
            bool armed=false, regroup=false, preparing=false, pickup=false, split=false;
            uint32 released=0;
            std::map<uint32,Sector> destinations;
            botmove::HazardEscapeBudget departures;
            partypos::CombatPositionSweep casterApproach;
        };

        // Map the full ring onto open bearings. Map 548 Detour rays from
        // RoomCenter reach 33 yd, then at least 15 yd outward within +/-60 deg.
        // Angles run from north towards west. Keep clear of the arc ends.
        struct Arc { float start, span; };
        constexpr Arc arcs[]={{-166,17},{-145,122},{-18,17},{24,37},{70,105}};
        struct Bearings
        {
            Arc const* arcs;
            size_t count;
            float span;
            float RingAngle(float bearing) const
            {
                float offset=0.f;
                for (size_t i=0;i<count;++i)
                    offset+=std::clamp(bearing*(180.f/M_PI_F)-arcs[i].start,0.f,arcs[i].span);
                return offset*(2.f*M_PI_F/span)-M_PI_F;
            }

            float OpenBearing(float angle) const
            {
                float offset=(std::remainder(angle,2.f*M_PI_F)+M_PI_F)*(span/(2.f*M_PI_F));
                for (size_t i=0;i<count;++i)
                {
                    auto const& arc=arcs[i];
                    if (offset<=arc.span) return (arc.start+offset)*(M_PI_F/180.f);
                    offset-=arc.span;
                }
                return arcs[0].start*(M_PI_F/180.f);
            }
        };
        constexpr Bearings floorRing{arcs,std::size(arcs),298.f};

        // A ring centred on the floor collapses to a narrow fan when the
        // holder is outside it. Sample bearings once per group assignment.
        Bearings PickupBearings(Creature* boss, Arc (&open)[36])
        {
            Map* map=boss->GetMap();
            size_t n=0;
            for (int angle=-175;angle<180;angle+=10)
            {
                float const a=angle*M_PI_F/180.f;
                float const dx=std::cos(a), dy=std::sin(a);
                float const x=boss->GetPositionX()+31.f*dx, y=boss->GetPositionY()+31.f*dy;
                float z;
                if (!partypos::TerrainOK(map,boss->GetPositionZ(),x,y,z)
                    || std::abs(z-boss->GetPositionZ())>5.f || !partypos::SlotHasLosTo(boss,map,x,y,z)) continue;
                float const ex=x+15.f*dx, ey=y+15.f*dy;
                float ez;
                if (!partypos::TerrainOK(map,z,ex,ey,ez) || std::abs(ez-z)>5.f
                    || !map->IsInLineOfSight(x,y,z+1.f,ex,ey,ez+1.f,false)) continue;
                open[n++]={float(angle)-5.f,10.f};
            }
            return {open,n,10.f*float(n)};
        }

        void PlaceSector(Opening& opening, spread::Point const& center, Bearings const& ring, float angle, Player* member)
        {
            angle=ring.OpenBearing(angle);
            float const radius=SectorRadius(member);
            auto& point=opening.destinations[member->GetGUIDLow()].point;
            point=center;
            point.x+=radius*std::cos(angle);
            point.y+=radius*std::sin(angle);
        }

        encounterstate::Store<Opening>::Access OpeningFor(Player* bot, bool create)
        {
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(),uint32(bot->GetGroup()->GetId())};
            auto& store=encounterstate::SharedStore<Opening>();
            uint32 const now=LocalMs();
            return create ? store.Get(key,now) : store.Find(key,now);
        }

        // Freeze the center once per spread. Ranged DPS own the full circle
        // even when melee return to the boss or healers stay to finish casts.
        void SpreadRing(Player* bot, Opening& opening, Creature* boss=nullptr)
        {
            auto center=RoomCenter;
            Arc open[36];
            Bearings ring=floorRing;
            if (boss && partypos::Dist2d(center.x,center.y,boss->GetPositionX(),boss->GetPositionY())>25.f)
            {
                auto const local=PickupBearings(boss,open);
                if (local.count)
                {
                    ring=local;
                    center={boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()};
                }
            }
            using Order=std::vector<std::pair<float,Player*>>;
            Order ranged,healers,melee;
            for (GroupReference* it=bot->GetGroup()->GetFirstMember();it;it=it->next())
            {
                Player* p=it->getSource();
                if (!p || !p->IsInMap(bot) || !p->IsAlive() || p->IsGameMaster()
                    || p->HasCharmer() || PlayerbotAI::IsTank(p)) continue;
                auto* ai=p->GetPlayerbotAI();
                auto& group=PlayerbotAI::IsHeal(p) ? healers : ai && ai->IsRanged(p) ? ranged : melee;
                group.emplace_back(std::atan2(p->GetPositionY()-center.y,p->GetPositionX()-center.x),p);
            }
            if (ranged.empty()) ranged.swap(melee);
            auto sortAngles=[](Order& group)
            {
                std::sort(group.begin(),group.end(),[](auto const& a,auto const& b)
                {
                    return a.first==b.first ? a.second->GetGUIDLow()<b.second->GetGUIDLow() : a.first<b.first;
                });
            };
            // Give healers an independent inner ring. Rotate it to minimise
            // travel while keeping adjacent healers in different sectors.
            sortAngles(healers);
            if (!healers.empty())
            {
                float const step=2.f*M_PI_F/float(healers.size());
                float x=0.f,y=0.f;
                for (size_t i=0;i<healers.size();++i)
                {
                    float const delta=ring.RingAngle(healers[i].first)-step*float(i);
                    x+=std::cos(delta);
                    y+=std::sin(delta);
                }
                float const base=std::atan2(y,x);
                for (size_t i=0;i<healers.size();++i)
                    PlaceSector(opening,center,ring,base+step*float(i),healers[i].second);
            }
            if (ranged.empty()) return;

            // Diffuse into the larger adjacent gap. Iterate only in memory,
            // once per group formation. Submit just the final destination.
            sortAngles(ranged);
            std::vector<float> angles, next(ranged.size());
            for (auto const& member : ranged) angles.push_back(ring.RingAngle(member.first));
            constexpr float turn=2.f*M_PI_F;
            float const limit=9.f*(turn/ring.span), still=2.f*(turn/ring.span);
            // A stacked pull has no usable local gaps. Fit an evenly spaced
            // ring in sorted order, then use local diffusion on later regroups.
            if (!opening.regroup)
            {
                float const step=turn/float(angles.size());
                float base=0.f;
                for (size_t i=0;i<angles.size();++i) base+=angles[i]-step*float(i);
                base/=float(angles.size());
                for (size_t i=0;i<angles.size();++i) angles[i]=base+step*float(i);
            }
            for (unsigned pass=0;opening.regroup && pass<7;++pass)
            {
                for (size_t i=0;i<angles.size();++i)
                {
                    float const prev=i ? angles[i-1] : angles.back()-turn;
                    float const after=i+1<angles.size() ? angles[i+1] : angles.front()+turn;
                    float const delta=std::clamp(.42f*(after+prev-2.f*angles[i]),-limit,limit);
                    next[i]=angles[i]+(std::abs(delta)<still ? 0.f : delta);
                }
                angles.swap(next);
            }
            std::vector<float> gaps;
            for (size_t i=0;i<angles.size();++i)
            {
                PlaceSector(opening,center,ring,angles[i],ranged[i].second);
                float const end=i+1<angles.size() ? angles[i+1] : angles.front()+turn;
                size_t const count=(melee.size()+angles.size()-1)/angles.size();
                for (size_t j=1;j<=count;++j)
                    gaps.push_back(std::remainder(angles[i]+(end-angles[i])*float(j)/float(count+1),turn));
            }
            // The north-east wall is a better temporary refuge than a
            // permanent casting position. Reserve the nearest gaps for melee.
            auto corner=[&ring](float a) { return std::abs(std::remainder(ring.OpenBearing(a)+M_PI_F/4.f,2.f*M_PI_F)); };
            std::sort(gaps.begin(),gaps.end(),[&](float a,float b) { return corner(a)<corner(b); });
            gaps.resize(melee.size());
            sortAngles(melee);
            std::sort(gaps.begin(),gaps.end());
            for (size_t i=0;i<melee.size();++i)
                PlaceSector(opening,center,ring,gaps[i],melee[i].second);
        }

        bool TakeSector(PlayerbotAI* ai, Creature* boss)
        {
            Player* bot=ai->GetBot();
            auto state=OpeningFor(bot,true);
            if (Whirling(boss) || !Humanoid(boss))
            {
                if (state->armed) *state=Opening{};
                return false;
            }
            uint32 const now=LocalMs();
            if (Splitting(boss) && !state->split)
            {
                *state=Opening{};
                state->split=true;
            }
            if (!state->armed)
            {
                if (!state->split && !PrepareSpin(boss)) return false;
                state->regroup=state->armed=true;
            }
            if (!state->released)
            {
                state->released=now;
                if (state->destinations.empty()) SpreadRing(bot,*state,boss);
            }
            if (now-state->released>=16000u) return false;
            // Let the unbound boss finish its initial approach before refitting.
            if (!state->regroup && !state->pickup && now-state->released>=2500u)
            {
                state->pickup=true;
                if (partypos::Dist2d(RoomCenter.x,RoomCenter.y,boss->GetPositionX(),boss->GetPositionY())>25.f)
                {
                    state->destinations.clear();
                    SpreadRing(bot,*state,boss);
                }
            }
            auto it=state->destinations.find(bot->GetGUIDLow());
            if (it==state->destinations.end()) return false;
            // Finish a safe ranged cast instead of replacing it with a move.
            if (ai->IsRanged(bot) && bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            if ((state->regroup || PlayerbotAI::IsHeal(bot)) && (boss->GetVictim()==bot
                || bot->IsNonMeleeSpellCasted(false,false,true) || BleedingPlayer(bot)
                || (PlayerbotAI::IsHeal(bot) && bot->GetHealthPercent()<75.f))) return false;
            auto goal=it->second.point;
            // Keep the assigned bearing outside the same ScriptPoint that
            // guards the human form. Otherwise the next escape collapses
            // nearby sectors onto a single hazard waypoint.
            float const bx=boss->GetPositionX(), by=boss->GetPositionY();
            float const distance=std::hypot(goal.x-bx,goal.y-by);
            float const safe=HumanAvoidance+bot->GetCombatReach()+hazard::HAZARD_MARGIN
                +botmove::MoveOptions{}.tolerance;
            float const reach=std::max(safe,SectorRadius(bot));
            if (distance>0.f && (distance>reach || distance<safe))
            {
                float const scale=std::clamp(distance,safe,reach)/distance;
                goal.x=bx+(goal.x-bx)*scale;
                goal.y=by+(goal.y-by)*scale;
            }
            if (partypos::ReachedPoint2d(bot,goal.x,goal.y,botmove::MoveOptions{}.tolerance))
            {
                state->destinations.erase(it);
                return false;
            }
            if (state->regroup && ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot)
                && bot->IsWithinDistInMap(boss,partypos::RangedRotationRange(bot,30.f))
                && bot->GetDistance(boss,true,DIST_CALC_NONE)>=safe*safe
                && bot->IsWithinLOSInMap(boss,true)
                && std::abs(std::remainder(std::atan2(bot->GetPositionY()-by,bot->GetPositionX()-bx)
                    -std::atan2(goal.y-by,goal.x-bx),2.f*M_PI_F))<10.f*M_PI_F/180.f)
            {
                state->destinations.erase(it);
                return false;
            }
            if (it->second.started)
            {
                if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                    && !bot->movespline->Finalized()) return true;
                state->destinations.erase(it);
                return false;
            }
            if (!movementplanning::Frame::Allowed() || ai->IsJumping() || !ai->CanMove()) return false;
            // Spread simultaneous starts over the shared navigation budget.
            if (!state->departures.Take(bot->GetGUIDLow(),WorldTimer::tickTime())) return false;
            // Do not let an unreachable sector keep the member out of combat.
            it->second.started=true;
            if (!partypos::TerrainOK(bot->GetMap(),goal.z,goal.x,goal.y,goal.z)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            return botmove::MoveTo(bot,goal.x,goal.y,goal.z);
        }

        // On a one-second pursuit a runner 25 yd away can be hit only
        // along the current chase. Give that lane a planning frame of lead.
        float SpinRetreatRadius(Player* bot, Creature* boss)
        {
            float const x=bot->GetPositionX()-boss->GetPositionX();
            float const y=bot->GetPositionY()-boss->GetPositionY();
            float const reach=Sweep+bot->GetCombatReach();
            constexpr float oneSecond=15.f+Sweep;
            auto const range = encountercombat::PursuitRange(x*x+y*y, reach, oneSecond, 22.5f, false);
            if (range==encountercombat::Pursuit::Safe) return 0.f;
            constexpr float longExit=33.f;
            Unit* victim=boss->GetVictim();
            if (!victim) return range==encountercombat::Pursuit::Escape ? longExit : 0.f;
            // [2026-12-25 站长口径] 被追角色和被追角色附近的人一起远离 boss。
            float const victimRange=Sweep+5.f;
            if (bot->GetDistance(victim,true,DIST_CALC_NONE)<=victimRange*victimRange
                || encountercombat::InPursuitLane(x, y,
                    victim->GetPositionX()-boss->GetPositionX(), victim->GetPositionY()-boss->GetPositionY(), reach))
                return longExit;
            // Off the current chase line, clear one turn without running to the far wall.
            return range==encountercombat::Pursuit::Escape ? oneSecond : 0.f;
        }

        // Mind Blast can select a target within 20 yd and splash 15 yd.
        // Tanks engage normally. Keep the rest beyond the targeting range
        // of every active binder, including those approaching from a flank.
        bool BinderOpening(PlayerbotAI* ai)
        {
            Player* bot=ai->GetBot();
            if (!bot->GetGroup() || !bot->IsInWorld() || PlayerbotAI::IsTank(bot)) return false;
            auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Leo,true) : nullptr;
            if (!boss || !boss->HasAura(37546) || !bot->IsWithinDistInMap(boss,95.f)) return false;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,Binder,90.f);
            Creature* nearest=nullptr;
            float closest=0.f;
            std::vector<hazard::Hazard> zones;
            for (Creature* add : nearby)
            {
                if (!add->IsAlive() || !add->IsInCombat() || add->GetCombatManager().IsInEvadeMode()
                    || !partypos::EngagedByParty(bot,add)) continue;
                float const d2=bot->GetDistance(add,true,DIST_CALC_NONE);
                if (!nearest || d2<closest) { nearest=add; closest=d2; }
                hazard::Hazard zone;
                zone.kind=hazard::HazardKind::ScriptPoint;
                zone.x=add->GetPositionX(); zone.y=add->GetPositionY(); zone.z=add->GetPositionZ();
                zone.radius=25.f;
                zones.push_back(zone);
            }
            if (!nearest) return false;
            if (movementplanning::Frame::Allowed())
            {
                Observe(boss,LocalMs());
                auto opening=OpeningFor(bot,true);
                if (opening->preparing || opening->released) *opening=Opening{};
                if (!opening->armed)
                {
                    opening->armed=true;
                    SpreadRing(bot,*opening);
                }
            }
            bool const hold=!PlayerbotAI::IsHeal(bot) && !ai->IsRanged(bot);
            if (closest<24.f*24.f || bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Escape))
            {
                auto hazards=botmove::RouteHazards(bot);
                hazards.insert(hazards.end(),zones.begin(),zones.end());
                auto const escape=Retreat(bot,nearest,hazards);
                if (escape==botmove::HazardEscape::Moving || escape==botmove::HazardEscape::Deferred)
                {
                    if (hold) dpsfsm::SuspendOffense(bot);
                    return true;
                }
            }
            if (!hold)
            {
                // Stage ranged DPS only if they can still attack a binder.
                // Keep the assigned point for release if the route is blocked.
                if (PlayerbotAI::IsHeal(bot) || !movementplanning::Frame::Allowed()
                    || !ai->CanMove() || ai->IsJumping() || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
                auto opening=OpeningFor(bot,true);
                auto it=opening->destinations.find(bot->GetGUIDLow());
                if (it==opening->destinations.end() || it->second.staged) return false;
                auto goal=it->second.point;
                if (partypos::ReachedPoint2d(bot,goal.x,goal.y,botmove::MoveOptions{}.tolerance)) return false;
                float const reach=partypos::RangedRotationRange(bot,30.f);
                if (std::none_of(zones.begin(),zones.end(),[&](auto const& zone)
                    { return std::hypot(zone.x-goal.x,zone.y-goal.y)<=reach; })) return false;
                if (!opening->departures.Take(bot->GetGUIDLow(),WorldTimer::tickTime())) return false;
                it->second.staged=true;
                if (!partypos::TerrainOK(bot->GetMap(),goal.z,goal.x,goal.y,goal.z)) return false;
                MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
                return encounterposition::MoveToPoint(bot,goal,[&](Movement::PointsArray const& path)
                    { return botmove::HazardPathSafe(bot,zones,path); });
            }
            dpsfsm::SuspendOffense(bot);
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return true;
        }

        Creature* PersonalDemon(Player* bot)
        {
            for (Unit* enemy : bot->getAttackers())
                if (PersonalTarget(bot,enemy)) return static_cast<Creature*>(enemy);
            // The summon can become visible before its first AttackStart.
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,bot,Inner,40.f);
            for (Creature* enemy : nearby)
                if (PersonalTarget(bot,enemy)) return enemy;
            return nullptr;
        }

        Player* Warlock(Player* bot, bool includeUnavailable=false)
        {
            Player* best=nullptr;
            for (GroupReference* it=bot->GetGroup()->GetFirstMember();it;it=it->next())
            {
                Player* p=it->getSource();
                if (!p || p->getClass()!=CLASS_WARLOCK || !p->IsInMap(bot)
                    || !p->GetPlayerbotAI() || p->isRealPlayer()
                    || (!includeUnavailable && (!p->IsAlive() || p->HasCharmer() || Whispered(p)))) continue;
                if (!best || p->GetResistance(SPELL_SCHOOL_FIRE)>best->GetResistance(SPELL_SCHOOL_FIRE)
                    || (p->GetResistance(SPELL_SCHOOL_FIRE)==best->GetResistance(SPELL_SCHOOL_FIRE)
                        && p->GetGUIDLow()<best->GetGUIDLow())) best=p;
            }
            return best;
        }

        Creature* ShadowOf(Creature* boss)
        {
            if (boss->GetHealthPercent()>=15.f) return nullptr;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,Shadow,100.f);
            for (Creature* add : nearby)
                if (add->IsAlive() && add->GetSpawnerGuid()==boss->GetObjectGuid()) return add;
            return nullptr;
        }

        // Keep a cast on the assigned target, interrupt only the previous assignment.
        bool Prepare(PlayerbotAI* ai, Creature* enemy, bool melee)
        {
            Player* bot=ai->GetBot();
            for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL,CURRENT_AUTOREPEAT_SPELL})
                if (Spell* cast=bot->GetCurrentSpell(type))
                {
                    if (cast->m_targets.getUnitTargetGuid()!=enemy->GetObjectGuid())
                        bot->InterruptSpell(type,false);
                    else if (type!=CURRENT_AUTOREPEAT_SPELL) return false;
                }
            if (bot->GetVictim() && bot->GetVictim()!=enemy) bot->AttackStop();
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            if (melee ? !bot->CanReachWithMeleeAttack(enemy)
                : (!bot->IsWithinDistInMap(enemy,25.f) || !bot->IsWithinLOSInMap(enemy,true)))
            {
                if (!ai->CanMove() || ai->IsJumping()) return false;
                if (!melee && (enemy->GetEntry()==Leo || enemy->GetEntry()==Shadow))
                {
                    // A radial offset at the demon's Z can miss the sloping floor.
                    // Search for a reachable casting point and keep the accepted route.
                    if (!bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))
                        return false;
                    auto state=OpeningFor(bot,true);
                    float x,y,z;
                    if (state->departures.Take(bot->GetGUIDLow(),WorldTimer::tickTime())
                        && partypos::FindNearestCombatPosition(bot,enemy,15.f,24.f,x,y,z,
                            false,true,false,false,false,{},&state->casterApproach))
                        botmove::MoveTo(bot,x,y,z);
                }
                else botmove::MoveTo(bot,enemy,melee ? 1.f : 15.f);
                return false;
            }
            botmove::Hold(bot,MovementOwner::BossMechanic);
            if (!bot->HasInArc(enemy)) botmove::Face(bot,enemy);
            if (melee && (bot->GetVictim()!=enemy || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING)))
                bot->Attack(enemy,true);
            return !bot->HasGCD(nullptr) && !ai->SkillIssuedThisTick();
        }

        // ScriptPoint keeps the tank soak exemption out of the moving
        // sweep. Use the same Chaos Blast exclusion during personal duels.
        constexpr float ChaosRadius=8.f;
        void Avoid(std::vector<hazard::Hazard>& hazards, Player* bot, Unit* source, float radius)
        {
            hazard::Hazard zone;
            zone.kind=hazard::HazardKind::ScriptPoint;
            zone.x=source->GetPositionX(); zone.y=source->GetPositionY(); zone.z=source->GetPositionZ();
            // ScriptPoint adds HAZARD_MARGIN in Reach(). Exceeding the limit
            // discards the entire zone, including a 33 yd retreat at 1.5 yd reach.
            zone.radius=std::min(radius+bot->GetCombatReach(),hazard::MaxEscapeRange-hazard::HAZARD_MARGIN);
            hazards.push_back(zone);
        }

        // Wing Clip buys a shooting window. Keep the path on the common
        // hazard planner and retain its existing route exclusions.
        bool OpenShot(Player* bot, Creature* enemy)
        {
            auto hazards=botmove::RouteHazards(bot);
            hazard::Hazard zone;
            zone.kind=hazard::HazardKind::ScriptPoint;
            zone.x=enemy->GetPositionX(); zone.y=enemy->GetPositionY(); zone.z=enemy->GetPositionZ();
            zone.radius=20.f;
            hazards.push_back(zone);
            if (Player* tank=HealingAnchor(bot)) Avoid(hazards,bot,tank,ChaosRadius);
            botmove::HazardEscapeSearch search;
            search.owner=MovementOwner::BossMechanic;
            // The demon spawns on its owner. Keep successive runs inside
            // that original healing area, even when the demon follows.
            G3D::Vector3 origin;
            enemy->GetRespawnCoord(origin.x,origin.y,origin.z);
            search.towards=&origin;
            search.maxQueries=12;
            auto withinGroup=[&](Movement::PointsArray const& path)
            {
                return !path.empty() && (path.back()-origin).squaredLength()<=28.f*28.f;
            };
            return botmove::EscapeFromHazards(bot,hazards,withinGroup,search)==botmove::HazardEscape::Moving;
        }

        void FightInner(PlayerbotAI* ai, Creature* enemy)
        {
            Player* bot=ai->GetBot();
            auto const cls=bot->getClass();
            auto const form=bot->GetShapeshiftForm();
            if (form==FORM_TREE) bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
            bool const bear=form==FORM_BEAR || form==FORM_DIREBEAR;
            bool const melee=cls==CLASS_ROGUE || cls==CLASS_WARRIOR || cls==CLASS_PALADIN
                || bear || form==FORM_CAT || (cls==CLASS_SHAMAN && !ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
                || (cls==CLASS_HUNTER && bot->CanReachWithMeleeAttack(enemy));

            auto cast=[&](char const* name, Unit* target)
            {
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                return id && bot->IsSpellReady(id) && ai->CanCastSpell(id,target,0) && ai->CastSpell(id,target);
            };
            auto strike=[&](char const* name){return cast(name,enemy);};
            auto dot=[&](char const* name)
            {
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                return id && !enemy->GetSpellAuraHolder(id,bot->GetObjectGuid()) && strike(name);
            };
            if (cls==CLASS_DRUID && !bear && form!=FORM_CAT)
            {
                auto const* spec=playerbot::GearSpecialization(bot);
                if (spec && spec->talentTab==1)
                {
                    if (!Prepare(ai,enemy,true)) return;
                    if (cast(spec->role==playerbot::Tank ? "dire bear form" : "cat form",bot)) return;
                }
            }
            // Protection disarms physical attackers for much of the deadline.
            if (melee || cls==CLASS_HUNTER)
                for (uint32 id : {1022u,5599u,10278u})
                    if (bot->HasAura(id)) bot->RemoveAurasDueToSpell(id);
            if (cls==CLASS_HUNTER)
            {
                // The personal duel bypasses the normal hunter recovery rotation.
                if (bot->GetPower(POWER_MANA)*4<bot->GetMaxPower(POWER_MANA)
                    && !bot->HasAura(34074) && !bot->HasGCD(nullptr)
                    && !bot->IsNonMeleeSpellCasted(false,false,true)
                    && cast("aspect of the viper",bot)) return;
                // Do not spend the last swing running away from a nearly dead demon.
                if (melee && enemy->GetHealthPercent()<=12.f)
                {
                    if (Prepare(ai,enemy,true)) strike("raptor strike");
                    return;
                }
                // Finish the path once. Reopening at the stopping distance
                // interrupts Steady Shot as soon as the demon takes a step.
                if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                    && !bot->movespline->Finalized()) return;
                if (melee)
                {
                    uint32 const clip=ai->GetAiObjectContext()->GetValue<uint32>("spell id","wing clip")->Get();
                    auto* slow=clip ? enemy->GetSpellAuraHolder(clip,bot->GetObjectGuid()) : nullptr;
                    if (!enemy->HasAura(13810) && (!slow || slow->GetAuraDuration()<5000))
                    {
                        if (!Prepare(ai,enemy,true) || strike("wing clip")) return;
                    }
                    else
                    {
                        bot->MeleeAttackStop(bot->GetVictim());
                        if (OpenShot(bot,enemy)) return;
                    }
                }
                else
                {
                    // Unit::_UpdateAutoRepeatSpell uses GetVictim() for bot
                    // hunters, including after switching out of melee.
                    if (bot->GetVictim()!=enemy) bot->Attack(enemy,false);
                    bot->MeleeAttackStop(enemy);
                    bot->SetSelectionGuid(enemy->GetObjectGuid());
                }
            }
            if (!Prepare(ai,enemy,melee)) return;
            bool const finish=bot->GetComboTargetGuid()==enemy->GetObjectGuid() && bot->GetComboPoints()>=4;
            switch (cls)
            {
                case CLASS_PRIEST:
                    // Absorb the opening swings and the first Shadow Bolt without
                    // spending the five-Smite reserve or delaying a finishing cast.
                    if (enemy->GetHealthPercent()>75.f && !bot->HasAura(6788))
                    {
                        uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id","power word: shield")->Get();
                        auto const* shield=id ? sSpellTemplate.LookupEntry<SpellEntry>(id) : nullptr;
                        if (shield && !bot->HasAura(id)
                            && bot->GetPower(POWER_MANA)>=2000u+Spell::CalculatePowerCost(shield,bot)
                            && cast("power word: shield",bot)) break;
                    }
                    // Demon Alignment amplifies Holy by 65% and reduces Shadow by 20%.
                    if (strike("smite") || strike("mind blast") || strike("mind flay")) break;
                    // Fill mana gaps without restarting the wand's first shot.
                    // Prepare already clears repeats aimed at another target.
                    if (!bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL))
                    {
                        bot->SetSelectionGuid(enemy->GetObjectGuid());
                        strike("shoot");
                    }
                    break;
                case CLASS_PALADIN:
                    if (strike("exorcism") || strike("hammer of wrath") || strike("crusader strike")) break;
                    if (!strike("judgement"))
                    {
                        uint32 const seal=ai->GetAiObjectContext()->GetValue<uint32>("spell id","seal of righteousness")->Get();
                        if (seal && !bot->HasAura(seal)) cast("seal of righteousness",bot);
                        // Fill an otherwise idle tank GCD with reactive Holy damage.
                        else if (PlayerbotAI::IsTank(bot) && enemy->GetVictim()==bot
                            && bot->GetPower(POWER_MANA)>2000u) cast("holy shield",bot);
                    }
                    break;
                case CLASS_DRUID:
                    if (bear)
                    {
                        if (bot->GetPower(POWER_RAGE)<150 && cast("enrage",bot)) break;
                        if (strike("mangle (bear)")) break;
                        if (bot->GetPower(POWER_RAGE)>=350 && strike("maul")) break;
                        strike("lacerate");
                    }
                    else if (form==FORM_CAT)
                    {
                        if (!(finish && strike("ferocious bite")) && !strike("mangle (cat)")) strike("claw");
                    }
                    else if (!dot("moonfire")) strike("wrath");
                    break;
                case CLASS_SHAMAN:
                    if (melee && strike("stormstrike")) break;
                    if (enemy->IsInterruptible() && encountertactics::InterruptWindowOpen(enemy)
                        && strike("earth shock")) break;
                    if (melee) strike("frost shock");
                    else strike("lightning bolt");
                    break;
                case CLASS_WARRIOR:
                {
                    auto const* spec=playerbot::GearSpecialization(bot);
                    bool const protection=spec && spec->role==playerbot::Tank;
                    // Switch before Bloodrage, not after banking rage for Execute.
                    if (protection && !bot->HasAura(2457) && cast("battle stance",bot)) break;
                    if (bot->GetPower(POWER_RAGE)<200 && cast("bloodrage",bot)) break;
                    if (enemy->GetHealthPercent()<20.f && !bot->HasAura(71))
                    {
                        strike("execute");
                        break;
                    }
                    if (protection && !bot->HasAura(2048) && enemy->GetHealthPercent()>80.f
                        && cast("battle shout",bot)) break;
                    if (strike("shield slam") || strike("bloodthirst") || strike("mortal strike")
                        || (protection && strike("overpower"))) break;
                    if (bot->GetPower(POWER_RAGE)>=400) strike("heroic strike");
                    if (!ai->SkillIssuedThisTick()) strike("devastate");
                    break;
                }
                case CLASS_ROGUE:
                    if (!(finish && strike("eviscerate")) && !strike("hemorrhage")) strike("sinister strike");
                    break;
                case CLASS_MAGE:
                    if (!strike("fire blast") && !strike("arcane blast") && !strike("frostbolt")) strike("fireball");
                    break;
                case CLASS_WARLOCK:
                    if (enemy->GetHealthPercent()<20.f && strike("shadowburn")) break;
                    if (enemy->GetHealthPercent()>40.f && dot("immolate")) break;
                    if (!strike("incinerate")) strike("shadow bolt");
                    break;
                case CLASS_HUNTER:
                    if (melee) strike("raptor strike");
                    else if (!bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && strike("auto shot")) break;
                    else if (!strike("arcane shot") && !dot("serpent sting") && !strike("multi-shot"))
                    {
                        // Take the short Multi-Shot cast before spending the
                        // remaining ranged window on a trap or Steady Shot.
                        bool const close=bot->GetDistance(enemy,true,DIST_CALC_NONE)<10.f*10.f;
                        if (close && !enemy->HasAura(13810) && cast("frost trap",bot)) break;
                        // Slows do not stack. Save Concussive Shot for a gap
                        // after the demon leaves the patch or Wing Clip fades.
                        if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)
                            && strike("concussive shot")) break;
                        strike("steady shot");
                    }
                    break;
            }
        }
    }

    bool InEncounterArea(Player* member)
    {
        if (!member || !member->IsInWorld()
            || member->GetMapId()!=MapId || !member->GetGroup()) return false;
        auto* instance=dynamic_cast<ScriptedInstance*>(member->GetInstanceData());
        Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Leo,true) : nullptr;
        return boss && boss->IsAlive() && boss->IsWithinDistInMap(member,85.f);
    }

    bool SoulstoneReserved(Player* bot)
    {
        if (!bot || bot->getClass()!=CLASS_WARLOCK || !bot->IsInWorld() || bot->GetMapId()!=MapId
            || !bot->GetGroup() || !bot->GetGroup()->IsRaidGroup()) return false;
        auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
        if (!instance || instance->GetData(TYPE_LEOTHERAS_EVENT)>=DONE) return false;

        // Reserve before reaching the room. An earlier boss can otherwise
        // consume the entire raid's 30-minute item cooldowns.
        Player* tank=Warlock(bot,true);
        bool const covered=tank && partysupply::SoulstoneBound(tank);
        unsigned earlier=0;
        for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
        {
            Player* p=ref->getSource();
            if (!p || p->getClass()!=CLASS_WARLOCK || p->isRealPlayer() || !p->GetPlayerbotAI()
                || !p->IsAlive() || !p->IsInMap(bot) || p->GetGUIDLow()>=bot->GetGUIDLow()) continue;
            if (partysupply::ReadySoulstone(p)) ++earlier;
        }
        return encountercombat::ReserveSoulstone(earlier,covered);
    }

    static bool BindTank(Player* bot)
    {
        if (bot->getClass()!=CLASS_WARLOCK || bot->isRealPlayer() || !bot->GetPlayerbotAI()
            || bot->HasGCD(nullptr) || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
        Player* tank=Warlock(bot,true);
        if (!tank || !tank->IsAlive() || tank->HasCharmer() || Whispered(tank)
            || partysupply::SoulstoneBound(tank)) return false;
        return partysupply::TrySoulstone(bot->GetPlayerbotAI(),tank);
    }

    bool FireGearFor(Player* member)
    {
        return member && member->getClass()==CLASS_WARLOCK && InEncounterArea(member) && Warlock(member)==member;
    }

    bool IsBoss(Unit const* boss)
    {
        return boss && boss->GetTypeId()==TYPEID_UNIT && boss->GetEntry()==Leo && boss->GetMapId()==MapId;
    }

    bool IsBinder(Unit const* target)
    {
        return target && target->GetMapId()==MapId && target->IsCreature() && target->GetEntry()==Binder;
    }

    Unit* PullTarget(Player* requester, Unit* selected)
    {
        if (!requester || !IsBoss(selected) || !selected->HasAura(Banished)
            || !selected->IsAlive() || !requester->IsInMap(selected)) return selected;
        // Resolve before assigning the order so every tank sees the same GUID.
        // All three binders spawn within 11 yd of the banished boss.
        CreatureList guards;
        GetCreatureListWithEntryInGrid(guards,selected,Binder,16.f);
        Creature* best=nullptr;
        for (Creature* guard : guards)
        {
            if (!guard->IsAlive() || guard->GetCombatManager().IsInEvadeMode()
                || !requester->CanAttack(guard) || !guard->IsVisibleForOrDetect(requester,requester->GetCamera().GetBody(),true))
                continue;
            if (!best || requester->GetDistance(guard)<requester->GetDistance(best)) best=guard;
        }
        return best;
    }

    bool Humanoid(Unit const* boss)
    {
        return IsBoss(boss) && !boss->HasAura(37546) && !boss->HasAura(Demon);
    }

    Player* Holder(Player* member, Unit* boss)
    {
        if (!member || !Humanoid(boss) || Whirling(boss) || !member->GetGroup()) return nullptr;
        Unit* victim=boss->GetVictim();
        if (!victim || victim->GetTypeId()!=TYPEID_PLAYER) return nullptr;
        Player* tank=static_cast<Player*>(victim);
        return tank->GetGroup()==member->GetGroup() && PlayerbotAI::IsTank(tank) ? tank : nullptr;
    }

    bool AssistBoss(Player* bot, Unit* target)
    {
        if (!IsBoss(target) || !target->IsInCombat() || !target->IsAlive() || Whirling(target)
            || !bot || !PlayerbotAI::IsTank(bot) || Whispered(bot) || !bot->IsInMap(target)) return false;
        Player* owner=target->HasAura(Demon) ? DemonTank(bot,target) : Holder(bot,target);
        if (!owner || owner==bot || target->GetVictim()!=owner) return false;
        float const threat=target->getThreatManager().getThreat(owner);
        return threat>0.f && target->getThreatManager().getThreat(bot)<AttackAction::ThreatCeiling(bot,threat);
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        Creature* boss=Active(bot);
        if (!boss || boss->HasAura(Banished) || Whirling(boss) || Whispered(bot)) return false;
        Player* owner=boss->HasAura(Demon) ? DemonTank(bot,boss) : Holder(bot,boss);
        if (!owner) return false; // Keep all three interceptors available during a reset.
        if (owner==bot || AssistBoss(bot,boss)) targets.push_back(boss);
        return true;
    }

    static bool BringIn(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot=ai->GetBot();
        auto& motion=*bot->GetMotionMaster();
        bool const moving=motion.OwnsBotMovement(MovementOwner::BossMechanic)
            && motion.GetCurrentMovementGeneratorType()!=CHASE_MOTION_TYPE && !bot->movespline->Finalized();
        float const radius=moving ? 18.f : 25.f;
        uint32 left=0;
        if (boss->GetHealthPercent()<=15.f || Holder(bot,boss)!=bot || bot->GetVictim()!=boss
            || partypos::ReachedPoint2d(boss,RoomCenter.x,RoomCenter.y,radius)
            || partypos::ReachedPoint2d(bot,RoomCenter.x,RoomCenter.y,12.f)
            || !ai->CanMove() || ai->IsJumping() || PrepareSpin(boss)
            || (Remaining(boss,Forecast::Form,left) && left<=SpreadLead)
            || !tanksplit::HasSecuredMob(*boss,*bot,tanksplit::ThreatLead(*boss,*bot)))
        {
            if (moving) botmove::StopOwned(bot,MovementOwner::BossMechanic);
            return false;
        }
        if (!moving)
        {
            if (!movementplanning::Frame::Allowed() || !bot->CanReachWithMeleeAttack(boss)) return false;
            MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
            if (!encounterposition::MoveToPoint(bot,RoomCenter,{},boss,12.f,true)) return false;
        }
        dpsfsm::TickTankMovingInstants(ai,true);
        return true;
    }

    // Observe the actual aura edge. A transformation may end a spin early.
    struct Redirect
    {
        uint32 humanStart=0, spinStart=0, stopped=0;
        bool demon=false, armed=false, used=false;
    };

    static encounterstate::Store<Redirect>::Access FormClock(Player* member, Unit* boss)
    {
        uint32 const now=LocalMs();
        encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(member->GetMap()),
            member->GetInstanceId(),uint32(member->GetGroup()->GetId())};
        auto state=encounterstate::SharedStore<Redirect>().Get(key,LocalMs());
        bool const demon=boss->HasAura(Demon);
        if (!demon && (!state->humanStart || state->demon))
        {
            state->humanStart=now;
            state->used=false;
            state->stopped=0;
        }
        state->demon=demon;
        return state;
    }

    static bool Preloading(Player* bot, Unit* boss)
    {
        if (!bot || bot->getClass()!=CLASS_WARLOCK || !bot->GetGroup() || !Humanoid(boss)
            || boss->GetHealthPercent()<=15.f || Whispered(bot)) return false;
        uint32 left=0;
        if (!Remaining(boss,Forecast::Form,left) || left>14000) return false;
        // Never carry a warlock DoT across a reset that leaves the boss in melee form.
        if (auto* spin=boss->GetSpellAuraHolder(Spin))
        {
            if (spin->GetAuraDuration()<int32(left)) return false;
        }
        else
        {
            uint32 untilSpin;
            if (Remaining(boss,Forecast::Whirl,untilSpin) && untilSpin+12000u<left) return false;
        }
        return Warlock(bot)==bot;
    }

    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank)
    {
        return (firstRank==980 || firstRank==172 || firstRank==348) && Preloading(bot,boss);
    }

    static bool Preload(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot=ai->GetBot();
        if (bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
        for (char const* name : {"corruption","immolate","curse of agony"})
        {
            uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
            if (!id || boss->GetSpellAuraHolder(id,bot->GetObjectGuid()) || !bot->IsSpellReady(id)) continue;
            if (bot->IsMoving() && id!=ai->GetAiObjectContext()->GetValue<uint32>("spell id","curse of agony")->Get()) continue;
            if (!bot->HasInArc(boss)) botmove::Face(bot,boss);
            if (ai->CanCastSpell(id,boss,0) && ai->CastSpell(id,boss)) return true;
        }
        return false;
    }

    bool TryRedirect(PlayerbotAI* ai, bool& handled)
    {
        Player* hunter=ai->GetBot();
        Creature* boss=Active(hunter);
        if (boss && boss->HasAura(37546)) boss=nullptr;
        handled=boss!=nullptr;
        if (!boss) return false;
        auto state=FormClock(hunter,boss);
        uint32 const now=LocalMs();
        bool const demon=state->demon;
        auto* spin=boss->GetSpellAuraHolder(Spin);
        bool toDemon=demon;
        if (spin)
        {
            if (!state->armed)
            {
                state->spinStart=now;
                state->armed=true;
                state->used=false;
                state->stopped=0;
            }
            int32 const left=spin->GetAuraDuration();
            uint32 formLeft=0;
            toDemon=Remaining(boss,Forecast::Form,formLeft) && int32(formLeft)<=left;
            // Allow time to move back after applying the friendly buff.
            if ((toDemon ? formLeft : left)>5000) return false;
        }
        else if (state->armed)
        {
            state->armed=false;
            state->stopped=now;
        }
        if (Whispered(hunter) || boss->IsIgnoringMisdirection()) return false;
        if (hunter->HasAura(34477))
        {
            state->used=true;
            if (spin) return false;
            auto* receiver=dynamic_cast<Player*>(hunter->getHostileRefManager().GetThreatRedirectionTarget());
            if (!receiver || (demon ? receiver!=Warlock(hunter) : !PlayerbotAI::IsTank(receiver))) return false;
            // A turn cannot replace an active escape spline. Retire only
            // the expired spin retreat while the first shot is in range.
            if (state->stopped && now-state->stopped<1500u && !hunter->HasInArc(boss)
                && !hunter->movespline->Finalized() && hunter->GetMotionMaster()->OwnsBotMovement(MovementOwner::Escape)
                && !hunter->IsWithinDistInMap(boss,5.f) && hunter->IsWithinDistInMap(boss,35.f)
                && hunter->IsWithinLOSInMap(boss))
                botmove::StopOwned(hunter,MovementOwner::Escape);
            return misdirection::Shoot(ai,receiver,boss);
        }
        // A short post-reset window lets a second hunter take over if
        // nobody had line of sight during the wind-up. Never spend two CDs.
        bool const opening=!spin && !state->spinStart && !demon && now-state->humanStart<6000u;
        bool const window=opening || spin || (state->stopped && now-state->stopped<6000u);
        if (!window || state->used || !hunter->HasSpell(34477) || !hunter->IsSpellReady(34477)
            || hunter->HasGCD(nullptr) || ai->SkillIssuedThisTick()
            || hunter->IsNonMeleeSpellCasted(false,false,true)) return false;
        Player* receiver=toDemon ? Warlock(hunter) : nullptr;
        if (!toDemon && !receiver)
            for (GroupReference* ref=hunter->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* p=ref->getSource();
                if (!p || !p->IsAlive() || !p->IsInMap(hunter) || p->HasCharmer()
                    || !PlayerbotAI::IsTank(p) || Whispered(p)) continue;
                if (!receiver || boss->GetDistance(p)<boss->GetDistance(receiver)) receiver=p;
            }
        if (!receiver || !receiver->IsAlive() || !hunter->IsWithinDistInMap(receiver,30.f)
            || !hunter->IsWithinLOSInMap(receiver)) return false;
        if (!spin && (!hunter->IsWithinDistInMap(boss,35.f) || hunter->IsWithinDistInMap(boss,5.f)
            || !hunter->IsWithinLOSInMap(boss))) return false;
        if (!ai->CastSpell(34477,receiver,nullptr,false)) return false;
        state->used=true;
        return true;
    }

    // Follow all turns through the native chase. Never chase a predicted endpoint.
    static bool TrackSpin(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot=ai->GetBot();
        auto* spin=boss->GetSpellAuraHolder(Spin);
        if (!spin) return false;
        auto& motion=*bot->GetMotionMaster();
        if (!ai->CanMove() || ai->IsJumping() || !motion.CanChangeMovement()) return false;
        // Keep the interceptors outside the sweep until the aura actually ends.
        float const offset=Sweep;
        auto const* chase=motion.GetCurrentMovementGeneratorType()==CHASE_MOTION_TYPE
            ? static_cast<ChaseMovementGenerator const*>(motion.GetCurrent()) : nullptr;
        if (!chase || chase->IsCombat() || chase->GetCurrentTarget()!=boss || chase->GetOffset()!=offset)
        {
            MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
            motion.MoveChase(boss,offset,0.f,true,false,false);
        }
        return true;
    }

    static bool RefreshTankBleed(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot=ai->GetBot();
        uint32 left=0;
        if (!Remaining(boss,Forecast::Whirl,left) || left>2500 || bot->HasGCD(nullptr)
            || ai->SkillIssuedThisTick() || !bot->CanReachWithMeleeAttack(boss)) return false;
        // Vengeance refreshes on white hits. Other seals cannot provide this DoT.
        bool const paladin=bot->getClass()==CLASS_PALADIN;
        char const* name=paladin ? "seal of vengeance" : bot->getClass()==CLASS_DRUID ? "lacerate"
            : bot->getClass()==CLASS_WARRIOR ? "rend" : nullptr;
        if (!name) return false;
        uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
        if (!id || !bot->IsSpellReady(id)) return false;
        if (paladin) return !bot->HasAura(id) && ai->CastSpell(id,bot);
        auto* aura=boss->GetSpellAuraHolder(id,bot->GetObjectGuid());
        if (aura && aura->GetAuraDuration()>int32(left)+12000) return false;
        if (!bot->HasInArc(boss)) botmove::Face(bot,boss);
        return ai->CanCastSpell(id,boss,0) && ai->CastSpell(id,boss);
    }

    bool HoldConsecration(Player* bot)
    {
        Creature* boss=Active(bot);
        return boss && !boss->HasAura(37546);
    }

    Creature* TankPickupBoss(Player* bot)
    {
        if (bot->GetMapId()!=MapId || !PlayerbotAI::IsTank(bot)) return nullptr;
        Creature* boss=Active(bot);
        if (!Humanoid(boss) || Whirling(boss) || !bot->CanAttack(boss)) return nullptr;
        // All free tanks can intercept a loose human. Leave a secured
        // holder in place after the pickup.
        if (Player* holder=Holder(bot,boss))
        {
            if (holder!=bot) return nullptr;
            if (bot->GetVictim()==boss && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING)
                && boss->getThreatManager().getThreat(bot)>0.f) return nullptr;
        }
        return boss;
    }

    bool Whirling(Unit* enemy)
    {
        return enemy && enemy->GetEntry()==Leo && enemy->GetMapId()==MapId && enemy->HasAura(Spin);
    }

    bool WhirlwindActive(Player* member)
    {
        return Whirling(Active(member));
    }

    bool HoldThreatRelief(Player* bot)
    {
        // Fixates ignore threat. A Fade cast here can restore its pre-reset
        // reduction just as the tank starts building a new lead.
        return WhirlwindActive(bot);
    }

    bool Whispered(Player* bot)
    {
        return bot && bot->GetMapId()==MapId && bot->HasAura(Whisper);
    }

    bool PersonalTarget(Player* bot, Unit* enemy)
    {
        return enemy && enemy->GetEntry()==Inner && enemy->GetTypeId()==TYPEID_UNIT
            && Whispered(bot) && enemy->IsAlive() && enemy->IsInMap(bot)
            && static_cast<Creature*>(enemy)->GetSpawnerGuid()==bot->GetObjectGuid();
    }

    // Date demon form from the first observation of the transformation.
    static bool DemonEnding(Unit* boss, uint32 leadMs=StopBeforeResetMs)
    {
        if (!boss->HasAura(Demon)) return false;
        uint32 const now=LocalMs();
        auto const phase=Observe(boss,now);
        return phase.known && (leadMs>=60000u || now-phase.start>=60000u-leadMs);
    }

    bool ReserveDirectDamage(Unit* target, unsigned lifetimeMs)
    {
        if (!IsBoss(target)) return false;
        // Human spins can be truncated. Do not start a long DoT without
        // a guaranteed window. Budget for missiles before a form reset.
        if (target->HasAura(Demon))
            return DemonEnding(target,lifetimeMs+StopBeforeResetMs) || target->GetHealthPercent()<25.f;
        return Humanoid(target);
    }

    // Inner Demon::JustDied clears the whisper only on a personal kill.
    // Leave the last quarter to the owner, including when a pet is already attacking.
    static bool OwnerFinishesInner(Player* bot, Unit* target)
    {
        return PersonalTarget(bot,target) && target->GetHealthPercent()<=25.f;
    }

    bool RecallPet(Player* bot, Unit* target)
    {
        if (!bot || !bot->GetPet() || bot->GetMapId()!=MapId) return false;
        if (Whispered(bot))
            return OwnerFinishesInner(bot,target) || OwnerFinishesInner(bot,bot->GetPet()->GetVictim())
                || OwnerFinishesInner(bot,bot->GetVictim());
        if (IsBinder(target) || IsBinder(bot->GetVictim()) || IsBinder(bot->GetPet()->GetVictim())) return true;
        Creature* boss=Active(bot);
        if (!boss) return false;
        if (!Humanoid(boss)) return DemonEnding(boss,5000);
        // A form change may lead straight into a spin. Once a human tank
        // has the boss, use only the known safe part of the cooldown.
        if (Whirling(boss)) return true;
        Player* holder=Holder(bot,boss);
        if (!holder || boss->getThreatManager().getThreat(holder)<=0.f) return true;
        uint32 left=0;
        return !Remaining(boss,Forecast::Whirl,left) || left<=SpreadLead;
    }

    bool BleedDue(Unit* patient, unsigned withinMs)
    {
        if (!BleedingPlayer(patient)) return false;
        auto* bleed=patient->GetAura(37641,EFFECT_INDEX_1);
        if (!bleed) return false;
        return encountercombat::PeriodicTickDue(bleed->GetPeriodicTimer(), bleed->GetAuraDuration(), withinMs);
    }

    bool BleedingPlayer(Unit* patient)
    {
        return patient && patient->IsPlayer() && patient->GetMapId()==MapId && patient->HasAura(37641);
    }

    bool Madness(Player* bot, Unit* target)
    {
        if (!bot || bot->GetMapId()!=MapId || !target || !target->IsPlayer() || target==bot
            || !target->HasCharmer() || !target->IsAlive() || !target->IsInMap(bot)
            // A charmed raider is controlled by the boss. Check the actual
            // raid roster, then validate the hostile owner and its aura.
            || !bot->IsInGroup(target,false,true)) return false;
        Unit* owner=target->GetCharmer();
        return IsBoss(owner) && owner->IsInCombat()
            && target->GetSpellAuraHolder(37749,owner->GetObjectGuid()) && bot->CanAttack(target);
    }

    Player* MadnessTarget(Player* bot)
    {
        if (!bot || bot->GetMapId()!=MapId || !bot->GetGroup() || Whispered(bot)) return nullptr;
        Player* pick=nullptr;
        for (auto* it=bot->GetGroup()->GetFirstMember();it;it=it->next())
        {
            Player* p=it->getSource();
            if (!p || !p->HasCharmer() || !Madness(bot,p)) continue;
            if (!pick || p->GetHealth()<pick->GetHealth()) pick=p;
        }
        if (!pick) return nullptr;
        Creature* boss=Active(bot);
        if (!boss || boss->GetVictim()==bot || (bot->getClass()==CLASS_WARLOCK
            && Warlock(bot)==bot && (boss->HasAura(Demon) || boss->GetHealthPercent()<=15.f))) return nullptr;
        return pick;
    }

    unsigned InnerManaReserve(Player* bot)
    {
        Creature* boss=Active(bot);
        if (!boss || boss->GetHealthPercent()<=15.f || boss->GetVictim()==bot || Whispered(bot)) return 0;
        // Five Smites or two hunter kiting windows.
        return 2000u;
    }

    bool ReserveMana(Player* bot, Unit* target, SpellEntry const* spell)
    {
        if (bot->GetMapId()!=MapId || !bot->IsInCombat() || !target || spell->powerType!=POWER_MANA
            || bot->GetPower(POWER_MANA)>4000 || Whispered(bot)) return false;
        if (PlayerbotAI::IsTank(bot))
        {
            // A relief paladin after Lay on Hands needs the next Exorcism
            // more than a block buff with no incoming melee.
            if (bot->getClass()!=CLASS_PALADIN || target!=bot || !bot->getAttackers().empty()
                || sSpellMgr.GetFirstSpellInChain(spell->Id)!=20925) return false;
            Creature* boss=Active(bot);
            return boss && boss->GetHealthPercent()>15.f && boss->GetVictim()!=bot
                && bot->GetPower(POWER_MANA)<2000u+Spell::CalculatePowerCost(spell,bot,nullptr,nullptr,false);
        }
        // Keep five Smites (5*385) available.
        // Emergency triage, tank coverage and personal demons can spend it.
        bool const healing=PlayerbotAI::IsHealSpell(spell);
        if (healing)
        {
            if (!target->IsPlayer() || target->GetHealthPercent()<70.f || BleedingPlayer(target)) return false;
            // Do not roll HoTs on an idle tank at the expense of the duel.
            // Keep the demon holder and the actual victim covered.
            if (PlayerbotAI::IsTank(static_cast<Player*>(target)))
            {
                Creature* boss=Active(bot);
                if (!boss || !boss->HasAura(Demon) || boss->GetVictim()==target) return false;
            }
            if (target->getClass()==CLASS_WARLOCK && HealingAnchor(bot)==target) return false;
        }
        else if (!IsBoss(target) || bot->getClass()==CLASS_WARLOCK
            || (bot->getClass()==CLASS_HUNTER && misdirection::RedirectedShot(bot,target,spell))) return false;
        uint32 const reserve=InnerManaReserve(bot);
        if (!reserve) return false;
        uint32 const cost=Spell::CalculatePowerCost(spell,bot,nullptr,nullptr,false);
        return cost && bot->GetPower(POWER_MANA)<reserve+cost;
    }

    bool AllowsTarget(Player* bot, Unit* caster, Unit* target)
    {
        if (!bot || !target || bot->GetMapId()!=MapId || bot->isRealPlayer()) return true;
        if (caster!=bot && IsBinder(target)) return false;
        // [2026-12-24 站长口径] 猎人心魔期间自己的宠物也要帮忙打；
        // 否则 Inner 只放行本人施法者，宠物选怪被拒而一直站在首领旁。
        if (target->GetEntry()==Inner)
            return (caster==bot || (caster==bot->GetPet() && !OwnerFinishesInner(bot,target)))
                && PersonalTarget(bot,target);
        if (target->GetEntry()!=Leo && target->GetEntry()!=Shadow) return true;
        if (Whispered(bot)) return false;
        if (target->GetEntry()==Shadow) return DemonTank(bot,target)==bot;
        if (caster!=bot && RecallPet(bot)) return false;
        if (DemonEnding(target) && !PlayerbotAI::IsTank(bot)) return false;
        SpellAuraHolder* spin=target->GetSpellAuraHolder(Spin);
        if (spin && bot->getClass()==CLASS_HUNTER && (bot->HasAura(34477)
            || (spin->GetAuraDuration()<=5000 && bot->HasSpell(34477) && bot->IsSpellReady(34477)))) return false;
        return !spin || (spin->GetAuraDuration()>StopBeforeResetMs && caster==bot
            && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsRanged(bot));
    }

    Player* DemonTank(Player* bot, Unit* enemy)
    {
        if (!bot || !enemy || !bot->GetGroup() || bot->GetMapId()!=MapId || !enemy->IsInMap(bot)) return nullptr;
        if (enemy->GetEntry()==Leo && enemy->HasAura(Demon)) return Warlock(bot);
        if (enemy->GetEntry()==Shadow && enemy->GetTypeId()==TYPEID_UNIT)
            if (Creature* boss=Active(bot); boss && static_cast<Creature*>(enemy)->GetSpawnerGuid()==boss->GetObjectGuid())
                return Warlock(bot);
        return nullptr;
    }

    Player* HealingAnchor(Player* bot)
    {
        Creature* boss=Active(bot);
        return boss && (boss->HasAura(Demon) || ShadowOf(boss)) ? Warlock(bot) : nullptr;
    }

    void OnReadyCheck(Player* requester)
    {
        if (requester->GetMapId()!=MapId || !requester->GetGroup()) return;
        auto* selected=requester->GetMap()->GetCreature(requester->GetSelectionGuid());
        bool const requested=selected && (IsBinder(selected) || IsBoss(selected));
        auto state=OpeningFor(requester,requested);
        if (!state) return;
        *state=Opening{};
        if (!requested) return;
        auto* instance=dynamic_cast<ScriptedInstance*>(requester->GetInstanceData());
        Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Leo,true) : nullptr;
        if (!boss || !boss->HasAura(37546) || !requester->IsWithinDistInMap(boss,95.f)) return;
        // Use the open side opposite the binders before the pull. Fit the
        // full ring only after they engage. Keep healers on the inner arc.
        std::vector<Player*> rows[2];
        for (auto* it=requester->GetGroup()->GetFirstMember();it;it=it->next())
        {
            Player* p=it->getSource();
            if (!p || !p->IsInMap(requester) || !p->IsAlive() || p->IsGameMaster()
                || p->isRealPlayer() || PlayerbotAI::IsTank(p) || !p->GetPlayerbotAI()) continue;
            if (PlayerbotAI::IsHeal(p)) rows[1].push_back(p);
            else if (p->GetPlayerbotAI()->IsRanged(p)) rows[0].push_back(p);
        }
        state->preparing=true;
        for (auto& row : rows)
        {
            for (size_t i=0;i<row.size();++i)
            {
                float const angle=(115.f+107.f*(float(i)+.5f)/float(row.size()))*(M_PI_F/180.f);
                auto& point=state->destinations[row[i]->GetGUIDLow()].point;
                point=RoomCenter;
                float const radius=SectorRadius(row[i]);
                point.x+=radius*std::cos(angle);
                point.y+=radius*std::sin(angle);
            }
        }
    }

    bool HasPrepullPost(Player* member)
    {
        if (member->GetMapId()!=MapId || !member->GetGroup() || !member->GetPlayerbotAI()
            || !member->GetPlayerbotAI()->IsRaidReadyHolding()) return false;
        auto state=OpeningFor(member,false);
        return state && state->preparing && state->destinations.count(member->GetGUIDLow());
    }

    bool ReadyForCheck(Player* member, bool move)
    {
        if (member->GetMapId()!=MapId || !member->GetGroup()) return true;
        auto state=OpeningFor(member,false);
        if (!state || !state->preparing) return true;
        // Ready holding suppresses normal non-combat preparation.
        if (move && !member->IsInCombat() && BindTank(member)) return false;
        auto it=state->destinations.find(member->GetGUIDLow());
        if (it==state->destinations.end()) return true;
        auto goal=it->second.point;
        if (partypos::ReachedPoint2d(member,goal.x,goal.y,botmove::MoveOptions{}.tolerance)) return true;
        if (!move || member->IsInCombat() || !movementplanning::Frame::Allowed()
            || member->IsNonMeleeSpellCasted(false,false,true)
            || !member->GetPlayerbotAI()->CanMove() || member->GetPlayerbotAI()->IsJumping()) return false;
        auto& motion=*member->GetMotionMaster();
        if (motion.OwnsBotMovement(MovementOwner::BossMechanic) && !member->movespline->Finalized()) return false;
        if (!state->departures.Take(member->GetGUIDLow(),WorldTimer::tickTime())) return false;
        auto blocked=[&](char const* why)
        {
            if (!it->second.started && std::getenv("PB_TACTIC_TRACE"))
                sLog.outString("[LEO-READY] member=%s goal=%.2f,%.2f,%.2f blocked=%s",
                    member->GetName(),goal.x,goal.y,goal.z,why ? why : "move");
            it->second.started=true;
        };
        if (!partypos::TerrainOK(member->GetMap(),goal.z,goal.x,goal.y,goal.z))
        {
            blocked("ground");
            return false;
        }
        MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
        char const* failure=nullptr;
        // The far side of the opening arc can require more than one path.
        // Keep the assigned point until ReachedPoint2d confirms arrival.
        if (!encounterposition::MoveToPoint(member,goal,{},nullptr,1.f,false,&failure,spread::RouteEnd::Advance))
            blocked(failure);
        return false;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (bot->GetMapId()!=MapId || !bot->IsAlive() || bot->isRealPlayer() || bot->HasCharmer()) return false;
        // A personal summon remains the player's responsibility even while
        // the boss has no victim during a threat reset.
        if (Whispered(bot))
        {
            if (Creature* enemy=PersonalDemon(bot)) FightInner(ai,enemy);
            else dpsfsm::SuspendOffense(bot);
            return true;
        }
        if (BinderOpening(ai)) return true;
        Creature* boss=Active(bot,true);
        if (!boss) return false;
        Observe(boss,LocalMs());
        Creature* demon=boss->HasAura(Demon) ? boss : ShadowOf(boss);
        Player* tank=demon ? Warlock(bot) : nullptr;
        bool const spinning=Whirling(boss);
        // Fire the prepared instant while still in range, before the
        // post-spin move takes ownership. Keep the movement decision.
        if (!spinning && bot->getClass()==CLASS_HUNTER && bot->HasAura(34477)
            && !ai->SkillIssuedThisTick())
        {
            bool handled=false;
            TryRedirect(ai,handled);
        }
        auto* spin=spinning ? boss->GetSpellAuraHolder(Spin) : nullptr;
        // Land the heal before the threat wipe without cancelling an active cast.
        if (spin && spin->GetAuraDuration()<=3000 && spin->GetAuraDuration()>250
            && bot->GetHealthPercent()>50.f && bot->GetMaxHealth()-bot->GetHealth()>=2500
            && !ai->SkillIssuedThisTick())
            partysupply::TryEmergencyConsumable(ai,true);
        if (PlayerbotAI::IsTank(bot))
        {
            // Reserve 5 rage for Feral Charge and 20 for Mangle. Start
            // Enrage early so its armour penalty expires before pickup.
            if (spin && spin->GetAuraDuration()>=10000
                && (bot->GetShapeshiftForm()==FORM_BEAR || bot->GetShapeshiftForm()==FORM_DIREBEAR)
                && bot->GetPower(POWER_RAGE)<250 && !ai->SkillIssuedThisTick()
                && bot->HasSpell(5229) && bot->IsSpellReady(5229))
                ai->CastSpell(5229,bot);
            if (spinning && TrackSpin(ai,boss)) return true;
            if (!spinning)
            {
                auto& motion=*bot->GetMotionMaster();
                if (motion.OwnsBotMovement(MovementOwner::BossMechanic)
                    && motion.GetCurrentMovementGeneratorType()==CHASE_MOTION_TYPE
                    && motion.GetCurrent() && motion.GetCurrent()->GetCurrentTarget()==boss
                    && !static_cast<ChaseMovementGenerator const*>(motion.GetCurrent())->IsCombat())
                    botmove::StopOwned(bot,MovementOwner::BossMechanic);
                if (BringIn(ai,boss) || RefreshTankBleed(ai,boss)) return true;
            }
        }
        bool const healer=PlayerbotAI::IsHeal(bot);
        bool const melee=!healer && !PlayerbotAI::IsTank(bot) && !ai->IsRanged(bot);
        bool const burn=boss->GetHealthPercent()<15.f;
        // During the final burn keep the damage window, then step just
        // beyond the sweep before its earliest possible start.
        uint32 untilSpin=0;
        bool const hold=melee && !spinning && Remaining(boss,Forecast::Whirl,untilSpin)
            && untilSpin<=(burn ? 3000u : SpreadLead);
        // Spread only while the boss is untargetable. The human tank and
        // the shadow receiver must be ready to attack on the first frame.
        bool const splitSpread=burn && !melee && Splitting(boss) && !FireGearFor(bot);
        if ((!burn || splitSpread) && !PlayerbotAI::IsTank(bot) && (!melee || hold || spinning)
            && TakeSector(ai,boss)) return true;
        // Healers also need one second of clearance when the next turn
        // changes direction. Beyond that, only the pursuit lane retreats.
        float const retreat=spinning ? SpinRetreatRadius(bot,boss) : 0.f;
        bool const dodge=retreat>0.f;
        bool const outer=!spinning && tank!=bot && Humanoid(boss) && !PlayerbotAI::IsTank(bot)
            && (!melee || hold);
        // Keep a loose perimeter. A player with aggro must let the tank
        // catch up instead of dragging the boss through the back line.
        if (dodge || (tank && tank!=bot) || (outer && boss->GetVictim()!=bot))
        {
            auto hazards=botmove::RouteHazards(bot);
            if (dodge)
            {
                // Do not send the interceptors on a 33 yd retreat they
                // cannot finish before the next threat reset.
                Avoid(hazards,bot,boss,PlayerbotAI::IsTank(bot) ? 12.f : retreat);
            }
            else if (spinning) Avoid(hazards,bot,boss,Sweep);
            if (tank && tank!=bot) Avoid(hazards,bot,tank,ChaosRadius);
            if (outer) Avoid(hazards,bot,boss,burn && melee ? Sweep+5.f : HumanAvoidance);
            // The spinner crosses 7.5 yd between ordinary planning frames.
            // Give a stationary raider one shared, bounded escape probe now.
            // Keep moving splines on the existing validation/replan cadence.
            auto const escape=[&]
            {
                if (dodge && bot->movespline->Finalized() && !movementplanning::Frame::Allowed())
                {
                    auto state=OpeningFor(bot,true);
                    return botmove::EscapeFromHazards(bot,hazards,state->departures);
                }
                // A radial exit beside the shadow tank can put melee back
                // on the same blocked approach on every chase attempt.
                if (burn && melee && !hold && !spinning && tank && bot->CanAttack(boss))
                {
                    G3D::Vector3 const target(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
                    botmove::HazardEscapeSearch search;
                    search.towards=&target;
                    search.maxQueries=3;
                    return botmove::EscapeFromHazards(bot,hazards,{},search);
                }
                return spinning || outer ? Retreat(bot,boss,hazards)
                    : botmove::EscapeFromHazards(bot,hazards);
            }();
            if (escape==botmove::HazardEscape::Moving || (!outer && escape!=botmove::HazardEscape::NotNeeded))
            {
                dpsfsm::SuspendOffense(bot);
                return true;
            }
        }
        if (spinning)
        {
            // A failed stationary heal must not fall through to the normal
            // range/LOS chase. Keep the reservation for in-range casts too.
            if (!bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Escape))
                botmove::StopOwned(bot,MovementOwner::Escape);
            if (!botmove::Hold(bot,MovementOwner::BossMechanic)) return true;
            if (healer)
            {
                dpsfsm::TickStationaryEncounterHealing(ai,true);
                return true;
            }
        }
        // Rebind only a living recipient, never chase or interrupt a dodge.
        if (!spinning && !bot->IsMoving() && bot->getAttackers().empty() && BindTank(bot)) return true;
        if (demon==boss && tank==bot) FormClock(bot,boss);
        bool const preload=!demon && !dodge && Preloading(bot,boss);
        if (preload && Preload(ai,boss)) return true;
        // During demon form the assigned warlock bypasses the normal mana
        // rotation. Top off before the reset, then use the shared low-mana rule.
        if (preload && !spinning && boss->GetVictim()!=bot && bot->getAttackers().empty()
            && bot->GetPowerPercent(POWER_MANA)<80.f && bot->GetHealthPercent()>=90.f
            && !ai->SkillIssuedThisTick() && !bot->HasGCD(nullptr)
            && !bot->IsNonMeleeSpellCasted(false,false,true))
        {
            uint32 left=0;
            if (Remaining(boss,Forecast::Form,left) && left>3000u && ai->CastSpell("life tap",bot))
                return true;
        }
        if (DemonEnding(boss) && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot))
        {
            dpsfsm::SuspendOffense(bot);
            return true;
        }
        // An escape can strand a healer on the far wall. Once the human
        // holder has threat, recover range without following a random fixate.
        Player* holder=healer && outer ? Holder(bot,boss) : nullptr;
        bool const recover=holder && boss->getThreatManager().getThreat(holder)>0.f
            && !bot->IsWithinDistInMap(holder,40.f);
        bool const hunter=bot->getClass()==CLASS_HUNTER;
        bool const resume=burn && !spinning && !healer && !melee && tank!=bot
            && !PlayerbotAI::IsTank(bot) && bot->CanAttack(boss);
        bool const close=preload || resume || (outer && hunter && boss->GetVictim()!=bot);
        float const limit=preload ? 30.f : close ? 35.f : 40.f;
        if (!spinning && (close || recover || (demon==boss && tank!=bot && !healer && !DemonEnding(boss)))
            && !bot->IsWithinDistInMap(boss,limit) && !bot->IsNonMeleeSpellCasted(false,false,true))
        {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                && !bot->movespline->Finalized()) return !healer;
            if (movementplanning::Frame::Allowed() && ai->CanMove() && !ai->IsJumping())
            {
                auto state=OpeningFor(bot,true);
                if (state->departures.Take(bot->GetGUIDLow(),WorldTimer::tickTime())
                    && botmove::MoveTo(bot,boss,27.f)) return !healer;
            }
        }
        if (tank==bot)
        {
            // The assigned caster temporarily tanks instead of dealing raid DPS.
            for (uint32 id : {1038u,25895u})
                if (bot->HasAura(id)) bot->RemoveAurasDueToSpell(id);
            bool const ready=(!spinning || (bot->IsWithinDistInMap(demon,25.f) && bot->IsWithinLOSInMap(demon,true)))
                && Prepare(ai,demon,false);
            if (ready && resources::TryTankLifeTap(ai,demon)) return true;
            bool const cast=ready && ai->CastSpell("searing pain",demon);
            if (std::getenv("PB_TACTIC_TRACE"))
            {
                static thread_local uint32 last=0;
                uint32 const now=LocalMs();
                if (!last || WorldTimer::getMSTimeDiff(last,now)>=2000)
                {
                    last=now;
                    uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id","searing pain")->Get();
                    sLog.outString("[LEO-TANK] guid=%u fire=%u maxhp=%u spell=%u range=%.1f ready=%u cast=%u casting=%u gcd=%u moving=%u threat=%.1f",
                        bot->GetGUIDLow(),uint32(bot->GetResistance(SPELL_SCHOOL_FIRE)),bot->GetMaxHealth(),
                        id,std::sqrt(bot->GetDistance(demon,true,DIST_CALC_NONE)),uint32(ready),uint32(cast),
                        uint32(bot->IsNonMeleeSpellCasted(false)),uint32(bot->HasGCD(nullptr)),
                        uint32(bot->IsMoving()),demon->getThreatManager().getThreat(bot));
                }
            }
            return true;
        }
        // Permit safe ranged attacks without walking back into the spin.
        if (hold || (spinning && !PlayerbotAI::IsHeal(bot) && (!AllowsTarget(bot,bot,boss)
            || !bot->IsWithinDistInMap(boss,partypos::UsableCombatRange(bot,boss,partypos::ROLE_RANGED,false)))))
        {
            dpsfsm::SuspendOffense(bot);
            return true;
        }
        return false;
    }
}
