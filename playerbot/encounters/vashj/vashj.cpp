#include "playerbot/CombatResourcePolicy.h"
#include "playerbot/CombatCooldowns.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BotMovement.h"
#include "playerbot/BotHazardEscape.h"
#include "Entities/DynamicObject.h"
#include "playerbot/HazardModel.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PartySupply.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/paladin/PaladinAuraPolicy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "Entities/GameObject.h"
#include "Entities/Item.h"
#include "Loot/LootMgr.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "Spells/SpellAuras.h"
#include "Server/WorldSession.h"
#include "Server/WorldPacket.h"
#include "Chat/Chat.h"
#include "Groups/Group.h"
#include "Entities/Pet.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

namespace ai::vashj
{
    namespace
    {
        constexpr unsigned Enchanted=21958, Tainted=22009, Elite=22055, Strider=22056, Sporebat=22140;
        constexpr unsigned StaticCharge=38280, Barrier=38112, Core=31088;
        constexpr unsigned Grounding=8178, Persuasion=38511;
        constexpr unsigned Entangle=38316, Freedom=1044;
        constexpr float RootClearance=19.f; // 15 yd Entangle plus movement and positioning margin
        constexpr unsigned ForkedLightning=38145;
        constexpr unsigned Panic=38258;
        constexpr float X=29.83f, Y=-923.27f, Z=42.9f;
        constexpr float PlatformRadius=27.f;
        constexpr float EliteStackRadius=10.f, RaidRadius=12.f;
        // Map 548: top of the stairs, outside the inner water interception ring.
        constexpr float StairLip=58.f;
        constexpr float GuardLaneRadius=30.f, GuardRadius=46.f;
        // Keep ordinary intercepts local across successive waters. This
        // still covers all 19 stair lanes before the inner ring at 27 yd.
        constexpr float HunterPostRadius=10.f;
        constexpr float Tau=6.2831853f;
        using Point = spread::Point;

        constexpr size_t Sectors=4;

        size_t Sector(Unit const* mob)
        {
            float a=std::atan2(mob->GetPositionY()-Y,mob->GetPositionX()-X);
            if (a<0.f) a+=Tau;
            // Split at the wall between the 350 and 34 degree stairs,
            // then at the gaps between connected spawn lanes.
            float const degrees=a*360.f/Tau;
            if (degrees<16.f || degrees>=301.f) return 0;
            if (degrees<132.f) return 1;
            return degrees<225.f ? 2 : 3;
        }

        Point Ring(float angle, float radius)
        {
            return {X + radius*std::cos(angle),Y + radius*std::sin(angle),radius < 24.f ? Z : 41.5f};
        }

        Player* Member(Player* bot,unsigned id)
        {
            Player* p = id ? bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id)) : nullptr;
            return p && p->IsAlive() && p->IsInWorld() && p->GetGroup()==bot->GetGroup() ? p : nullptr;
        }

        bool Move(Player* bot,Point p,float tolerance=1.6f)
        {
            if (partypos::ReachedPoint2d(bot,p.x,p.y,tolerance)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            return botmove::MoveTo(bot,p.x,p.y,p.z,{false,tolerance});
        }

        float WaterRange(Player* bot);

        bool Advance(Player* bot,Point const& goal,char const** reason=nullptr)
        {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            return encounterposition::MoveToPoint(bot,goal,{},nullptr,1.6f,false,reason,spread::RouteEnd::Advance);
        }

        // Only interrupt after the movement owner actually accepted a route.
        bool EscapeStarted(Player* bot,bool moved)
        {
            if (moved && !bot->movespline->Finalized() && bot->IsNonMeleeSpellCasted(false))
                encounterposition::InterruptSlotCast(bot->GetPlayerbotAI(),bot);
            return moved;
        }

        bool Approach(Player* bot,Unit* target,float range)
        {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            return botmove::MoveTo(bot,target,range);
        }
    }

    struct State
    {
        ObjectGuid boss;
        unsigned main=0, phase=1;
        std::vector<unsigned> tanks, healers, ranged, melee;
        std::map<unsigned,float> angle, finalAngle;
        std::map<unsigned,Point> chargeOrigins;
        botmove::HazardEscapeBudget sporeBudget;
        unsigned poolTank=0;
        Point poolCenter{}, poolSeat{};
        uint32 carryAt=0, carryLogAt=0;
        std::vector<ObjectGuid> nearby;
        ObjectGuid corpse, tainted;
        unsigned collector=0, interceptTank=0, coreTank=0, slowMage=0, reliefMage=0, taintedHunter=0, taintedSupport=0;
        unsigned lightningTarget=0;
        bool raidDodges=false;
        std::map<unsigned,Point> lightningPosts;
        struct Kite
        {
            ObjectGuid strider;
            bool onDeck=false;
        };
        std::vector<Kite> kites;
        uint32 batWindowAt=0;
        uint32 shieldAt=0, waveAt=0, eliteAt=0;
        unsigned finalCarrier=0;
        uint32 countdownAt=0;
        unsigned announced=0;

        bool FinalCoreReady(Player* bot) const
        {
            Player* holder=finalCarrier && finalCarrier==carrier ? Member(bot,finalCarrier) : nullptr;
            return holder && holder->GetItemByEntry(Core);
        }

        // Aim five seconds before the fifth strider. Extra poison waves
        // neither advance the countdown nor restart it.
        uint32 UntilFinalOpen(uint32 now) const
        {
            constexpr uint32 openAt=62000u+4u*60000u-5000u;
            uint32 const elapsed=WorldTimer::getMSTimeDiff(shieldAt,now);
            return elapsed<openAt ? openAt-elapsed : 0u;
        }

        bool WaitForFinal(Player* holder,uint32 now)
        {
            if (!kites.empty() || (!announced && UntilFinalOpen(now)>3000u))
            {
                announced=0;
                return true;
            }
            if (!announced) countdownAt=now;
            uint32 const elapsed=WorldTimer::getMSTimeDiff(countdownAt,now);
            if (elapsed>=3000u) return false;
            unsigned const seconds=3u-elapsed/1000u;
            if (seconds!=announced)
            {
                announced=seconds;
                std::string const line="第四柱倒数 "+std::to_string(seconds)+" 秒，坦克准备接瓦斯琪！";
                WorldPacket packet;
                ChatHandler::BuildChatPacket(packet,CHAT_MSG_RAID,line.c_str(),LANG_UNIVERSAL,CHAT_TAG_NONE,
                    holder->GetObjectGuid(),holder->GetName());
                if (auto* group=holder->GetGroup()) group->BroadcastPacket(packet,true);
            }
            return true;
        }

        bool OnDeck(Unit const* walker) const
        {
            return walker && std::any_of(kites.begin(),kites.end(),[walker](Kite const& k) {
                return k.strider==walker->GetObjectGuid() && k.onDeck;
            });
        }

        bool HasDeckStrider() const
        {
            return std::any_of(kites.begin(),kites.end(),[](Kite const& k) { return k.onDeck; });
        }

        bool SnowDuty(unsigned id) const
        {
            return id==slowMage || (kites.size()>1 && id==reliefMage);
        }

        bool ChaseHealer(unsigned id) const
        {
            return phase==2 && !kites.empty() && healers.size()>2 && healers[2]==id;
        }

        // Keep damage on the oldest. Give the second mage the new
        // approach while the first channel is still needed.
        Kite* Assignment(unsigned id)
        {
            if (id==reliefMage && kites.size()>1) return &kites.back();
            return kites.empty() ? nullptr : &kites.front();
        }
        std::map<ObjectGuid,unsigned> pickups;
        std::map<ObjectGuid,uint32> pickupLogAt;
        uint32 scan=0, itemAt=0;
        unsigned looter=0, firstSender=0, relay=0, carrier=0;
        Point relayPost{}, returnPost{};
        unsigned returnHunter=0;
        std::map<unsigned,bool> hunterReady;
        void Ready(Player* player,bool value)
        {
            if (player->getClass()!=CLASS_HUNTER) return;
            bool& ready=hunterReady[player->GetGUIDLow()];
            if (ready==value) return;
            ready=value;
            sLog.outString("[VASHJ] core-ready=%s ready=%u",player->GetName(),unsigned(value));
        }
        unsigned relayOption=0, relayGoal=0, previousCarrier=0;
        std::vector<std::pair<unsigned,unsigned>> blockedRelays;
        float relayDistance=0.f;

        void RejectRoute(unsigned id)
        {
            blockedRelays.emplace_back(relayGoal,id);
            relay=relayOption=0;
        }
        uint32 relayAt=0, stunAt=0;
        std::vector<unsigned> guards, inner, runners;

        bool Guard(unsigned id) const
        {
            return id && std::find(guards.begin(),guards.end(),id)!=guards.end();
        }
        bool waterAssigned=false;

        bool Inner(unsigned id) const
        {
            return id!=slowMage && id!=looter && id!=relay
                && std::find(inner.begin(),inner.end(),id)!=inner.end();
        }

        bool Available(Player* player,bool guardShot=false) const
        {
            if (!player || player->HasAura(Panic) || player->HasAura(StaticCharge)) return false;
            unsigned const id=player->GetGUIDLow();
            return !SnowDuty(id) && (id!=relay || (guardShot && player->getClass()==CLASS_HUNTER)) && id!=looter
                && ((guardShot && id==carrier) || !player->GetItemByEntry(Core));
        }

        Creature* Get(Player* bot,ObjectGuid guid) const
        {
            return guid ? bot->GetMap()->GetAnyTypeCreature(guid) : nullptr;
        }

        static uint32 TauntSpell(Player* tank)
        {
            return tank->getClass()==CLASS_DRUID ? 6795u : tank->getClass()==CLASS_PALADIN ? 31789u : 355u;
        }

        bool HoldingElite(Player* bot,Player* tank) const
        {
            return std::any_of(nearby.begin(),nearby.end(),[&](ObjectGuid guid) {
                auto* c=Get(bot,guid);
                return c && c->IsAlive() && c->GetEntry()==Elite && c->GetVictim()==tank;
            });
        }

        Player* GroundedRelief(Player* bot,Creature* lady) const
        {
            for (unsigned id:tanks)
            {
                auto* p=Member(bot,id);
                if (!p || p->isRealPlayer() || p->HasCharmer() || p->IsCrowdControlled() || !p->HasAura(Grounding)
                    || p->HasAura(StaticCharge) || p->HasAura(ToxicSpores) || !p->CanReachWithMeleeAttack(lady)
                    || !p->HasSpell(TauntSpell(p)) || !p->IsSpellReady(TauntSpell(p)) || !p->IsWithinLOSInMap(lady)) continue;
                if (!HoldingElite(bot,p)) return p;
            }
            return nullptr;
        }

        unsigned BossTank(Player* bot) const
        {
            // A resisted taunt must not move the heal assignment off the real victim.
            if (phase!=2)
                if (auto* lady=Get(bot,boss); lady && lady->GetVictim())
                {
                    for (unsigned id:tanks)
                        if (auto* tank=Member(bot,id); tank && !tank->HasCharmer() && lady->GetVictim()==tank)
                            return id;
                    if (auto* next=GroundedRelief(bot,lady)) return next->GetGUIDLow();
                }
            // During the handoff the pull tank may still own an elite.
            // Leave that pack in place and send a free bot to Vashj.
            if (phase==3)
            {
                unsigned freeTank=0;
                for (unsigned id:tanks)
                {
                    auto* p=Member(bot,id);
                    if (!p || p->isRealPlayer() || p->HasCharmer() || p->IsCrowdControlled() || HoldingElite(bot,p)) continue;
                    if (!freeTank) freeTank=id;
                    if (auto* lady=Get(bot,boss); lady && p->CanReachWithMeleeAttack(lady)
                        && p->IsSpellReady(TauntSpell(p)) && p->IsWithinLOSInMap(lady)) return id;
                }
                if (freeTank) return freeTank;
            }
            for (unsigned id:{main,coreTank,collector})
                if (auto* tank=Member(bot,id); tank && !tank->HasCharmer()) return id;
            return 0;
        }

        void Refresh(Player* bot,Creature* lady)
        {
            uint32 now=WorldTimer::getMSTime();
            if (scan && WorldTimer::getMSTimeDiff(scan,now)<150) return;
            scan=now;
            bool const shield=lady->HasAura(Barrier) || lady->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_PACIFIED);
            unsigned next=shield ? 2 : phase==2 ? 3 : phase;
            if (next!=phase)
            {
                chargeOrigins.clear();
                phase=next;
                if (phase==2)
                {
                    shieldAt=waveAt=eliteAt=now;
                    finalCarrier=announced=0;
                }
                sLog.outString("[VASHJ] phase=%u hp=%.1f",phase,lady->GetHealthPercent());
            }
            if (phase==1) return;
            CreatureList list;
            GetCreatureListWithEntryInGrid(list,lady,{Enchanted,Elite,Strider,Spores},120.f);
            if (phase==2 && !FinalCoreReady(bot))
                GetCreatureListWithEntryInGrid(list,lady,Tainted,120.f);
            else
            {
                // Drop the assignment as well as the assist target. If the
                // last core is lost, the next scan can assign a new one.
                tainted.Clear();
                corpse.Clear();
                looter=taintedHunter=taintedSupport=0;
            }
            bool const bats=phase==3 && (!batWindowAt || WorldTimer::getMSTimeDiff(batWindowAt,now)<90000);
            if (bats) GetCreatureListWithEntryInGrid(list,lady,Sporebat,120.f);
            nearby.clear();
            ObjectGuid found;
            for (Creature* c:list)
            {
                if (c->GetEntry()==Tainted)
                {
                    if (c->IsAlive()) found=c->GetObjectGuid();
                    else if (c->GetObjectGuid()==tainted && c->m_loot) corpse=tainted;
                }
                if (c->IsAlive())
                {
                    nearby.push_back(c->GetObjectGuid());
                    if (c->GetEntry()==Strider && std::none_of(kites.begin(),kites.end(),
                        [c](Kite const& k) { return k.strider==c->GetObjectGuid(); }))
                    {
                        waveAt=now;
                        kites.push_back({c->GetObjectGuid()});
                    }
                    if (c->GetEntry()==Elite)
                    {
                        if (!pickups.count(c->GetObjectGuid())) eliteAt=now;
                        if (phase==3) continue;
                        auto& pickup=pickups[c->GetObjectGuid()];
                        Player* pal=Member(bot,collector);
                        // The pickup bear brings each new elite into melee. Once
                        // the collector takes over, a threat swing is his to fix.
                        Player* bear=Member(bot,interceptTank);
                        unsigned const prior=pickup;
                        // A human tank cannot execute the bot intercept order.
                        // Give the collector the assignment before melee range.
                        if (pal && !pal->isRealPlayer() && bear && bear->isRealPlayer()
                            && (!Member(bot,pickup) || pickup==interceptTank))
                            pickup=collector;
                        else if (!Member(bot,pickup))
                        {
                            pickup=bear ? interceptTank : pal ? collector : 0;
                            if (!pickup)
                                for (unsigned id:tanks)
                                    if (id!=coreTank && Member(bot,id)) { pickup=id; break; }
                        }
                        if (pal && pal->CanReachWithMeleeAttack(c)
                            && (c->GetVictim()==pal || (bear && c->GetVictim()==bear && pal->IsSpellReady(31789))))
                            pickup=collector;
                        if (pickup && prior!=pickup)
                            sLog.outString("[VASHJ] elite=%u owner=%u prior=%u",c->GetGUIDLow(),pickup,prior);
                    }
                }
            }
            // Decide only after scanning the complete pack, independent of grid order.
            if (phase==3)
            {
                // Start the hunters' window after the last living elite dies.
                if (!batWindowAt && std::none_of(list.begin(),list.end(),[](Creature* c) {
                    return c->GetEntry()==Elite && c->IsAlive();
                })) batWindowAt=now;
                unsigned const mt=BossTank(bot);
                for (auto guid:nearby)
                    if (auto* c=Get(bot,guid); c && c->GetEntry()==Elite)
                    {
                        unsigned& owner=pickups[guid];
                        unsigned nextOwner=mt;
                        for (unsigned id:tanks)
                        {
                            auto* p=Member(bot,id);
                            if (!p || id==mt || p->HasCharmer()) continue;
                            if (c->GetVictim()==p) { nextOwner=id; break; }
                            if (!p->isRealPlayer() && (nextOwner==mt || id==owner)) nextOwner=id;
                        }
                        owner=nextOwner;
                    }
            }
            ObjectGuid const coveredByRelief=kites.size()>1 ? kites.back().strider : ObjectGuid();
            kites.erase(std::remove_if(kites.begin(),kites.end(),[&](Kite const& k) {
                return std::find(nearby.begin(),nearby.end(),k.strider)==nearby.end();
            }),kites.end());
            if (kites.size()==1 && kites.front().strider==coveredByRelief)
                if (Player* relief=Member(bot,reliefMage))
                    if (Spell* ch=relief->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                        ch && ch->m_spellInfo && ch->m_spellInfo->Id==10)
                        std::swap(slowMage,reliefMage);
            // Keep the two trained casters out of jobs that can take
            // them off the platform. Only the current channel owner is busy.
            if ((phase==2 || !kites.empty()) && (!Member(bot,slowMage) || !Member(bot,reliefMage)))
            {
                Player* mage=Member(bot,slowMage);
                Player* partner=nullptr;
                for (unsigned id:ranged)
                {
                    Player* p=Member(bot,id);
                    if (!p || p->getClass()!=CLASS_MAGE || Guard(id) || p->isRealPlayer() || !p->HasSpell(10)
                        || !encountercombat::HasImprovedBlizzard(p) || id==relay || id==looter
                        || p->GetItemByEntry(Core)) continue;
                    if (p==mage || Inner(id) || !p->GetPlayerbotAI()) continue;
                    if (!mage) mage=p;
                    else if (!partner) partner=p;
                    if (partner) break;
                }
                if (!Member(bot,slowMage) && partner && partner->HasSpell(12519) && !mage->HasSpell(12519))
                    std::swap(mage,partner);
                if (mage && slowMage!=mage->GetGUIDLow())
                    sLog.outString("[VASHJ] blizzard-mage=%s",mage->GetName());
                slowMage=mage ? mage->GetGUIDLow() : 0;
                reliefMage=partner ? partner->GetGUIDLow() : 0;
            }
            for (auto& k:kites)
            {
                Creature* walker=Get(bot,k.strider);
                if (!walker || !walker->IsAlive()) continue;
                // Observe the arrival once. Moving back across the lip must not
                // disable attacks or interrupt Blizzard.
                if (!k.onDeck && walker->GetDistance2d(X,Y)<=StairLip)
                {
                    k.onDeck=true;
                    sLog.outString("[VASHJ] strider=%u on-deck",walker->GetGUIDLow());
                }
            }
            if (phase!=2) return;
            // Preserve fixed sectors across temporary duties. Hunters and
            // spare warlocks are already posted. Reserve the Blizzard mage
            // before filling any remaining posts with other ranged DPS.
            if (!waterAssigned)
            {
                waterAssigned=true;
                for (unsigned id:ranged)
                {
                    auto vacancy=std::find(guards.begin(),guards.end(),0u);
                    if (vacancy==guards.end()) break;
                    if (!Guard(id) && id!=slowMage && id!=reliefMage && Member(bot,id))
                        *vacancy=id;
                }
                for (size_t i=0;i<guards.size();++i)
                    if (Player* p=Member(bot,guards[i]))
                        sLog.outString("[VASHJ] guard=%s sector=%u",p->GetName(),unsigned(i));
                // Reserve two interceptors before assigning core duties. The
                // remaining damage dealers stay on striders and held elites.
                for (unsigned pass=0;pass<3 && inner.size()<2;++pass)
                    for (unsigned id:ranged)
                    {
                        if (inner.size()==2) break;
                        Player* p=Member(bot,id);
                        if (!p || id==slowMage || id==reliefMage || Guard(id)
                            || std::find(inner.begin(),inner.end(),id)!=inner.end()) continue;
                        if (pass==0 && p->getClass()!=CLASS_PRIEST) continue;
                        if (pass==1 && p->getClass()!=CLASS_SHAMAN && p->getClass()!=CLASS_MAGE) continue;
                        inner.push_back(id);
                        sLog.outString("[VASHJ] inner-water=%s",p->GetName());
                    }
                if (runners.empty()) runners=inner;
            }
            // Keep a living guard's sector during temporary mechanics. Replace
            // a lost guard only from uncommitted ranged, never the core team.
            for (unsigned& slot:guards)
            {
                if (Member(bot,slot)) continue;
                for (unsigned id:ranged)
                {
                    if (Guard(id) || Inner(id) || id==slowMage || id==reliefMage || id==carrier
                        || id==taintedHunter || id==taintedSupport || id==lightningTarget
                        || std::find(runners.begin(),runners.end(),id)!=runners.end()) continue;
                    Player* p=Member(bot,id);
                    if (!Available(p) || !p->GetPlayerbotAI() || p->isRealPlayer() || p->HasCharmer()
                        || p->IsBeingTeleported() || PlayerbotAI::IsTank(p) || PlayerbotAI::IsHeal(p)) continue;
                    if (std::any_of(kites.begin(),kites.end(),[&](Kite const& k) {
                        Creature* walker=Get(bot,k.strider);
                        return walker && walker->GetVictim()==p;
                    })) continue;
                    slot=id;
                    break;
                }
            }
            if (!found)
            {
                taintedHunter=taintedSupport=0;
                if (!corpse) looter=0;
                return;
            }
            // CoreDuty runs before the live target. A previous corpse must
            // not send this wave's runner back to the opposite stair.
            if (found!=tainted) corpse.Clear();
            if (coreTank && relay==coreTank) RejectRoute(coreTank);
            // Start the runner on visual contact, before the corpse appears.
            if (found!=tainted || !Member(bot,looter))
            {
                looter=0;
                float best=1000.f;
                if (Creature* poison=Get(bot,found))
                    for (unsigned id:runners)
                        if (Player* p=Member(bot,id);Available(p) && p->getClass()!=CLASS_HUNTER
                            && (id==coreTank || InsideDeck(StairLip,poison->GetPositionX(),poison->GetPositionY())))
                        {
                            // Compare arrival times. A ready rank 3 Sprint
                            // covers an opposite stair before the poison fades.
                            float speed=p->GetSpeed(MOVE_RUN);
                            float const distance=poison->GetDistance(p);
                            if (distance>PlatformRadius && p->getClass()==CLASS_ROGUE && p->HasSpell(11305)
                                && p->IsSpellReady(11305) && !p->HasAura(11305)) speed*=1.70f;
                            if (speed<=0.f) continue;
                            float const eta=distance/speed;
                            if (eta<best) { best=eta; looter=id; }
                        }
                if (Player* runner=Member(bot,looter))
                    sLog.outString("[VASHJ] runner=%s tainted=%u",runner->GetName(),uint32(found.GetCounter()));
            }
            taintedSupport=!coreTank && melee.empty() ? looter : 0;
            Player* current=found==tainted ? Member(bot,taintedHunter) : nullptr;
            Creature* mob=Get(bot,found);
            if (!mob) return;
            auto inShot=[&](Player* guard) {
                return guard->IsWithinDistInMap(mob,WaterRange(guard))
                    && (guard->getClass()!=CLASS_HUNTER || !guard->IsWithinDistInMap(mob,5.f))
                    && guard->CanAttack(mob) && guard->IsWithinLOSInMap(mob);
            };
            bool const committed=Available(current);
            if (committed && inShot(current)) return;
            // Assign on sight. Sector ownership is for ordinary water only.
            // Prefer an immediate shot, then the nearest available guard.
            Player* hunter=nullptr;
            bool canShoot=false;
            unsigned const local=guards[Sector(mob)];
            for (unsigned id:guards)
            {
                Player* guard=Member(bot,id);
                if (!Available(guard)) continue;
                bool const shot=inShot(guard);
                // A clear shot wins. Otherwise approach from the connected
                // stair instead of dispatching a closer hunter across the wall.
                if (!hunter || (shot!=canShoot ? shot :
                    !shot && (id==local || hunter->GetGUIDLow()==local) ? id==local :
                    mob->GetDistance(guard)<mob->GetDistance(hunter)))
                {
                    hunter=guard;
                    canShoot=shot;
                }
            }
            // Do not switch between two runners. Only hand a live chase
            // to a guard who can already shoot from the new side.
            if (!canShoot && (committed || (current && current->HasAura(Panic)))) return;
            tainted=found;
            taintedHunter=0;
            if (hunter)
            {
                taintedHunter=hunter->GetGUIDLow();
                sLog.outString("[VASHJ] tainted=%u at %.1f %.1f guard=%s",mob->GetGUIDLow(),
                    mob->GetPositionX(),mob->GetPositionY(),hunter->GetName());
            }
        }
    };

    std::shared_ptr<State> Bind(Creature* boss,unsigned main,std::vector<encountergroup::ReadyMember> const& roster)
    {
        auto s=std::make_shared<State>();
        std::vector<unsigned> guardWarlocks;
        std::vector<encountergroup::ReadyMember const*> healerSeats;
        s->main=main;
        s->boss=boss->GetObjectGuid();
        for (auto const& r:roster)
        {
            unsigned const id=r.member.guid;
            if (r.member.tank)
            {
                s->tanks.push_back(id);
                if (!s->collector && r.member.classId==CLASS_PALADIN) s->collector=id;
            }
            else if (r.member.healer)
            {
                s->healers.push_back(id);
                healerSeats.push_back(&r);
            }
            else if (!r.human)
            {
                Player* p=boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
                if (!p || !p->GetPlayerbotAI()) continue;
                if (p->GetPlayerbotAI()->IsMelee(p))
                {
                    s->melee.push_back(id);
                    continue;
                }
                s->ranged.push_back(id);
                if (r.member.classId==CLASS_WARLOCK) guardWarlocks.push_back(id);
                if (r.member.classId==CLASS_HUNTER && s->guards.size()<Sectors) s->guards.push_back(id);
            }
        }
        // Fill missing hunter sectors with available warlocks.
        while (s->guards.size()<Sectors && !guardWarlocks.empty())
        {
            s->guards.push_back(guardWarlocks.front());
            guardWarlocks.erase(guardWarlocks.begin());
        }
        // In a three-tank raid leave the collector and one pickup tank
        // on elites. Prefer the non-main bear for the stair run.
        if (s->collector && s->tanks.size()>=3)
            for (auto const& r:roster)
                if (r.member.tank && !r.human && r.member.guid!=s->collector
                    && r.member.guid!=main && r.member.classId==CLASS_DRUID)
                {
                    s->coreTank=r.member.guid;
                    break;
                }
        // Identify the intercept tank independently of elite ownership.
        // The stair runner never takes this slot.
        for (auto const& r:roster)
            if (r.member.tank && r.member.guid!=s->collector && r.member.guid!=s->coreTank)
            {
                s->interceptTank=r.member.guid;
                if (r.member.classId==CLASS_DRUID) break;
            }
        if (s->coreTank) s->runners.push_back(s->coreTank);
        else s->runners=s->melee;
        // Only permute P3 seats. Keep the original tank-healing assignments
        // and put same-party paladins and shamans within a totem's reach.
        for (size_t i=0;i+1<healerSeats.size();++i)
        {
            auto const* first=healerSeats[i];
            auto const cls=first->member.classId;
            if (cls!=CLASS_PALADIN && cls!=CLASS_SHAMAN) continue;
            auto const partner=cls==CLASS_PALADIN ? CLASS_SHAMAN : CLASS_PALADIN;
            auto const match=std::find_if(healerSeats.begin()+i+1,healerSeats.end(),[&](auto const* other) {
                return other->subgroup==first->subgroup && other->member.classId==partner;
            });
            if (match==healerSeats.end()) continue;
            std::iter_swap(healerSeats.begin()+i+1,match);
            ++i;
        }
        // Interleave healers throughout the firing line. P1/P2 keep their own posts.
        size_t const seats=s->healers.size()+s->ranged.size();
        size_t h=0, r=0;
        for (size_t i=0;i<seats;++i)
        {
            bool const support=h<s->healers.size() && i==h*seats/s->healers.size();
            unsigned const id=support ? healerSeats[h++]->member.guid : s->ranged[r++];
            s->finalAngle[id]=Tau*i/seats;
        }
        s->guards.resize(Sectors,0);
        for (size_t i=0;i<s->healers.size();++i) s->angle[s->healers[i]]=Tau*i/s->healers.size();
        for (size_t i=0;i<s->ranged.size();++i)
            s->angle[s->ranged[i]]=Tau*(i+.5f)/s->ranged.size();
        return s;
    }

    namespace
    {
        std::shared_ptr<State> Active(Player* bot)
        {
            if (!bot || bot->GetMapId()!=MapId || !bot->GetGroup()) return {};
            auto s=encountergroup::VashjState(bot);
            Creature* lady=s ? s->Get(bot,s->boss) : nullptr;
            if (!lady || !lady->IsAlive() || !lady->IsInCombat() || lady->GetCombatManager().IsInEvadeMode()) return {};
            s->Refresh(bot,lady);
            return s;
        }

        bool Chosen(State const& s,unsigned id)
        {
            return id && (id==s.taintedHunter || id==s.taintedSupport);
        }

        // Keep the outer guard lanes separate from the central elite stack.
        // Balance the gaps without losing the outer stair lanes behind the walls.
        constexpr float GuardDegrees[Sectors]={336.f,70.f,179.f,257.f};

        using LanePoint = pullback::Point;

        LanePoint XY(Unit const* unit)
        {
            return {unit->GetPositionX(),unit->GetPositionY(),0.f};
        }

        // Use the same visible two-pulse lead as Blizzard. Never project
        // past a victim or invent a turn when the strider stops.
        float ChaseLead(Creature* c,Unit* victim)
        {
            if (!victim || !victim->IsAlive() || c->IsStopped()) return 0.f;
            return std::min(2.f*c->GetSpeed(MOVE_RUN),
                c->GetDistance2d(victim->GetPositionX(),victim->GetPositionY()));
        }

        constexpr float StriderClearance=18.f;

        // Fear immunity never protects against a melee swing or a new chase.
        float StriderSpace(Player* bot,Creature* c)
        {
            if (c->GetVictim()!=bot && bot->IsImmuneToSpell(sSpellTemplate.LookupEntry<SpellEntry>(Panic),
                    false,EFFECT_MASK_ALL,c))
                return c->GetCombinedCombatReach(bot)+MELEE_LEEWAY;
            return StriderClearance;
        }

        float ChaseRoom(Creature* c,LanePoint const& p)
        {
            Unit* victim=c->GetVictim();
            LanePoint const start=XY(c);
            float const lead=std::min(16.f,ChaseLead(c,victim));
            if (lead<=0.f) return std::hypot(start.x-p.x,start.y-p.y);
            float const a=c->GetAngle(victim);
            return pullback::SegmentDistance(p,start,{start.x+lead*std::cos(a),start.y+lead*std::sin(a),0.f});
        }

        // Keep the tank and pursuit healers. A quadrant healer also covers
        // a stair runner beyond healing range when its hunter is on post.
        Player* FieldPatient(Player* bot,State const& s)
        {
            if (s.phase!=2) return nullptr;
            for (size_t i=0;i<Sectors && i+3<s.healers.size();++i)
                if (s.healers[i+3]==bot->GetGUIDLow())
                {
                    Player* guard=Member(bot,s.guards[i]);
                    if (guard && (Chosen(s,guard->GetGUIDLow()) || guard->GetHealth()<guard->GetMaxHealth()))
                        return guard;
                    for (unsigned runner:s.runners)
                        if (Player* p=Member(bot,runner); p && (!s.melee.empty() || runner==s.looter) && Sector(p)==i && p->GetDistance2d(X,Y)>GuardRadius)
                        {
                            // A stair runner may be behind the lip. Do not
                            // abandon a wounded guard already in healing LOS.
                            if (guard && guard->GetHealth()<guard->GetMaxHealth()
                                && bot->IsWithinDistInMap(guard,35.f) && bot->IsWithinLOSInMap(guard)
                                && (guard->GetHealthPercent()<=p->GetHealthPercent()
                                    || !bot->IsWithinDistInMap(p,35.f) || !bot->IsWithinLOSInMap(p)))
                                return guard;
                            return p;
                        }
                    if (guard && guard->GetDistance2d(X,Y)>52.f) return guard;
                }
            return nullptr;
        }

        bool ClearRelay(Player* receiver,State const& s,Point const& post);
        bool CrossesElite(Player* bot,State const& s,Point const& p);

        bool HunterBelowLip(Player* bot)
        {
            return bot->getClass()==CLASS_HUNTER && bot->GetDistance2d(X,Y,DIST_CALC_NONE)>StairLip*StairLip;
        }

        bool FieldPost(Player* bot,State const& s,Player* hunter,Point& post)
        {
            // The platform lip breaks healing LOS to the lower steps. Start
            // towards the visible tainted spawn before the first poison tick.
            Unit* aim=hunter;
            bool const cover=s.ChaseHealer(bot->GetGUIDLow());
            bool const chasing=!cover && Chosen(s,hunter->GetGUIDLow());
            if (chasing)
                if (auto* mob=s.Get(bot,s.tainted);mob && mob->IsAlive()) aim=mob;
            float const a=std::atan2(aim->GetPositionY()-Y,aim->GetPositionX()-X);
            // For a stationary wounded guard, close only the missing range.
            // Stay on the inner side of the chase whenever LOS permits.
            if (!chasing && (cover || PlayerbotAI::IsTank(hunter)
                || (s.Guard(hunter->GetGUIDLow()) && hunter->GetHealth()<hunter->GetMaxHealth())))
            {
                if (bot->IsWithinDistInMap(hunter,35.f) && bot->IsWithinLOSInMap(hunter))
                {
                    post={bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                    return true;
                }
                float const r=hunter->GetDistance2d(X,Y);
                for (float gap:{32.f,26.f,20.f})
                {
                    Point p=Ring(a,std::clamp(r-gap,RaidRadius,StairLip));
                    if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || !hunter->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight())) continue;
                    if (ClearRelay(bot,s,p) && !CrossesElite(bot,s,p)) { post=p; return true; }
                }
                return false;
            }
            post=Ring(a,chasing ? 58.f : GuardRadius);
            if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,post.x,post.y,post.z)) return false;
            for (auto const& k:s.kites)
            {
                Creature* c=s.Get(bot,k.strider);
                if (!c || !c->IsAlive() || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                LanePoint const end{post.x,post.y,0.f};
                float const space=StriderSpace(bot,c);
                if (ChaseRoom(c,end)<space || pullback::SegmentDistance(XY(c),XY(bot),end)<space)
                    return false;
            }
            return true;
        }

        Point RaidPost(Player* bot,State const& s,unsigned id)
        {
            Point field{};
            if (Player* hunter=FieldPatient(bot,s); hunter && FieldPost(bot,s,hunter,field)) return field;
            if (s.phase==2 && !s.healers.empty() && (id==s.healers.front() || (s.healers.size()>1 && id==s.healers[1])))
            {
                Player* patient=nullptr;
                bool dedicated=false;
                if (HealDuty(bot,patient,dedicated) && patient && patient->IsAlive()
                    && FieldPost(bot,s,patient,field)) return field;
            }
            // Keep healing the chase from this side until range or LOS is lost.
            if (s.ChaseHealer(id))
                if (Player* runner=Kiter(bot); runner && runner!=bot && FieldPost(bot,s,runner,field))
                    return field;
            // The four guard posts are out of healing range from centre.
            // Keep the first three healers on tanks and kite coverage. The
            // next four can cover their matching guard even on a sidestep.
            for (size_t i=0;i<Sectors && i+3<s.healers.size();++i)
                if (s.healers[i+3]==id && s.guards[i])
                {
                    float const a=Tau*GuardDegrees[i]/360.f;
                    // Leave the chase its full 14 yd corridor even while
                    // casting. FieldPost still follows hunters down the stairs.
                    Point const home=Ring(a,11.f);
                    for (auto const& k:s.kites)
                        if (auto* c=s.Get(bot,k.strider); c && c->IsAlive()
                            && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                            && ChaseRoom(c,{home.x,home.y,0.f})<StriderSpace(bot,c))
                            return {bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                    return home;
                }
            // The two interceptors cover opposite sides of the platform.
            if (s.Inner(id))
            {
                auto const slot=std::find(s.inner.begin(),s.inner.end(),id);
                return Ring(slot==s.inner.begin() ? -Tau/4.f : Tau/4.f,22.f);
            }
            // No common rally point. GiveWay chooses a local escape,
            // and unassigned healers stay where they can heal.
            return {bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
        }

        bool HasFieldDuty(Player* p,State const& s)
        {
            unsigned const id=p->GetGUIDLow();
            if (PlayerbotAI::IsTank(p))
            {
                if (id!=s.collector) return true;
                // Do not abandon a loose elite to dodge a bolt.
                for (auto const& pickup:s.pickups)
                    if (pickup.second==id)
                        if (auto* c=s.Get(p,pickup.first); c && c->IsAlive()
                            && (c->GetVictim()!=p || c->HasAura(31790))) return true;
            }
            if (p->isRealPlayer() || id==s.looter || id==s.relay
                || p->GetItemByEntry(Core) || p->HasAura(StaticCharge) || s.ChaseHealer(id) || FieldPatient(p,s)
                || std::find(s.guards.begin(),s.guards.end(),id)!=s.guards.end()
                || (!s.kites.empty() && (id==s.slowMage))) return true;
            if (Chosen(s,id))
                if (Creature* mob=s.Get(p,s.tainted);mob && mob->IsAlive()) return true;
            return false;
        }

        // Learned cleaves protect standing positions, but are intentionally
        // absent from global path obstacles. Check short central firing moves
        // against the live fronts without blocking a move out of a cleave.
        // Cover only the upcoming leg of a moving elite. The tank receiving
        // it must still be able to close, and a stationary flank stays open.
        bool EliteLane(Player* bot,State const& s,Creature* elite,float x,float y)
        {
            Unit* victim=elite->GetVictim();
            if (victim==bot) return false;
            auto const it=s.pickups.find(elite->GetObjectGuid());
            if (it!=s.pickups.end() && it->second==bot->GetGUIDLow()) return false;
            float const lead=ChaseLead(elite,victim);
            if (lead<=0.f) return false;
            LanePoint const from=XY(elite);
            float const angle=elite->GetAngle(victim);
            float const dx=std::cos(angle),dy=std::sin(angle);
            if ((x-from.x)*dx+(y-from.y)*dy<=0.f) return false;
            return pullback::SegmentDistance({x,y,0.f},from,{from.x+lead*dx,from.y+lead*dy,0.f})
                <bot->GetCombinedCombatReach(elite,true)+1.f;
        }

        bool EliteUnsafe(Player* bot,State const& s,Creature* elite,float x,float y)
        {
            return partypos::MeleeFrontUnsafe(bot,elite,x,y) || EliteLane(bot,s,elite,x,y);
        }

        bool CrossesElite(Player* bot,State const& s,Point const& p)
        {
            float const x=bot->GetPositionX(),y=bot->GetPositionY();
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || c->GetEntry()!=Elite || !c->IsAlive() || !c->GetVictim()
                    || (s.phase==2 && c->GetVictim()==bot && PlayerbotAI::IsTank(bot))
                    || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                if (EliteUnsafe(bot,s,c,p.x,p.y)) return true;
                if (EliteUnsafe(bot,s,c,x,y)) continue;
                for (float f:{.25f,.5f,.75f})
                    if (EliteUnsafe(bot,s,c,x+(p.x-x)*f,y+(p.y-y)*f)) return true;
            }
            return false;
        }

        bool LightningPost(Player* bot,Creature* boss,State& s,Point& post)
        {
            // This is a normal visible cast, not the tracked channel used by
            // TrackedConeChannel. Reuse its cone geometry and exit candidates.
            Spell* cast=boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast || cast->m_spellInfo->Id!=ForkedLightning)
            {
                if (s.lightningTarget)
                {
                    s.lightningTarget=0;
                    s.lightningPosts.clear();
                }
                return false;
            }
            Player* marked=Member(bot,cast->m_targets.getUnitTargetGuid().GetCounter());
            if (!marked || !boss->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) return false;
            encounterstrategy::Rule rule;
            rule.damageSpell=ForkedLightning;
            rule.radiusEffect=1;
            float const cone=partypos::TrackedConeAngle(rule);
            float const radius=partypos::TrackedConeRadius(boss,rule);
            auto tankExit=[&](Player* tank,Point const& goal) {
                if (!ClearRelay(tank,s,goal) || CrossesElite(tank,s,goal)) return false;
                Player* carrier=Member(tank,s.carrier);
                return !carrier || !carrier->GetItemByEntry(Core) || carrier->GetDistance2d(goal.x,goal.y)>=14.f;
            };
            if (s.lightningTarget!=marked->GetGUIDLow())
            {
                s.lightningTarget=marked->GetGUIDLow();
                s.lightningPosts.clear();
                s.raidDodges=HasFieldDuty(marked,s) || !marked->GetPlayerbotAI() || !marked->GetPlayerbotAI()->CanMove();
                if (!s.raidDodges)
                {
                    // The bolt follows its target through the cast. Turn it
                    // away from the raid once, without sweeping back mid-cast.
                    std::pair<unsigned,float> best{~0u,0.f};
                    for (float a:{Tau*.25f,-Tau*.25f})
                    {
                        Point const side=Ring(a,PlayerbotAI::IsTank(marked) ? 6.f : RaidRadius);
                        if (s.lightningTarget==s.collector && !tankExit(marked,side)) continue;
                        unsigned hits=CrossesElite(marked,s,side) ? 26u : 0u;
                        for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
                        {
                            Player* other=ref->getSource();
                            if (!other || other==marked || !other->IsAlive() || !other->IsInWorld()
                                || other->IsGameMaster() || !bot->IsInMap(other)) continue;
                            if (quagmirran::AngleDifference(boss->GetAngle(other),a)<=cone*.5f+.08f) ++hits;
                        }
                        auto score=std::make_pair(hits,marked->GetDistance2d(side.x,side.y));
                        if (score<best) {best=score;s.lightningPosts[s.lightningTarget]=side;}
                    }
                    if (s.lightningPosts.empty()) s.raidDodges=true;
                }
                sLog.outString("[VASHJ] lightning=%s move=%s",marked->GetName(),s.raidDodges?"raid":"target");
            }
            // A core handoff or a new pickup can start during the two-second cast.
            if (!s.raidDodges && HasFieldDuty(marked,s))
            {
                s.raidDodges=true;
                s.lightningPosts.clear();
            }
            unsigned const id=bot->GetGUIDLow();
            auto it=s.lightningPosts.find(id);
            bool const collector=id==s.collector;
            if (!s.raidDodges && (!collector || bot==marked))
            {
                if (it==s.lightningPosts.end() || (collector && !tankExit(bot,it->second))) return false;
                post=it->second;
                return true;
            }
            if (bot==marked || HasFieldDuty(bot,s)) return false;
            float const x=boss->GetPositionX(),y=boss->GetPositionY();
            float const facing=boss->GetOrientation(),bearing=boss->GetAngle(marked);
            auto unsafe=[&](float px,float py) {
                return quagmirran::Unsafe(px-x,py-y,0.f,radius,bot->GetCombatReach(),facing,bearing,cone,false);
            };
            if (it!=s.lightningPosts.end() && !unsafe(it->second.x,it->second.y)
                && (!collector || tankExit(bot,it->second)))
            {
                post=it->second;
                return true;
            }
            if (!unsafe(bot->GetPositionX(),bot->GetPositionY())) return false;
            for (auto const& exit:quagmirran::SprayExits(bot->GetPositionX()-x,bot->GetPositionY()-y,
                facing,bearing,cone,radius,false,collector,collector ? 6.f : RaidRadius,14.f))
            {
                post={x+exit.x,y+exit.y,Z};
                if (!partypos::TerrainOK(bot->GetMap(),bot->GetPositionZ()+2.f,post.x,post.y,post.z)) continue;
                if (collector ? !tankExit(bot,post) : CrossesElite(bot,s,post)) continue;
                s.lightningPosts[id]=post;
                return true;
            }
            return false;
        }

        Point GuardHome(Player* bot,size_t slot)
        {
            // Firing positions on the upper lip for the four connected stair groups.
            constexpr float radii[]={58.f,56.f,56.f,56.f};
            Point home=Ring(GuardDegrees[slot]*Tau/360.f,radii[slot]);
            if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,home.x,home.y,home.z))
                home=Ring(Tau*GuardDegrees[slot]/360.f,58.f);
            return home;
        }

        Point GuardPost(Player* bot,State const& s,size_t slot,bool& sidestep)
        {
            Point const home=GuardHome(bot,slot);
            float const a=Tau*GuardDegrees[slot]/360.f;
            float const step=25.f*Tau/360.f;
            float const outside=StairLip;
            Point const left=Ring(a-step,outside);
            Point const right=Ring(a+step,outside);
            float leftRoom=24.f*24.f,rightRoom=24.f*24.f;
            sidestep=false;
            for (auto const& duty:s.kites)
            {
                Creature* c=s.Get(bot,duty.strider);
                if (!c || !c->IsAlive() || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                float const space=StriderSpace(bot,c);
                if (space<StriderClearance && ChaseRoom(c,{home.x,home.y,0.f})>=space) continue;
                if (ChaseRoom(c,{home.x,home.y,0.f})>=StriderClearance
                    && (c->GetDistance2d(X,Y,DIST_CALC_NONE)<=GuardLaneRadius*GuardLaneRadius
                        || c->GetDistance2d(home.x,home.y,DIST_CALC_NONE)>=24.f*24.f)) continue;
                sidestep=true;
                auto clearance=[&](Point const& p)
                {
                    float const lane=ChaseRoom(c,{p.x,p.y,0.f});
                    return std::min(lane*lane,c->GetDistance2d(p.x,p.y,DIST_CALC_NONE));
                };
                leftRoom=std::min(leftRoom,clearance(left));
                rightRoom=std::min(rightRoom,clearance(right));
            }
            if (!sidestep) return home;
            // GiveWay already checked the live lane. A safe local firing
            // position needs no second move to a distant alternate post.
            if (partypos::ReachedPoint2d(bot,home.x,home.y,HunterPostRadius))
                return {bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
            // Stay on the near side when either post is clear. Chasing
            // a slightly better endpoint can cross the entire fear lane.
            if (leftRoom==rightRoom || std::min(leftRoom,rightRoom)>=StriderClearance*StriderClearance)
                return bot->GetDistance2d(left.x,left.y)<bot->GetDistance2d(right.x,right.y) ? left : right;
            return leftRoom>rightRoom ? left : right;
        }

        // Split the deck. Below the lip the hunters own the stairs.
        Creature* DeckWater(Player* bot,State const& s,size_t side)
        {
            Creature* pick=nullptr;
            float best=0.f;
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Enchanted || !bot->CanAttack(c)
                    || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                    || !InsideDeck(StairLip,c->GetPositionX(),c->GetPositionY())) continue;
                if (s.melee.size()>1 && Sector(c)/2!=side) continue;
                float const distance=bot->GetDistance(c)+(c->GetDistance2d(X,Y)>PlatformRadius ? 2.f*StairLip : 0.f);
                if (!pick || distance<best) { pick=c; best=distance; }
            }
            return pick;
        }

        // Emergency shots do not change assignments. Anyone in reach can
        // help, but never send a spare down the stairs or break a handoff.
        Creature* AssistWater(Player* bot,State const& s,bool melee,bool instantOnly=false)
        {
            unsigned const id=bot->GetGUIDLow();
            bool const pickup=s.phase==2 && melee && !instantOnly && id==s.coreTank && s.carrier && s.carrier!=id;
            if ((PlayerbotAI::IsTank(bot) && !pickup) || PlayerbotAI::IsHeal(bot) || bot->HasAura(Panic)
                || bot->HasAura(StaticCharge) || bot->HasAura(34477) || bot->GetItemByEntry(Core)) return nullptr;
            if (s.phase==2 && ((!pickup && instantOnly==(s.Guard(id) || s.Inner(id))) || id==s.relay || id==s.looter || Chosen(s,id)
                || (!s.kites.empty() && s.SnowDuty(id)))) return nullptr;

            bool const hunter=bot->getClass()==CLASS_HUNTER;
            Creature* pick=nullptr;
            float best=PlatformRadius;
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || !IsElemental(c)) continue;
                bool const poison=c->GetEntry()==Tainted;
                if (melee && !pickup && !InsideDeck(StairLip,c->GetPositionX(),c->GetPositionY())) continue;
                if (poison && instantOnly) continue;
                float const r=c->GetDistance2d(X,Y);
                if (!poison && r>best) continue;
                if (melee ? !bot->CanReachWithMeleeAttack(c)
                    : !bot->IsWithinDistInMap(c,hunter ? 35.f : 30.f)
                        || (hunter && bot->IsWithinDistInMap(c,5.f))) continue;
                if (!bot->CanAttack(c) || !bot->IsWithinLOSInMap(c)) continue;
                if (poison) return c;
                pick=c;
                best=r;
            }
            return pick;
        }

        float WaterRange(Player* bot)
        {
            auto* ai=bot->GetPlayerbotAI();
            switch (bot->getClass())
            {
                case CLASS_HUNTER: return partypos::RangedRotationRange(bot,35.f);
                case CLASS_PRIEST: return partypos::MaxSpellRange(ai,{"shadow word: death","mind blast"},30.f);
                case CLASS_MAGE: return partypos::MaxSpellRange(ai,{"fire blast","ice lance"},30.f);
                default: return partypos::RangedRotationRange(bot,30.f);
            }
        }

        // Guards own their quadrant. Interceptors can shoot any water in reach.
        Creature* WaterInReach(Player* bot,State const& s,bool melee)
        {
            if (melee) return nullptr;
            unsigned const id=bot->GetGUIDLow();
            bool const inner=s.Inner(id);
            auto const post=std::find(s.guards.begin(),s.guards.end(),id);
            if ((!inner && post==s.guards.end()) || !s.Available(bot,post!=s.guards.end())) return nullptr;
            float const range=WaterRange(bot);
            Creature* pick=nullptr;
            float best=0.f;
            for (ObjectGuid guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Enchanted) continue;
                size_t const slot=Sector(c);
                unsigned const owner=s.guards[slot];
                // A guard chasing poison may be the only caster beside
                // another stair. Cover it if its owner has no firing line.
                if (!inner && owner!=id)
                {
                    Player* p=Member(bot,owner);
                    if (s.Available(p) && !Chosen(s,owner) && p->IsWithinDistInMap(c,WaterRange(p))
                        && p->CanAttack(c) && p->IsWithinLOSInMap(c)) continue;
                }
                float const r=c->GetDistance2d(X,Y);
                if (!bot->IsWithinDistInMap(c,range) || (bot->getClass()==CLASS_HUNTER && bot->IsWithinDistInMap(c,5.f))
                    || !bot->CanAttack(c) || !bot->IsWithinLOSInMap(c)) continue;
                // Both interceptors finish the most advanced reachable water.
                if (pick && r>=best) continue;
                best=r;
                pick=c;
            }
            return pick;
        }
    }

    static bool HeldByTank(Player* bot, State const& s, Unit* enemy);

    resources::Window ManaWindow(Player* bot, Unit* target, resources::Actor const& actor)
    {
        using dpsfsm::Spec;
        using resources::Role;
        using resources::Window;
        // Read the existing assignment. No roster refresh or spatial search here.
        if (!target) return Window::Ordinary;
        if (target->GetEntry() == Tainted || target->GetEntry() == Strider) return Window::Urgent;
        if (target->GetEntry() != Boss && target->GetEntry() != Enchanted) return Window::Ordinary;
        auto state = encountergroup::VashjState(bot);
        if (!state) return Window::Ordinary;
        if (target->GetEntry() == Boss && target->GetObjectGuid() == state->boss)
        {
            // Spare tank swings restore mana between swaps. Resume threat generation on pickup.
            if (state->phase != 2 && actor.Matches(Role::Tank, CLASS_PALADIN)
                && target->GetVictim() != bot && bot->getAttackers().empty() && HeldByTank(bot,*state,target))
                return Window::Conserve;
            return state->phase == 1 && actor.Matches(Role::Damage) ? Window::Conserve : Window::Ordinary;
        }

        if (target->GetEntry() != Enchanted) return Window::Ordinary;
        if (state->phase != 2 || target->GetDistance2d(X, Y) <= PlatformRadius) return Window::Urgent;

        // Only the posted hunter/mage economizes. A substitute intercepting a
        // leak, a core runner cannot inherit a guard's restrictions.
        unsigned const id = bot->GetGUIDLow();
        if (state->Guard(id) && state->Available(bot, true)
            && (actor.Matches(Role::Damage, CLASS_HUNTER, {Spec::BeastMastery, Spec::Marksmanship, Spec::Survival})
                || actor.Matches(Role::Damage, CLASS_MAGE, {Spec::Arcane, Spec::Fire, Spec::Frost})))
            return Window::Conserve;
        return Window::Urgent;
    }

    // PersistentAreaAura uses combat reach. Keep selection, escape and the
    // public ground-hazard radius consistent, including large player models.
    static void AppendSporePools(Player* bot,State const& state,std::vector<hazard::Hazard>& out)
    {
        for (ObjectGuid guid:state.nearby)
        {
            Creature* trigger=state.Get(bot,guid);
            if (!trigger || trigger->GetEntry()!=Spores) continue;
            DynamicObject* field=trigger->GetDynObject(ToxicSpores);
            if (!field || !field->IsInWorld() || !field->GetDuration() || field->GetRadius()<=0.f) continue;
            if (std::any_of(out.begin(),out.end(),[&](hazard::Hazard const& z)
                { return z.source==field->GetObjectGuid(); })) continue;
            hazard::Hazard zone;
            zone.kind=hazard::HazardKind::GroundAoe;
            zone.source=field->GetObjectGuid();
            zone.spell=ToxicSpores;
            zone.x=field->GetPositionX();
            zone.y=field->GetPositionY();
            zone.z=field->GetPositionZ();
            zone.radius=field->GetRadius()+bot->GetCombinedCombatReach(field,false);
            out.push_back(zone);
        }
    }

    void AppendRouteObstacles(Player* bot, std::vector<hazard::Hazard>& out)
    {
        // Use the encounter snapshot without refreshing assignments from a route query.
        // Register active pools even before the first party member steps inside.
        auto s=encountergroup::VashjState(bot);
        if (!s) return;
        // Entangle influences the resting position, never route admission.
        if (s->phase==3) AppendSporePools(bot,*s,out);
        else if (s->phase!=2) return;
        for (auto const& k:s->kites)
        {
            Creature* c=s->Get(bot,k.strider);
            if (!c || !c->IsAlive() || !c->IsInCombat()
                || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
            hazard::Hazard zone;
            zone.kind=hazard::HazardKind::SelfAuraAoe;
            zone.source=c->GetObjectGuid();
            zone.spell=PanicPeriodic;
            zone.x=c->GetPositionX();
            zone.y=c->GetPositionY();
            zone.z=c->GetPositionZ();
            zone.radius=std::min(11.f,StriderSpace(bot,c)); // Panic or melee, before the shared route margin
            out.push_back(zone);
        }
    }

    static bool HeldByTank(Player* bot, State const& s, Unit* enemy)
    {
        Unit* victim=enemy->GetVictim();
        return victim && (s.phase!=3 || (victim->IsAlive() && !victim->HasCharmer()))
            && std::any_of(s.tanks.begin(),s.tanks.end(),[&](unsigned id) { return Member(bot,id)==victim; });
    }

    bool MaintainFocusDots(Player* bot, Unit* focus, Unit* other)
    {
        if (!focus || (focus->GetEntry()!=Boss && !FreeStriderDamage(bot,focus))) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s) return false;
        if (focus->GetEntry()==Boss)
        {
            if (s->phase!=3 || focus->GetObjectGuid()!=s->boss || bot->HasAura(StaticCharge)) return false;
        }
        else if (!s->Available(bot) || Chosen(*s,bot->GetGUIDLow())) return false;
        if (!other) return true;
        // Keep one secondary elite per caster. Never start a chain of
        // secondary DoTs before landing damage on the primary.
        if (focus->getThreatManager().getThreat(bot)<=0.f) return false;
        for (auto guid:s->nearby)
            if (auto* add=s->Get(bot,guid); add && add!=other && add->GetEntry()==Elite && add->IsAlive())
                for (auto* aura:add->GetAurasByType(SPELL_AURA_PERIODIC_DAMAGE))
                    if (aura->GetCasterGuid()==bot->GetObjectGuid()) return false;
        return other->GetEntry()==Elite && HeldByTank(bot,*s,other);
    }

    bool HealDuringPickup(Player* bot, Unit* enemy)
    {
        if (!bot || !enemy || (enemy->GetEntry()!=Elite && enemy->GetEntry()!=Strider)) return false;
        auto s=encountergroup::VashjState(bot);
        return s && s->phase==2;
    }

    bool SnowCaster(Player* bot,Unit* target)
    {
        if (!bot || bot->getClass()!=CLASS_MAGE || !target || target->GetEntry()!=Strider) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s || s->phase<2) return false;
        unsigned const id=bot->GetGUIDLow();
        return id==s->slowMage || id==s->reliefMage;
    }

    bool GuardingTainted(Player* bot,Unit const* target)
    {
        if (!bot || bot->getClass()!=CLASS_HUNTER || !bot->HasSpell(34692)
            || !target || target->GetEntry()!=Tainted || !target->IsAlive()) return false;
        auto s=encountergroup::VashjState(bot);
        return s && s->phase==2 && s->taintedHunter==bot->GetGUIDLow()
            && s->tainted==target->GetObjectGuid();
    }

    bool FreeStriderDamage(Player* bot,Unit* target)
    {
        // Normal damage, secondary DoTs and burst share the live slow.
        // No threat lead or fixed runner is required.
        if (!bot || !target || target->GetEntry()!=Strider || !target->IsAlive()
            || !target->IsInCombat()) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s || s->phase<2) return false;
        return s->OnDeck(target) && target->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED);
    }

    bool IsElemental(Unit const* target)
    {
        return target && target->GetMapId()==MapId && (target->GetEntry()==Enchanted || target->GetEntry()==Tainted);
    }

    namespace
    {
        bool OuterWater(State const& s,unsigned id,Unit const* water)
        {
            return water && water->GetEntry()==Enchanted && water->IsAlive()
                && water->GetDistance2d(X,Y)>GuardRadius && water->GetHealthPercent()>40.f
                && s.guards[Sector(water)]==id;
        }
    }

    bool GuardCorruption(Player* bot,Unit const* water)
    {
        if (!bot || bot->getClass()!=CLASS_WARLOCK || bot->isRealPlayer() || !water
            || water->GetMapId()!=MapId || !bot->IsInMap(water)) return false;
        auto s=encountergroup::VashjState(bot);
        unsigned const id=bot->GetGUIDLow();
        return s && s->phase==2 && OuterWater(*s,id,water) && s->Available(bot) && !Chosen(*s,id);
    }

    static bool SnowAssignment(Player* bot,Unit const* enemy)
    {
        if (!bot || !enemy || bot->GetMapId()!=MapId || bot->getClass()!=CLASS_MAGE
            || !bot->IsAlive() || bot->isRealPlayer() || !bot->GetGroup()
            || enemy->GetEntry()!=Strider || !enemy->IsAlive() || !enemy->IsInCombat()
            || !bot->IsInMap(enemy) || !encountercombat::HasImprovedBlizzard(bot)) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s || s->phase<2 || !s->SnowDuty(bot->GetGUIDLow()) || s->kites.empty()) return false;
        Creature* walker=s->Get(bot,s->Assignment(bot->GetGUIDLow())->strider);
        return walker && walker==enemy && !walker->GetCombatManager().IsInEvadeMode()
            && bot->CanAttack(walker) && !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(walker));
    }

    bool AssignedBlizzardSlow(Player* bot,Unit const* enemy)
    {
        if (!SnowAssignment(bot,enemy)) return false;
        auto s=encountergroup::VashjState(bot);
        return s && s->OnDeck(enemy);
    }

    // Estimate the next two pulses only from an observed, moving chase.
    // Never project past the victim or treat a stopped add as incoming.
    static bool SnowLead(Player* mage,Creature* walker,Point& p)
    {
        Unit* victim=walker->GetVictim();
        if (!victim || !victim->IsAlive() || walker->IsStopped()
            || !walker->IsVisibleForOrDetect(mage,mage->GetCamera().GetBody(),true)) return false;
        float const a=walker->GetAngle(victim);
        // Once in reach, cover the current position as well as the next pulse.
        // A long projection misses a strider that switches victims mid-cast.
        float const cap=mage->GetDistance(walker,true,DIST_CALC_NONE)<=37.f*37.f ? 6.f : 16.f;
        float const lead=std::min(cap,ChaseLead(walker,victim));
        if (lead<=0.f) return false;
        p={walker->GetPositionX()+lead*std::cos(a),walker->GetPositionY()+lead*std::sin(a),walker->GetPositionZ()};
        return partypos::TerrainOK(mage->GetMap(),p.z+2.f,p.x,p.y,p.z);
    }

    Creature* IncomingSnow(Player* mage,float x,float y,float z,float radius)
    {
        if (!mage || mage->GetMapId()!=MapId || radius<=0.f) return nullptr;
        auto s=encountergroup::VashjState(mage);
        if (!s || s->phase<2 || !s->SnowDuty(mage->GetGUIDLow())) return nullptr;
        auto* duty=s->Assignment(mage->GetGUIDLow());
        Creature* walker=duty ? s->Get(mage,duty->strider) : nullptr;
        Point p{};
        if (!AssignedBlizzardSlow(mage,walker) || !SnowLead(mage,walker,p)) return nullptr;
        float const predicted=(p.x-x)*(p.x-x)+(p.y-y)*(p.y-y)+(p.z-z)*(p.z-z);
        return predicted<=radius*radius && predicted<walker->GetDistance(x,y,z,DIST_CALC_NONE) ? walker : nullptr;
    }

    Player* Kiter(Player* bot)
    {
        auto s=Active(bot);
        if (!s || s->phase!=2) return nullptr;
        // Healing anchor only. Never assign a runner or redirect threat.
        for (auto const& k:s->kites)
            if (auto* c=s->Get(bot,k.strider); c && c->IsAlive())
                if (Unit* victim=c->GetVictim(); victim && victim->IsPlayer())
                    if (auto* player=Member(bot,victim->GetGUIDLow())) return player;
        return nullptr;
    }

    float DeckLimit(Player* bot)
    {
        if (!bot || bot->GetMapId()!=MapId || !bot->IsInCombat()) return 0.f;
        auto s=encountergroup::VashjState(bot);
        if (!s || bot->GetGUIDLow()==s->coreTank) return 0.f;
        auto* lady=s->Get(bot,s->boss);
        if (!lady || !lady->IsAlive() || !lady->IsInCombat() || lady->GetCombatManager().IsInEvadeMode()) return 0.f;
        if (bot->getClass()==CLASS_HUNTER)
        {
            bool pursued=false;
            for (auto const& k:s->kites)
                if (auto* c=s->Get(bot,k.strider); c && c->IsAlive() && c->GetVictim()==bot)
                { pursued=true; break; }
            if (!pursued) return 0.f;
        }
        // Forced movement may start outside. Permit recovery without going deeper.
        return std::max(StairLip,std::hypot(bot->GetPositionX()-X,bot->GetPositionY()-Y));
    }

    bool InsideDeck(float limit,float x,float y)
    {
        return limit<=0.f || std::hypot(x-X,y-Y)<=limit+.001f;
    }

    bool Shielded(Player* bot)
    {
        auto s=Active(bot);
        return s && s->phase==2;
    }

    bool HoldCharge(Player* bot,Unit* target)
    {
        // Save Charge for the bear's own pickup.
        if (!target || target->GetEntry()!=Elite) return false;
        auto s=Active(bot);
        if (!s || s->phase!=2 || !s->collector || bot->GetGUIDLow()==s->collector) return false;
        auto const it=s->pickups.find(target->GetObjectGuid());
        return it!=s->pickups.end() && it->second==s->collector;
    }

    bool HoldBoss(Player* bot,Unit* enemy)
    {
        if (!enemy || (enemy->GetEntry()!=Boss && enemy->GetEntry()!=Strider)) return false;
        auto s=Active(bot);
        return s && s->phase==2 && (enemy->GetEntry()==Boss || !s->OnDeck(enemy));
    }

    bool SkipHealPrediction(Player* bot,Unit* enemy)
    {
        if (!enemy || enemy->GetEntry()!=Boss) return false;
        auto s=Active(bot);
        return s && s->phase>=2 && enemy->GetObjectGuid()==s->boss;
    }

    bool HasTankDuty(Player* bot)
    {
        auto s = Active(bot);
        if (!s) return false;
        unsigned const id = bot->GetGUIDLow();
        if (bot->HasAura(StaticCharge)) return true;
        if (s->phase == 2)
        {
            if (id == s->collector || id == s->interceptTank || id == s->coreTank
                || id == s->looter || id == s->relay || id == s->carrier || bot->GetItemByEntry(Core))
                return true;
        }
        else if (s->BossTank(bot) == id) return true;

        // A pending elite pickup is a duty. Merely assisting on Vashj is not.
        for (auto const& pickup : s->pickups)
            if (pickup.second == id)
                if (auto* add = s->Get(bot, pickup.first); add && add->IsAlive() && add->GetEntry() == Elite)
                    return true;
        return false;
    }

    bool OwnsPost(Player* bot)
    {
        auto s=Active(bot);
        if (!s) return false;
        unsigned const id=bot->GetGUIDLow();
        return (s->phase!=1 && s->angle.count(id)) || (s->phase==2 && id==s->coreTank) || bot->HasAura(StaticCharge)
            || (s->phase==2 && (id==s->relay || id==s->looter || bot->GetItemByEntry(Core)));
    }

    bool HealDuty(Player* bot, Player*& tank, bool& dedicated)
    {
        auto s=Active(bot);
        if (!s) return false;
        auto it=std::find(s->healers.begin(),s->healers.end(),bot->GetGUIDLow());
        if (it==s->healers.end()) return false;
        if (s->phase==3)
        {
            unsigned const mt=s->BossTank(bot);
            auto const slot=it-s->healers.begin();
            tank=slot<2 ? Member(bot,mt) : nullptr;
            // Slot 1 stays on Vashj. Follow actual elite victims, including a human tank.
            if (slot==0 || slot==2)
            {
                Player* first=nullptr;
                Player* second=nullptr;
                for (unsigned id:s->tanks)
                    if (auto* p=Member(bot,id); id!=mt && p && !p->HasCharmer() && s->HoldingElite(bot,p))
                    {
                        if (id==s->collector) first=p;
                        else if (!second) second=p;
                        else if (!first) first=p;
                    }
                if (slot==0 && first) tank=first;
                if (slot==2) tank=second;
            }
            dedicated=tank && tank->GetHealth()<tank->GetMaxHealth();
            return true;
        }
        // The third healer can support the actual chase victim.
        if (s->ChaseHealer(*it))
        {
            tank=Kiter(bot);
            dedicated=tank && tank->GetHealth()<tank->GetMaxHealth();
            return true;
        }
        if (Player* patient=FieldPatient(bot,*s))
        {
            // A stair escort may be beyond every other healer. Do not
            // lock a critical healer onto a healthier partner.
            tank=bot->GetHealthPercent()<50.f && bot->GetHealthPercent()<patient->GetHealthPercent()
                ? bot : patient;
            dedicated=tank->GetHealth()<tank->GetMaxHealth();
            return true;
        }
        bool const main=it-s->healers.begin()<2;
        if (s->phase==2)
        {
            tank=main ? Member(bot,s->collector) : nullptr;
            dedicated=main && it==s->healers.begin() && tank && tank->GetHealth()<tank->GetMaxHealth();
            // The second healer shares the collector and raid between pulls.
            // Follow real attackers, not assignment or residual missing health.
            if (it-s->healers.begin()==1)
                if (Player* bear=Member(bot,s->interceptTank))
                    for (Unit* enemy:bear->getAttackers())
                        if (enemy && enemy->IsCreature() && enemy->IsAlive() && enemy->GetVictim()==bear)
                        {
                            tank=bear;
                            dedicated=bear->GetHealth()<bear->GetMaxHealth();
                            break;
                        }
            return true;
        }
        tank=main ? Member(bot,s->BossTank(bot)) : nullptr;
        dedicated=main && it==s->healers.begin();
        return true;
    }

    bool TankTargets(Player* bot,std::vector<Unit*>& out)
    {
        auto s=Active(bot);
        if (!s) return false;
        if (s->phase==2)
        {
            if (bot->GetGUIDLow()==s->coreTank && s->looter==s->coreTank)
                if (auto* poison=s->Get(bot,s->tainted); poison && poison->IsAlive())
                {
                    out.push_back(poison);
                    return true;
                }
            for (auto guid:s->nearby)
                if (auto* c=s->Get(bot,guid); c && c->IsAlive() && c->GetEntry()==Elite)
                    if (s->pickups[guid]==bot->GetGUIDLow()) out.push_back(c);
            if (out.empty() && bot->GetGUIDLow()==s->coreTank)
                if (auto* water=AssistWater(bot,*s,true)) out.push_back(water);
            // An empty assignment keeps an idle tank off the other tank's pack.
            return true;
        }
        unsigned const id=bot->GetGUIDLow();
        auto* boss=s->Get(bot,s->boss);
        if (id==s->BossTank(bot) && boss) out.push_back(boss);
        if (s->phase==3)
            for (auto guid:s->nearby)
                if (auto* c=s->Get(bot,guid);c && c->IsAlive() && c->GetEntry()==Elite && s->pickups[guid]==id)
                    out.push_back(c);
        // Keep the pull and assigned elites exclusive. Idle tanks can build threat after contact.
        if (out.empty() && boss && boss->IsAlive() && boss->IsInCombat() && boss->GetVictim()
            && bot->IsAlive() && bot->IsInCombat() && !bot->HasCharmer()
            && std::find(s->tanks.begin(),s->tanks.end(),id)!=s->tanks.end())
            out.push_back(boss);
        return true;
    }

    bool BurnElites(Player* bot,Unit* target)
    {
        if (!target || target->GetEntry()!=Elite) return false;
        auto s=Active(bot);
        if (!s || s->phase!=2) return false;
        // While the strider approaches, idle warlocks can seed the stack.
        // The shared area layer still admits each host and the full blast.
        if (s->HasDeckStrider()
            && (bot->getClass()!=CLASS_WARLOCK || !s->Available(bot))) return false;
        Player* tank=Member(bot,s->collector);
        if (!tank || target->GetVictim()!=tank) return false;
        for (ObjectGuid guid:s->nearby)
            if (auto* other=s->Get(bot,guid); other && other!=target && other->IsAlive()
                && other->GetEntry()==Elite && other->GetVictim()==tank && target->IsWithinDistInMap(other,8.f))
                return true;
        return false;
    }

    Unit* NearbyElite(Player* bot,Unit* focus)
    {
        if (!focus || !focus->IsAlive() || (focus->GetEntry()!=Strider && focus->GetEntry()!=Elite && focus->GetEntry()!=Boss)) return nullptr;
        auto s=Active(bot);
        if (!s || s->phase<2 || (s->phase==2 && (!s->Available(bot) || Chosen(*s,bot->GetGUIDLow())))) return nullptr;
        auto tanked=[&](Unit* enemy) { return HeldByTank(bot,*s,enemy); };
        if (focus->GetEntry()==Boss)
        {
            if (s->phase!=3 || focus->GetObjectGuid()!=s->boss || !tanked(focus)) return nullptr;
        }
        else if (focus->GetEntry()==Strider)
        {
            // Preserve the snow pair's single-cast threat forecast and the shaman's bolt.
            if (SnowCaster(bot,focus) || bot->getClass()==CLASS_SHAMAN) return nullptr;
            auto* duty=s->Assignment(bot->GetGUIDLow());
            if (!duty || duty->strider!=focus->GetObjectGuid() || !FreeStriderDamage(bot,focus)) return nullptr;
        }
        else
        {
            // A bear may still hold a second elite beside the collector.
            // Keep the ordinary same-tank pack when it is already available.
            if ((s->phase==2 && s->HasDeckStrider() && bot->getClass()!=CLASS_WARLOCK)
                || !tanked(focus) || BurnElites(bot,focus)) return nullptr;
        }
        for (auto guid:s->nearby)
            if (auto* elite=s->Get(bot,guid); elite && elite!=focus && elite->GetEntry()==Elite && elite->IsAlive()
                && tanked(elite) && focus->IsWithinDistInMap(elite,8.f)
                && elite->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) return elite;
        return nullptr;
    }

    Unit* Focus(Player* bot,bool melee)
    {
        auto s=Active(bot);
        if (!s) return nullptr;
        if (s->phase!=2)
        {
            // Water already moving when the fourth shield drops can still
            // buff Vashj. Finish it with the same guards and interceptors.
            if (s->phase==3)
            {
                // The last generator can open during a chase. Ranged finish
                // the oldest visible strider without bringing melee into Panic.
                if (!melee && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot))
                    for (auto const& k:s->kites)
                        if (auto* c=s->Get(bot,k.strider); c && c->IsAlive() && c->IsInCombat()
                            && bot->CanAttack(c) && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true))
                            return c;
                if (auto* urgent=AssistWater(bot,*s,melee)) return urgent;
                if (auto* water=WaterInReach(bot,*s,melee)) return water;
                // Rescue a loose elite first, then finish the lowest-health held one.
                Creature* lowest=nullptr;
                bool loose=false;
                for (auto guid:s->nearby)
                    if (auto* c=s->Get(bot,guid); c && c->GetEntry()==Elite && c->IsAlive()
                        && bot->CanAttack(c) && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true))
                    {
                        bool const rescue=c->GetVictim() && !HeldByTank(bot,*s,c);
                        if (!lowest || (rescue!=loose ? rescue : c->GetHealth()<lowest->GetHealth()))
                        {
                            lowest=c;
                            loose=rescue;
                        }
                    }
                if (lowest) return lowest;
                // Shoot passing bats from the current post. Do not chase a fly-by.
                if (!melee && bot->getClass()==CLASS_HUNTER && s->batWindowAt
                    && WorldTimer::getMSTimeDiff(s->batWindowAt,WorldTimer::getMSTime())<90000)
                {
                    float const range=WaterRange(bot);
                    for (auto guid:s->nearby)
                        if (auto* c=s->Get(bot,guid); c && c->GetEntry()==Sporebat && c->IsAlive()
                            && !bot->IsWithinDistInMap(c,5.f) && bot->IsWithinDistInMap(c,range)
                            && bot->CanAttack(c) && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                            && bot->IsWithinLOSInMap(c)
                            && (!lowest || c->GetHealth()<lowest->GetHealth()
                                || (c->GetHealth()==lowest->GetHealth() && c->GetGUIDLow()<lowest->GetGUIDLow())))
                            lowest=c;
                    if (lowest) return lowest;
                }
            }
            return s->Get(bot,s->boss);
        }
        auto* duty=s->Assignment(bot->GetGUIDLow());
        Creature* walker=duty ? s->Get(bot,duty->strider) : nullptr;
        if (walker && !walker->IsAlive()) walker=nullptr;
        // The normal rotation must not start another Arcane Blast between
        // two Blizzard channels. Tick still moves this mage into cast range.
        if (walker && s->SnowDuty(bot->GetGUIDLow()) && AssignedBlizzardSlow(bot,walker)) return nullptr;
        // Once the stair hunter commits, let the interceptors cover ordinary water.
        if (Chosen(*s,bot->GetGUIDLow()) || bot->GetGUIDLow()==s->looter)
            if (auto* poison=s->Get(bot,s->tainted);poison && poison->IsAlive()) return poison;
        if (auto* urgent=AssistWater(bot,*s,melee)) return urgent;
        if (melee && !PlayerbotAI::IsTank(bot))
        {
            auto const slot=std::find(s->melee.begin(),s->melee.end(),bot->GetGUIDLow());
            if (slot!=s->melee.end() && slot-s->melee.begin()<2)
                if (auto* add=DeckWater(bot,*s,size_t(slot-s->melee.begin()))) return add;
            // No water in this half: continue to the nearest elite.
        }
        // A guard can still finish a reachable platform leak in its sector.
        // Keep its assignment for the next tick and never chase a distant water.
        Creature* water=WaterInReach(bot,*s,melee);
        if (water && water->GetDistance2d(X,Y)<=PlatformRadius) return water;
        if (water) return water;
        auto const post=std::find(s->guards.begin(),s->guards.end(),bot->GetGUIDLow());
        bool const guard=post!=s->guards.end();
        bool const central=s->Inner(bot->GetGUIDLow());
        bool const slowed=FreeStriderDamage(bot,walker);
        // Main ranged close the gap instead of switching to a nearby elite.
        // Interceptors keep their posts and use their blind arc for elites.
        if (slowed && !melee && !guard && !central) return walker;
        // Do not start a fresh elite rotation during the first slow pickup.
        if (walker && duty->onDeck && walker->IsAlive() && !melee && !guard && !central
            && bot->getClass()==CLASS_WARLOCK && !slowed) return nullptr;
        if (!melee && !guard && s->Available(bot))
        {
            float const reach=partypos::RangedRotationRange(bot,30.f);
            if (slowed && bot->IsWithinDistInMap(walker,reach) && bot->IsWithinLOSInMap(walker)) return walker;
            Player* tank=Member(bot,s->collector);
            Creature* host=nullptr;
            if (tank)
                for (auto guid:s->nearby)
                    if (auto* c=s->Get(bot,guid); c && c->GetEntry()==Elite && c->IsAlive()
                        && c->GetVictim()==tank && bot->IsWithinDistInMap(c,reach) && bot->IsWithinLOSInMap(c)
                        && (!host || c->GetHealth()<host->GetHealth())) host=c;
            if (host) return host;
        }
        if (slowed && !melee && !guard) return walker;
        float best=10000.f;
        Creature* pick=nullptr;
        for (auto guid:s->nearby)
        {
            auto* c=s->Get(bot,guid);
            if (!c || !c->IsAlive()) continue;
            float d=bot->GetDistance(c);
            float score=d;
            if ((central || (walker && !slowed && !melee)) && (d>29.f || !bot->IsWithinLOSInMap(c))) continue;
            if (c->GetEntry()==Elite && melee)
            {
                if (!InsideDeck(StairLip,c->GetPositionX(),c->GetPositionY())) continue;
                score-=450.f;
            }
            else if (c->GetEntry()==Strider && !melee && guard && c==walker && slowed && d<30.f
                && !HunterBelowLip(bot))
                score-=35.f;
            else if (c->GetEntry()==Elite && (!guard || d<28.f)) score+=guard ? 60.f : -15.f;
            else continue;
            if (score<best) {best=score;pick=c;}
        }
        return pick;
    }


    namespace
    {
        GameObject* Generator(Player* bot,unsigned index)
        {
            auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
            if (!instance) return nullptr;
            GameObject* go=instance->GetSingleGameObjectFromStorage(185051+index,true);
            return go && go->IsSpawned() && !go->HasFlag(GAMEOBJECT_FLAGS,GO_FLAG_NO_INTERACT|GO_FLAG_IN_USE) ? go : nullptr;
        }

        Point Station(GameObject* go,float offset=2.6f)
        {
            float a=std::atan2(go->GetPositionY()-Y,go->GetPositionX()-X);
            return {go->GetPositionX()+offset*std::cos(a),go->GetPositionY()+offset*std::sin(a),41.5f};
        }

        // The stair lip can cut a throw even when both endpoints are in range.
        // Evaluate only on assignment, then check the actual recipient before use.
        bool RelayPoint(Map* map,Point from,Point end,Point& result,unsigned& option)
        {
            float const x=from.x, y=from.y;
            float d=std::hypot(end.x-x,end.y-y);
            float heading=std::atan2(end.y-y,end.x-x);
            unsigned index=0;
            for (float step:{37.f,32.f,27.f,22.f,17.f,12.f,7.f})
            {
                if (step==37.f ? d>step : step>=d) continue;
                for (float turn:{0.f,.32f,-.32f,.65f,-.65f,1.f,-1.f,1.25f,-1.25f})
                {
                    if (step==37.f && turn!=0.f) break;
                    if (index++<option) continue;
                    Point p{x+std::min(d,step)*std::cos(heading+turn),
                        y+std::min(d,step)*std::sin(heading+turn),Z};
                    if (std::hypot(end.x-p.x,end.y-p.y)>=d-.1f
                        || !partypos::TerrainOK(map,Z+2.f,p.x,p.y,p.z)
                        || std::hypot(std::hypot(p.x-x,p.y-y),p.z-from.z)>38.f) continue;
                    option=index;
                    result=p;
                    return true;
                }
            }
            return false;
        }

        // The core roots its recipient. A throw onto the stairs can be
        // legal even where the lip blocks every throw back towards the lamp.
        bool HasRelayExit(Player* receiver,Point at,GameObject* go)
        {
            if (std::hypot(at.x-X,at.y-Y)<=StairLip) return true;
            Map* map=receiver->GetMap();
            float const height=receiver->GetCollisionHeight();
            Point next{};
            unsigned option=0;
            while (RelayPoint(map,at,Station(go),next,option))
                if (map->IsInLineOfSight(at.x,at.y,at.z+height,next.x,next.y,next.z+height,false)) return true;
            return false;
        }

        bool CanReceiveCore(Player* player)
        {
            ItemPosCountVec dest;
            return !player->GetItemByEntry(Core) && player->CanStoreNewItem(NULL_BAG,NULL_SLOT,dest,Core,1)==EQUIP_ERR_OK;
        }

        // Throw Tainted Core uses TARGET_UNIT_FRIEND. Check the same
        // recipient and reverse spell LOS as FillUnitTargets, without
        // starting a cast or touching the item's in-use state.
        bool AcceptsThrow(Player* from,Player* to,Item* item)
        {
            auto const* info=sSpellTemplate.LookupEntry<SpellEntry>(item->GetProto()->Spells[0].SpellId);
            if (!info || !from->CanAssistSpell(to,info) || !CanReceiveCore(to)) return false;
            Spell probe(from,info,TRIGGERED_NONE);
            probe.m_targets.setUnitTarget(to);
            return probe.CheckTarget(to,EFFECT_INDEX_0,false,false);
        }

        bool LootCore(Player* bot,Creature* dead)
        {
            if (!dead->m_loot || !dead->m_loot->CanLoot(bot)) return false;
            LootItemList items;
            dead->m_loot->GetLootItemsListFor(bot,items);
            for (LootItem* item:items)
            {
                if (item->itemId!=Core) continue;
                uint8 slot=uint8(item->lootSlot);
                ObjectGuid guid=dead->GetObjectGuid();
                WorldPacket open(CMSG_LOOT,8);
                open << guid;
                bot->GetSession()->HandleLootOpcode(open);
                if (bot->GetLootGuid()!=guid) return false;
                WorldPacket store(CMSG_AUTOSTORE_LOOT_ITEM,1);
                store << slot;
                bot->GetSession()->HandleAutostoreLootItemOpcode(store);
                if (bot->GetLootGuid()==guid)
                {
                    WorldPacket release(CMSG_LOOT_RELEASE,8);
                    release << guid;
                    bot->GetSession()->HandleLootReleaseOpcode(release);
                }
                return bot->GetItemByEntry(Core)!=nullptr;
            }
            return false;
        }

        bool ClearRelay(Player* receiver,State const& s,Point const& post)
        {
            if (!InsideDeck(DeckLimit(receiver),post.x,post.y)) return false;
            // The landing can be safe on the stairs while the run from the
            // centre crosses Panic. Recheck the remaining leg as it moves.
            LanePoint const start=XY(receiver),end{post.x,post.y,0.f};
            for (auto const& k:s.kites)
            {
                Creature* c=s.Get(receiver,k.strider);
                if (!c || !c->IsAlive() || !c->IsVisibleForOrDetect(receiver,receiver->GetCamera().GetBody(),true)) continue;
                float const space=StriderSpace(receiver,c);
                if (pullback::SegmentDistance(XY(c),start,end)<space) return false;
                for (float t:{.25f,.5f,.75f,1.f})
                    if (ChaseRoom(c,{start.x+t*(end.x-start.x),start.y+t*(end.y-start.y),0.f})<space)
                        return false;
            }
            return true;
        }

        // Approach from the current side. Stay on the platform and let
        // the shared movement planner check the actual route.
        bool CloseStriderRange(Player* bot,State const& s,Unit* walker,float reach)
        {
            float const toward=walker->GetAngle(bot);
            float const inward=std::atan2(Y-walker->GetPositionY(),X-walker->GetPositionX());
            float const gap=std::max(22.f,reach-2.f);
            Point best{};
            float travel=0.f;
            bool found=false;
            LanePoint const origin=XY(walker);
            float const edge=std::min(GuardLaneRadius,std::hypot(origin.x-X,origin.y-Y));
            auto consider=[&](float angle,float radius,float limit) {
                Point p{walker->GetPositionX()+radius*std::cos(angle),walker->GetPositionY()+radius*std::sin(angle),Z};
                float const centre=std::hypot(p.x-X,p.y-Y);
                if (centre<GuardLaneRadius+2.f || centre>limit) return;
                if (pullback::SegmentDistance({X,Y,0.f},origin,{p.x,p.y,0.f})+.01f<edge) return;
                float const d=bot->GetDistance2d(p.x,p.y,DIST_CALC_NONE);
                if ((found && d>=travel) || partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)
                    || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                    || walker->GetDistance(p.x,p.y,p.z,DIST_CALC_NONE)>reach*reach
                    || !walker->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight())
                    || !ClearRelay(bot,s,p) || CrossesElite(bot,s,p)) return;
                best=p;
                travel=d;
                found=true;
            };
            // On either flank of the actual chase choose the shortest safe
            // move. Keep shooting once in range rather than tracking a post.
            if (Unit* victim=walker->GetVictim(); victim && victim!=bot)
            {
                float const axis=walker->GetAngle(victim);
                for (float side:{-1.f,1.f})
                    for (float offset:{Tau*.25f,1.05f,2.09f})
                        for (float radius:{gap,22.f})
                            consider(axis+side*offset,radius,GuardRadius-5.f);
            }
            // A ranged attacker may take aggro on the very next hit.
            // Keep the entire prospective chase outside the generators.
            for (float angle:{toward,toward+.52f,toward-.52f,inward,inward+.52f,inward-.52f,
                    inward+1.05f,inward-1.05f,inward+Tau*.25f,inward-Tau*.25f,inward+2.09f,inward-2.09f})
                consider(angle,gap,StairLip);
            if (found) return Advance(bot,best);
            // The stair is visible before it is in range. Approach from a flank
            // outside the chase, without sending the raid down to the guards.
            if (walker->GetDistance2d(X,Y)>GuardRadius)
            {
                float const a=inward+Tau*.5f;
                float const side=std::sin(std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X)-a)>=0.f ? 1.f : -1.f;
                for (float offset:{side*.55f,-side*.55f,side*.75f,-side*.75f})
                {
                    Point p=Ring(a+offset,GuardRadius-5.f);
                    if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || !ClearRelay(bot,s,p) || CrossesElite(bot,s,p)) continue;
                    if (partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)) return true;
                    if (Advance(bot,p)) return true;
                }
            }
            // While the add is still climbing, advance to the near lip.
            if (walker->GetDistance2d(X,Y)<=PlatformRadius+gap) return false;
            Point p=Ring(inward+Tau*.5f,PlatformRadius);
            return !partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)
                && partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                && ClearRelay(bot,s,p) && !CrossesElite(bot,s,p) && Advance(bot,p);
        }

        bool SafeRaidReturn(Player* bot,State const& s,Point const& home)
        {
            return bot->GetDistance2d(X,Y)<=PlatformRadius || std::hypot(home.x-X,home.y-Y)>PlatformRadius
                || ClearRelay(bot,s,home);
        }

        bool RunToCore(Player* bot,State const& s,Unit* target)
        {
            if (ClearRelay(bot,s,{target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()}))
            {
                // A runner coming from the opposite stair can otherwise
                // reach the tainted elemental only after it disappears.
                if (bot->getClass()==CLASS_ROGUE && target->IsAlive() && !bot->IsWithinDistInMap(target,PlatformRadius))
                    if (PlayerbotAI* ai=bot->GetPlayerbotAI(); ai && !ai->SkillIssuedThisTick()
                        && ai->CanCastSpell("sprint",bot,EFFECT_MASK_ALL)) ai->CastSpell("sprint",bot);
                // Long stair crossings can exceed one complete path. Use
                // the same partial progress as the guards, then close on
                // the unit itself once we are on its side of the platform.
                if (!bot->IsWithinDistInMap(target,PlatformRadius))
                    Advance(bot,{target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()});
                else
                    Approach(bot,target,1.5f);
            }
            else if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
            return true;
        }

        bool WaterShotPost(Player* bot,State const& s,size_t slot,Point& post,Unit* current);

        // Derive readiness from the current firing lane, not a stale timer.
        // An earlier water can require a move even while a later one is in range.
        bool HunterNeedsMove(Player* bot,State const& s,Point& post)
        {
            auto slot=std::find(s.guards.begin(),s.guards.end(),bot->GetGUIDLow());
            if (slot==s.guards.end() || bot->getClass()!=CLASS_HUNTER) return false;
            Point const here{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
            bool dodge=false;
            post=GuardPost(bot,s,slot-s.guards.begin(),dodge);
            if (!ClearRelay(bot,s,here) || CrossesElite(bot,s,here)) return true;
            if (dodge || !partypos::ReachedPoint2d(bot,post.x,post.y,HunterPostRadius))
                return !partypos::ReachedPoint2d(bot,post.x,post.y,1.6f);
            return WaterShotPost(bot,s,slot-s.guards.begin(),post,nullptr)
                && !partypos::ReachedPoint2d(bot,post.x,post.y,1.f);
        }

        bool Shooting(Player* bot,State const& s)
        {
            for (auto slot:{CURRENT_AUTOREPEAT_SPELL,CURRENT_GENERIC_SPELL})
                if (Spell* cast=bot->GetCurrentSpell(slot); cast && cast->m_targets.getUnitTargetGuid().IsCreature())
                    if (Creature* target=s.Get(bot,cast->m_targets.getUnitTargetGuid());
                        target && target->IsAlive() && bot->CanAttack(target)
                        && !bot->IsWithinDistInMap(target,5.f) && bot->IsWithinDistInMap(target,WaterRange(bot))
                        && bot->IsWithinLOSInMap(target)) return true;
            return false;
        }

        struct CoreRoute
        {
            GameObject* goal=nullptr;
            Player* to=nullptr;
            Point post{};
            unsigned option=0;
        };

        bool SafeRelay(Player* player,State const& s,Point const& post)
        {
            return ClearRelay(player,s,post) && !CrossesElite(player,s,post);
        }

        // A failed run to one generator must not blacklist the player at another.
        // Test real throws before sending anyone to a new post.
        CoreRoute PlanRelay(Player* bot,State& s,Item* item,GameObject* const* goals,unsigned active,
                            bool urgent,bool immediateOnly)
        {
            unsigned const id=bot->GetGUIDLow();
            std::vector<Player*> runners;
            bool failed[Sectors]{};
            float nearest=0.f,nearestFresh=0.f;
            for (unsigned j=0;j<active;++j)
            {
                GameObject* go=goals[j];
                failed[j]=std::any_of(s.blockedRelays.begin(),s.blockedRelays.end(),
                    [go](auto const& pair) { return pair.first==go->GetEntry(); });
                float const distance=bot->GetDistance2d(go->GetPositionX(),go->GetPositionY());
                if (!j || distance<nearest) nearest=distance;
                if (!failed[j] && (!nearestFresh || distance<nearestFresh)) nearestFresh=distance;
            }
            CoreRoute best{};
            unsigned rank=~0u;
            float cost=0.f;
            auto offer=[&](GameObject* go,Player* to,Point const& post,unsigned option,unsigned priority,float distance)
            {
                if (priority<rank || (priority==rank && distance<cost))
                {
                    best={go,to,post,option};
                    rank=priority;
                    cost=distance;
                }
            };
            enum Role : unsigned { SectorGuard, Melee, Pickup, Ranged, Warlock, Interceptor, RoleCount };
            auto consider=[&](unsigned who,Role duty)
            {
                Player* other=Member(bot,who);
                if (!s.Available(other) || other==bot || who==s.reliefMage || Chosen(s,who)
                    || !CanReceiveCore(other)) return;
                bool const guard=duty==SectorGuard;
                if (guard)
                {
                    Point move{};
                    if (other->IsMoving() || (other->getClass()==CLASS_HUNTER && (!s.hunterReady[who]
                        || !Shooting(other,s) || HunterNeedsMove(other,s,move)))) return;
                }
                else
                {
                    if (s.Guard(who) || other->getClass()==CLASS_HUNTER || (s.Inner(who) && WaterInReach(other,s,false))) return;
                    if (who==s.coreTank && (id==s.firstSender || !other->getAttackers().empty())) return;
                    if ((duty==Melee || duty==Pickup) && other->GetDistance2d(X,Y)>PlatformRadius) return;
                    if (s.Inner(who)) duty=Interceptor;
                    if (!immediateOnly) runners.push_back(other);
                }
                Point const at{other->GetPositionX(),other->GetPositionY(),other->GetPositionZ()};
                if (other->IsMoving() || !bot->IsWithinDistInMap(other,39.f) || !bot->IsWithinLOSInMap(other)
                    || !SafeRelay(other,s,at) || !AcceptsThrow(bot,other,item)) return;
                for (unsigned j=0;j<active;++j)
                {
                    GameObject* go=goals[j];
                    float const left=other->GetDistance2d(go->GetPositionX(),go->GetPositionY());
                    bool const finish=go->IsAtInteractDistance(other) && go->CanUseNow(other);
                    // Require progress unless the carrier must escape. After a
                    // rejection compare against the nearest untried lamp instead.
                    float const limit=failed[j] ? nearest : nearestFresh;
                    // A stationary return to the previous carrier makes no progress
                    // after a lamp switch. They may still move to a new post.
                    if (!finish && !urgent && (who==s.previousCarrier || (!guard && left>=limit))) continue;
                    if (!finish && !HasRelayExit(other,at,go)) continue;
                    unsigned const priority=finish ? 0u : 1u+duty+(failed[j] ? unsigned(RoleCount) : 0u);
                    offer(go,other,at,0,priority,left);
                }
            };
            if (id==s.firstSender && !s.previousCarrier) consider(s.guards[Sector(bot)],SectorGuard);
            for (unsigned who:s.melee) consider(who,Melee);
            if (s.coreTank) consider(s.coreTank,Pickup);
            for (unsigned who:s.ranged)
                if (Player* other=Member(bot,who)) consider(who,other->getClass()==CLASS_WARLOCK ? Warlock : Ranged);
            if (best.to || immediateOnly || runners.empty()) return best;

            Point const from{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
            // Generate a landing once per lamp, then test each runner's actual
            // approach and collision height. Try the raid side before the stairs.
            for (unsigned j=0;j<active;++j)
            {
                GameObject* go=goals[j];
                unsigned const entry=go->GetEntry();
                auto landing=[&](Point const& post,unsigned option,bool finish)
                {
                    bool found=false;
                    for (Player* other:runners)
                    {
                        auto const key=std::make_pair(entry,unsigned(other->GetGUIDLow()));
                        if ((other->GetGUIDLow()==s.previousCarrier && !finish
                                && partypos::ReachedPoint2d(other,post.x,post.y,1.f))
                            || std::find(s.blockedRelays.begin(),s.blockedRelays.end(),key)!=s.blockedRelays.end()
                            || !bot->IsWithinLOS(post.x,post.y,post.z+other->GetCollisionHeight())
                            || !SafeRelay(other,s,post) || (!finish && !HasRelayExit(other,post,go))) continue;
                        float const travel=other->GetDistance2d(post.x,post.y);
                        float const left=std::hypot(post.x-go->GetPositionX(),post.y-go->GetPositionY());
                        // A fresh route beats another run into the rejected lane.
                        unsigned const priority=(failed[j] ? 2u : 0u)+(finish ? 0u : 1u);
                        offer(go,other,post,option,priority,travel+left);
                        found=true;
                    }
                    return found;
                };
                unsigned option=entry==s.relayGoal ? s.relayOption : 0;
                Point post{};
                unsigned direct=0;
                Point const inside=Station(go,-2.6f);
                if (!option && std::hypot(inside.x-bot->GetPositionX(),inside.y-bot->GetPositionY())<=37.f
                    && RelayPoint(bot->GetMap(),from,inside,post,direct) && direct==1 && landing(post,1,true)) continue;
                // Reserve option 1 for the inner post so retrying it never
                // skips the first outer post.
                if (option) --option;
                Point const outside=Station(go);
                bool const reachable=std::hypot(outside.x-bot->GetPositionX(),outside.y-bot->GetPositionY())<=37.f;
                while (RelayPoint(bot->GetMap(),from,outside,post,option))
                    if (landing(post,option+1,reachable && option==1)) break;
            }
            return best;
        }

        bool CoreDuty(Player* bot,State& s)
        {
            unsigned const id=bot->GetGUIDLow();
            uint32 now=WorldTimer::getMSTime();
            if (bot->getClass()==CLASS_HUNTER && s.Guard(id))
            {
                Point move{};
                bool const ready=!bot->IsMoving() && !bot->HasAura(Panic) && !bot->HasAura(StaticCharge)
                    && s.returnHunter!=id
                    && (s.relay!=id || partypos::ReachedPoint2d(bot,s.relayPost.x,s.relayPost.y,1.f))
                    && Shooting(bot,s) && !HunterNeedsMove(bot,s,move);
                s.Ready(bot,ready);
            }
            if (Item* item=bot->GetItemByEntry(Core))
            {
                if (s.carrier!=id)
                {
                    Player* current=Member(bot,s.carrier);
                    if (current && current->GetItemByEntry(Core)) return true;
                    // Commit the return leg only after the pickup tank actually has the item.
                    unsigned const previous=s.carrier;
                    s.previousCarrier=(id==s.firstSender && !s.relayGoal) ? 0 : previous;
                    s.finalCarrier=s.announced=0;
                    s.carrier=id;
                    s.blockedRelays.clear();
                    s.relayOption=0;
                    s.relay=0;
                    if (id==s.coreTank && previous && previous==s.returnHunter)
                    {
                        // This is no longer the first throw. Never bounce the same
                        // core back again if this shot or route becomes unsafe.
                        s.firstSender=0;
                        Player* guard=Member(bot,previous);
                        if (s.Available(guard) && CanReceiveCore(guard)
                            && bot->GetDistance(s.returnPost.x,s.returnPost.y,s.returnPost.z)<=37.f
                            && bot->IsWithinLOS(s.returnPost.x,s.returnPost.y,s.returnPost.z+guard->GetCollisionHeight())
                            && ClearRelay(guard,s,s.returnPost) && !CrossesElite(guard,s,s.returnPost))
                        {
                            s.relay=previous;
                            s.relayPost=s.returnPost;
                            s.relayDistance=guard->GetDistance2d(s.relayPost.x,s.relayPost.y);
                            s.relayAt=now;
                            sLog.outString("[VASHJ] return-core=%s via=%s",guard->GetName(),bot->GetName());
                        }
                    }
                    s.returnHunter=0;
                    sLog.outString("[VASHJ] carrier=%s",bot->GetName());
                }
                // A rooted hunter can keep shooting while waiting for the
                // receiver. Stop Auto Shot only when the core can be used.
                bool const hunter=bot->getClass()==CLASS_HUNTER;
                // Let the last carrier finish bandaging unless the generator is ready now.
                Spell* channel=bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                bool const bandage=s.finalCarrier==id && channel && channel->m_spellInfo
                    && channel->m_spellInfo->Mechanic==MECHANIC_BANDAGE
                    && channel->m_targets.getUnitTargetGuid()==bot->GetObjectGuid();
                if ((!bandage && bot->IsNonMeleeSpellCasted(false,false,hunter))
                    || (s.itemAt && WorldTimer::getMSTimeDiff(s.itemAt,now)<600)) return true;
                GameObject* goals[Sectors]{};
                unsigned active=0;
                for (unsigned i=0;i<Sectors;++i)
                    if (auto* go=Generator(bot,i)) goals[active++]=go;
                if (!active || (bandage && active!=1)) return true;
                Point const here{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                bool const urgent=!ClearRelay(bot,s,here);
                for (unsigned i=0;i<active;++i)
                {
                    GameObject* goal=goals[i];
                    if (!goal->IsAtInteractDistance(bot) || !goal->CanUseNow(bot)) continue;
                    if (active==1 && s.WaitForFinal(bot,now))
                    {
                        if (urgent && !s.announced)
                        {
                            s.finalCarrier=s.announced=0;
                            if (bandage) return true;
                            break;
                        }
                        s.finalCarrier=id;
                        if (bandage) return true;
                        // Do not start a new cast across the opening.
                        return s.announced || PlayerbotAI::IsTank(bot) || !Focus(bot,bot->GetPlayerbotAI()->IsMelee(bot));
                    }
                    // Throw and Open use different slots on the same item.
                    // Leave form only for a usable generator, never to throw.
                    auto const* open=sSpellTemplate.LookupEntry<SpellEntry>(item->GetProto()->Spells[1].SpellId);
                    if (!open) continue;
                    if (GetErrorAtShapeshiftedCast(open,bot->GetShapeshiftForm())==SPELL_FAILED_NOT_SHAPESHIFT)
                    {
                        // Keep armor while tanking and let the relay planner choose a receiver.
                        if (std::any_of(s.nearby.begin(),s.nearby.end(),[&](ObjectGuid guid) {
                            auto* mob=s.Get(bot,guid);
                            return mob && mob->GetEntry()==Elite && mob->IsAlive() && mob->GetVictim()==bot;
                        })) break;
                        bot->GetPlayerbotAI()->RemoveShapeshift();
                        if (GetErrorAtShapeshiftedCast(open,bot->GetShapeshiftForm())!=SPELL_CAST_OK) break;
                    }
                    SpellCastTargets targets;
                    targets.setGOTarget(goal);
                    targets.m_targetMask=TARGET_FLAG_GAMEOBJECT;
                    s.itemAt=now;
                    if (hunter) bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                    if (bandage) bot->InterruptSpell(CURRENT_CHANNELED_SPELL,false);
                    bot->CastItemUseSpell(item,targets,0,1);
                    sLog.outString("[VASHJ] use=%u by=%s locked=%u",goal->GetEntry(),bot->GetName(),
                        unsigned(goal->HasFlag(GAMEOBJECT_FLAGS,GO_FLAG_NO_INTERACT)));
                    return true;
                }
                if (bandage) return true;
                // While the lane is blocked the hunter can still fire from
                // the rooted position, even before a relay is assigned.
                auto waitForRelay=[&] {
                    if (!hunter) return true;
                    Point post{};
                    if (!HunterNeedsMove(bot,s,post))
                        return !WaterInReach(bot,s,false);
                    s.Ready(bot,false);
                    if (s.coreTank && s.relay==s.coreTank && Member(bot,s.coreTank))
                        return !WaterInReach(bot,s,false);
                    // The common planner already considered immediate onward throws.
                    Player* next=Member(bot,s.coreTank);
                    if (!next || s.firstSender!=s.coreTank || !s.Available(next) || !next->getAttackers().empty()
                        || !bot->IsWithinDistInMap(next,39.f) || !bot->IsWithinLOSInMap(next)
                        || !SafeRelay(next,s,{next->GetPositionX(),next->GetPositionY(),next->GetPositionZ()})
                        || !AcceptsThrow(bot,next,item)) return !WaterInReach(bot,s,false);
                    s.returnHunter=id;
                    s.returnPost=post;
                    s.relay=next->GetGUIDLow();
                    s.relayPost={next->GetPositionX(),next->GetPositionY(),next->GetPositionZ()};
                    s.relayDistance=0.f;
                    s.relayAt=now;
                    s.relayOption=0;
                    sLog.outString("[VASHJ] park-core=%s via=%s shot=%.1f,%.1f",
                        bot->GetName(),next->GetName(),post.x,post.y);
                    return true;
                };
                Player* receiver=Member(bot,s.relay);
                if (receiver && (receiver->HasAura(Panic) || receiver->HasAura(StaticCharge)
                    || (s.relay==s.coreTank && (s.looter==s.coreTank || !receiver->getAttackers().empty()))
                    || !SafeRelay(receiver,s,s.relayPost)))
                {
                    sLog.outString("[VASHJ] relay-unavailable=%s goal=%u",receiver->GetName(),s.relayGoal);
                    s.RejectRoute(s.relay);
                    s.returnHunter=0;
                    receiver=nullptr;
                }
                Point movePost{};
                bool const redirect=receiver && (urgent || (hunter && HunterNeedsMove(bot,s,movePost)))
                    && (receiver->IsMoving() || !partypos::ReachedPoint2d(receiver,s.relayPost.x,s.relayPost.y,1.f));
                if (!receiver || redirect)
                {
                    CoreRoute const route=PlanRelay(bot,s,item,goals,active,urgent,redirect);
                    if (!route.to)
                    {
                        if (!receiver)
                        {
                            s.blockedRelays.clear();
                            s.relayOption=0;
                            s.itemAt=now;
                        }
                        return waitForRelay();
                    }
                    receiver=route.to;
                    s.returnHunter=0;
                    s.relayGoal=route.goal->GetEntry();
                    s.relayOption=route.option;
                    s.relayPost=route.post;
                    s.relayDistance=receiver->GetDistance2d(route.post.x,route.post.y);
                    s.relay=receiver->GetGUIDLow();
                    s.relayAt=now;
                    sLog.outString("[VASHJ] relay=%s from=%s %.1f %.1f to %.1f %.1f %.1f goal=%u urgent=%u",receiver->GetName(),bot->GetName(),
                        bot->GetPositionX(),bot->GetPositionY(),route.post.x,route.post.y,route.post.z,s.relayGoal,unsigned(urgent));
                }
                bool const arrived=partypos::ReachedPoint2d(receiver,s.relayPost.x,s.relayPost.y,1.f);
                Point move{};
                if (arrived && (!SafeRelay(receiver,s,{receiver->GetPositionX(),receiver->GetPositionY(),receiver->GetPositionZ()})
                    || HunterNeedsMove(receiver,s,move)))
                {
                    s.returnHunter=0;
                    s.Ready(receiver,false);
                    s.RejectRoute(receiver->GetGUIDLow());
                    return true;
                }
                if (arrived && receiver->getClass()==CLASS_HUNTER && s.relayDistance>0.f)
                {
                    s.relayDistance=0.f;
                    s.relayAt=now;
                }
                if (arrived && receiver->getClass()==CLASS_HUNTER
                    && (!s.hunterReady[receiver->GetGUIDLow()] || !Shooting(receiver,s)
                        || receiver->HasAura(StaticCharge)))
                {
                    if (WorldTimer::getMSTimeDiff(s.relayAt,now)>2000)
                        s.RejectRoute(receiver->GetGUIDLow());
                    return true;
                }
                bool const clear=bot->IsWithinDistInMap(receiver,39.f) && bot->IsWithinLOSInMap(receiver);
                if (arrived && (!clear || (!receiver->IsMoving() && !AcceptsThrow(bot,receiver,item))))
                {
                    // Preserve the option cursor so the next assignment
                    // tries a different landing point with the same core.
                    sLog.outString("[VASHJ] relay-reject=%s option=%u range=%.1f los=%u reverse=%u space=%u",
                        receiver->GetName(),s.relayOption,bot->GetDistance(receiver),
                        unsigned(bot->IsWithinLOSInMap(receiver)),unsigned(receiver->IsWithinLOSInMap(bot,true)),
                        unsigned(CanReceiveCore(receiver)));
                    s.relay=0;
                    s.itemAt=now;
                    return true;
                }
                // Entering the generator's interaction radius while still
                // running is not a completed throw to the relay post.
                if (!clear || !arrived || receiver->IsMoving())
                {
                    if (WorldTimer::getMSTimeDiff(s.relayAt,now)>8000)
                    {
                        sLog.outString("[VASHJ] delayed=%s %.1f %.1f %.1f range=%.1f los=%u",receiver->GetName(),
                            receiver->GetPositionX(),receiver->GetPositionY(),receiver->GetPositionZ(),
                            bot->GetDistance(receiver),unsigned(bot->IsWithinLOSInMap(receiver)));
                        s.relayAt=now;
                    }
                    return waitForRelay();
                }
                SpellCastTargets targets;
                targets.setUnitTarget(receiver);
                s.itemAt=now;
                if (hunter) bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                bot->CastItemUseSpell(item,targets,0,0);
                sLog.outString("[VASHJ] pass=%s to=%s",bot->GetName(),receiver->GetName());
                return true;
            }
            if (s.relay==id)
            {
                Player* sender=Member(bot,s.carrier);
                if ((!sender || !sender->GetItemByEntry(Core)) && WorldTimer::getMSTimeDiff(s.itemAt,now)>2000)
                {
                    s.relay=0;
                    s.carrier=0;
                }
                else
                {
                    if (partypos::ReachedPoint2d(bot,s.relayPost.x,s.relayPost.y,1.f))
                    {
                        if (bot->IsMoving()) botmove::Hold(bot,MovementOwner::BossMechanic);
                        // Let the guard resume shooting before accepting the return.
                        return bot->getClass()!=CLASS_HUNTER;
                    }
                    s.Ready(bot,false);
                    auto reroute=[&](char const* why) {
                        sLog.outString("[VASHJ] relay-change=%s why=%s",bot->GetName(),why);
                        if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                        s.RejectRoute(id);
                        return true;
                    };
                    if (!SafeRelay(bot,s,s.relayPost))
                        return reroute("unsafe");
                    float const remaining=bot->GetDistance2d(s.relayPost.x,s.relayPost.y);
                    if (remaining+.5f<s.relayDistance)
                    {
                        s.relayDistance=remaining;
                        s.relayAt=now;
                    }
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
                    botmove::Reserve(bot,MovementOwner::BossMechanic);
                    char const* reason=nullptr;
                    if (!encounterposition::MoveToPoint(bot,s.relayPost,{},nullptr,1.f,false,&reason)
                        && ((reason && std::string(reason)=="hazard-route")
                            || WorldTimer::getMSTimeDiff(s.relayAt,now)>2000))
                        return reroute(reason ? reason : "stalled");
                    return true;
                }
            }
            // A fifth corpse must not send the pickup tank back downstairs.
            if (s.FinalCoreReady(bot)) return false;
            Creature* dead=s.Get(bot,s.corpse);
            if (!dead || !dead->m_loot || dead->IsAlive()) return false;
            Player* runner=Member(bot,s.looter);
            if (!runner || !dead->m_loot->CanLoot(runner) || !CanReceiveCore(runner))
            {
                s.looter=0;
                float best=1000.f;
                for (unsigned candidate:s.runners)
                    if (auto* other=Member(bot,candidate);s.Available(other) && other->getClass()!=CLASS_HUNTER
                        && dead->m_loot->CanLoot(other) && CanReceiveCore(other))
                    {
                        float const d=other->GetDistance(dead);
                        if (d<best) { best=d; s.looter=candidate; }
                    }
            }
            if (id!=s.looter) return false;
            if (!bot->IsWithinDistInMap(dead,3.f)) return RunToCore(bot,s,dead);
            if (!bot->IsNonMeleeSpellCasted(false) && LootCore(bot,dead))
            {
                sLog.outString("[VASHJ] loot=%s",bot->GetName());
                s.relayOption=0;
                s.returnHunter=0;
                s.relayGoal=0;
                s.previousCarrier=0;
                s.blockedRelays.clear();
                s.firstSender=id;
                s.corpse.Clear();
                s.tainted.Clear();
                s.looter=0;
            }
            return true;
        }

        // Defend every role, including the Blizzard caster, healers, melee,
        // and runners. Rooted core carriers must pass the item first.
        // A movement command owns this tick. Only use a learned instant
        // from the current facing; never stop or turn to get a cast off.
        void RunningShot(Player* bot,State& s,Creature* walker)
        {
            auto* ai=bot->GetPlayerbotAI();
            unsigned const id=bot->GetGUIDLow();
            if (!ai || !bot->IsMoving() || ai->SkillIssuedThisTick() || bot->HasGCD(nullptr)
                || bot->IsNonMeleeSpellCasted(false,false,true) || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
                || id==s.slowMage || s.Guard(id) || s.Inner(id) || Chosen(s,id) || id==s.looter || id==s.relay
                || bot->GetItemByEntry(Core) || !FreeStriderDamage(bot,walker) || !bot->HasInArc(walker)
                || !bot->CanAttack(walker) || !bot->IsWithinLOSInMap(walker)) return;
            auto cast=[&](char const* name) {
                uint32 spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                auto* info=spell ? sSpellTemplate.LookupEntry<SpellEntry>(spell) : nullptr;
                return info && !GetSpellCastTime(info,bot) && bot->IsSpellReady(spell)
                    && !walker->GetSpellAuraHolder(spell,bot->GetObjectGuid())
                    && ai->CanCastSpell(spell,walker,EFFECT_MASK_ALL) && ai->CastSpell(spell,walker);
            };
            switch (bot->getClass())
            {
                case CLASS_WARLOCK: if (!cast("corruption")) cast("shadowburn"); break;
                case CLASS_SHAMAN: cast("frost shock"); break;
                case CLASS_MAGE: if (!cast("fire blast")) cast("ice lance"); break;
                case CLASS_PRIEST: cast("shadow word: pain"); break;
            }
        }

        // Use the same firing line for an escape and a normal water shot.
        bool WaterLine(Player* bot,Unit* water,Point const& p,float reach)
        {
            float const d=water->GetDistance(p.x,p.y,p.z);
            return d<=reach && (bot->getClass()!=CLASS_HUNTER || d>5.f)
                && water->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight());
        }

        bool GuardWrath(PlayerbotAI* ai,State& s)
        {
            Player* bot=ai->GetBot();
            if (bot->getClass()!=CLASS_HUNTER || bot->GetGUIDLow()!=s.taintedHunter
                || !bot->HasSpell(34692) || !bot->HasSpell(19574) || !bot->IsSpellReady(19574)
                || !bot->GetPet() || !bot->GetPet()->IsAlive() || ai->SkillIssuedThisTick()
                || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            Creature* water=s.Get(bot,s.tainted);
            return water && water->IsAlive() && bot->CanAttack(water)
                && bot->IsWithinDistInMap(water,WaterRange(bot)) && bot->IsWithinLOSInMap(water)
                && ai->CanCastSpell(19574u,bot,EFFECT_MASK_ALL) && ai->CastSpell(19574u,bot);
        }

        bool GiveWay(Player* bot,State& s)
        {
            constexpr float safe=StriderClearance;
            LanePoint const start=XY(bot);
            Creature* danger=nullptr;
            float nearest=safe;
            auto visible=[&](State::Kite const& k) -> Creature* {
                auto* c=s.Get(bot,k.strider);
                return c && c->IsAlive() && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                    ? c : nullptr;
            };
            for (auto const& k:s.kites)
                if (auto* c=visible(k))
                {
                    float const room=ChaseRoom(c,start);
                    if (room<nearest && room<StriderSpace(bot,c)) { nearest=room; danger=c; }
                }
            // Keep the chase chord outside the generators, not merely the
            // player's endpoint. React to the live victim before melee range.
            constexpr float inner=GuardLaneRadius;
            LanePoint const center{X,Y,0.f};
            if (!danger)
            {
                if (s.phase!=2) return false;
                for (auto const& k:s.kites)
                {
                    auto* c=visible(k);
                    if (!c || c->GetVictim()!=bot) continue;
                    LanePoint const from=XY(c);
                    float const edge=std::min(inner,std::hypot(from.x-X,from.y-Y));
                    if (pullback::SegmentDistance(center,from,start)>=edge
                        && std::hypot(start.x-X,start.y-Y)>=inner)
                    {
                        return false;
                    }
                    float const axis=std::atan2(from.y-Y,from.x-X);
                    float const sign=(from.x-X)*(start.y-Y) >= (from.y-Y)*(start.x-X) ? 1.f : -1.f;
                    for (float turn:{.75f,-.75f,.55f,-.55f})
                    {
                        Point p=Ring(axis+sign*turn,42.f);
                        if (pullback::SegmentDistance(center,from,{p.x,p.y,0.f})+.01f<edge
                            || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                            || !ClearRelay(bot,s,p) || CrossesElite(bot,s,p)) continue;
                        if (Advance(bot,p)) return EscapeStarted(bot,true);
                    }
                }
                return false;
            }

            float const away=danger->GetAngle(bot);
            Unit* victim=danger->GetVictim();
            float const axis=ChaseLead(danger,victim)>0.f ? danger->GetAngle(victim) : away;
            unsigned const id=bot->GetGUIDLow();
            auto const slot=std::find(s.guards.begin(),s.guards.end(),id);
            bool const guard=slot!=s.guards.end();
            Point const home=guard ? GuardHome(bot,slot-s.guards.begin()) : Point{};
            Creature* poison=guard && Chosen(s,id) ? s.Get(bot,s.tainted) : nullptr;
            std::vector<hazard::Hazard> pools;
            if (s.phase==3) AppendSporePools(bot,s,pools);
            Point goal{};
            float best=nearest;
            float cost=0.f;
            // Pure lateral steps rotate with a pursuing strider and lose ground.
            // Prefer a diagonal that offsets its run speed, then minimize drift.
            float const speed=bot->GetSpeed(MOVE_RUN);
            float const closing=std::min(speed,danger->GetSpeed(MOVE_RUN));
            float const limit=DeckLimit(bot);
            bool bestPullsAway=false,bestShot=false;
            // A straight sprint wins the speed test but runs out of deck.
            // Score lateral exits around the same ring as the initial pull.
            bool const kite=s.phase==2 && victim==bot;
            float const radial=std::atan2(start.y-Y,start.x-X);
            bool bestRing=false;
            float const reach=poison ? WaterRange(bot) : 0.f;
            for (float step:{6.f,12.f,safe})
            {
                float const angles[]={axis+Tau*.25f,axis-Tau*.25f,away+1.25f,away-1.25f,away+.65f,away-.65f,away};
                for (unsigned i=0;i<(kite ? 9u : 7u);++i)
                {
                    Point p=i<7 ? Point{start.x+step*std::cos(angles[i]),start.y+step*std::sin(angles[i]),Z}
                        : Ring(radial+(i==7 ? step : -step)/42.f,42.f);
                    if (!InsideDeck(limit,p.x,p.y))
                    {
                        // At the lip even a tangent overshoots. Keep its lateral component.
                        float const a=std::atan2(p.y-Y,p.x-X);
                        p=Ring(a,StairLip);
                        if (partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)) continue;
                    }
                    float const heading=std::atan2(p.y-start.y,p.x-start.x);
                    LanePoint const end{p.x,p.y,0.f};
                    float room=safe+step;
                    for (auto const& k:s.kites)
                        if (auto* c=visible(k))
                        {
                            // Never run through a second strider to escape the first.
                            if (pullback::SegmentDistance(XY(c),start,end)+.01f
                                <std::min(safe,c->GetDistance2d(start.x,start.y)))
                            {
                                room=0.f;
                                break;
                            }
                            room=std::min(room,ChaseRoom(c,end));
                        }
                    if (room<=nearest || (room<safe && room<=best)) continue;
                    float const drift=guard ? std::hypot(p.x-home.x,p.y-home.y) : 0.f;
                    float const miss=poison ? poison->GetDistance2d(p.x,p.y) : 0.f;
                    float const cut=victim==bot && s.phase==2 ?
                        std::max(0.f,inner-pullback::SegmentDistance(center,XY(danger),end)) : 0.f;
                    float const score=std::hypot(p.x-start.x,p.y-start.y)*std::abs(std::cos(heading-axis))+drift+miss+cut*4.f;
                    bool const pullsAway=victim==bot && speed*std::cos(heading-away)>=closing;
                    bool const ring=kite && room>=safe && cut<.01f && std::hypot(p.x-X,p.y-Y)<=GuardRadius;
                    if (best>=safe && bestRing && !ring) continue;
                    if (best>=safe && bestRing==ring && !pullsAway && bestPullsAway) continue;
                    if (best>=safe && bestRing==ring && !poison && pullsAway==bestPullsAway && score>=cost) continue;
                    if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || CrossesElite(bot,s,p)
                        || std::any_of(pools.begin(),pools.end(),[&](hazard::Hazard const& zone) {
                            return hazard::HazardBlocks(bot,zone,p.x,p.y,p.z);
                        })) continue;
                    // Among equally safe escapes keep a usable shot down the stairs.
                    bool const shot=poison && WaterLine(bot,poison,p,reach);
                    if (best>=safe && bestRing==ring && poison && pullsAway==bestPullsAway
                        && (shot!=bestShot ? !shot : score>=cost)) continue;
                    bestRing=ring;
                    bestShot=shot;
                    goal=p;
                    best=room;
                    cost=score;
                    bestPullsAway=pullsAway;
                }
            }
            if (best<=nearest) return false;
            if (!EscapeStarted(bot,Advance(bot,goal))) return false;
            if (auto* duty=s.Assignment(bot->GetGUIDLow()); duty && duty->strider==danger->GetObjectGuid())
                RunningShot(bot,s,danger);
            return true;
        }

        class TailoringNet final : public UseAction
        {
        public:
            explicit TailoringNet(PlayerbotAI* ai) : UseAction(ai,"strider net") { MakeVerbose(false); }
            bool Throw(Player* caster,Creature* target)
            {
                for (uint32 id:{24269u,24268u})
                {
                    auto* proto=sObjectMgr.GetItemPrototype(id);
                    if (!proto || caster->CanUseItem(proto)!=EQUIP_ERR_OK) continue;
                    auto* spell=sSpellTemplate.LookupEntry<SpellEntry>(proto->Spells[0].SpellId);
                    if (!spell || !caster->IsSpellReady(spell->Id,proto)
                        || target->IsImmuneToSpell(spell,false,0,caster)
                        || target->IsImmuneToSpellEffect(spell,EFFECT_INDEX_1,false)) continue;
                    auto* range=sSpellRangeStore.LookupEntry(spell->rangeIndex);
                    if (range && caster->IsWithinDistInMap(target,GetSpellMaxRange(range))
                        && UseItem(nullptr,id,target)) return true;
                }
                return false;
            }
        };

        // Reposition only when the post cannot cover a visible lane.
        // Compare firing points on the same stair and let the shared
        // navigator admit each route, including live strider obstacles.
        // Move the nearer free interceptor along the lip before an
        // uncovered water reaches the platform. Stay on the upper floor.
        bool InterceptPost(Player* bot,State const& s,Point& post)
        {
            float const edge=22.f;
            // A vacated lane needs a head start. Walk only to the inner
            // lip, even when the water itself is still on the stairs.
            float const range=WaterRange(bot);
            float best=GuardRadius+range;
            bool found=false;
            for (ObjectGuid guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Enchanted) continue;
                float const r=c->GetDistance2d(X,Y);
                if (r>=best || !bot->CanAttack(c) || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                Player* guard=Member(bot,s.guards[Sector(c)]);
                if (r>PlatformRadius && s.Available(guard,true) && !Chosen(s,guard->GetGUIDLow()))
                {
                    bool const covered=guard->IsWithinDistInMap(c,WaterRange(guard)) && guard->IsWithinLOSInMap(c);
                    if (covered || (r>edge+range && Sector(guard)==Sector(c))) continue;
                }
                Point const p=Ring(std::atan2(c->GetPositionY()-Y,c->GetPositionX()-X),edge);
                if (!ClearRelay(bot,s,p) || CrossesElite(bot,s,p)) continue;
                float const d=bot->GetDistance2d(p.x,p.y);
                if (std::any_of(s.inner.begin(),s.inner.end(),[&](unsigned id) {
                    Player* other=Member(bot,id);
                    if (other==bot || !s.Available(other)) return false;
                    if (other->GetVictim()==c) return true;
                    if (other->GetVictim() && other->GetVictim()->GetEntry()==Enchanted) return false;
                    return std::make_pair(other->GetDistance2d(p.x,p.y),id)<std::make_pair(d,bot->GetGUIDLow())
                        && ClearRelay(other,s,p) && !CrossesElite(other,s,p);
                })) continue;
                best=r;
                post=p;
                found=true;
            }
            return found;
        }

        bool FindWaterShot(Player* bot,State const& s,Unit* first,Point& post)
        {
            float const reach=WaterRange(bot);
            auto shot=[&](Point const& p)
            {
                return WaterLine(bot,first,p,reach);
            };
            bool const local=first->GetEntry()==Enchanted && bot->getClass()==CLASS_HUNTER;
            Point const home=post;
            if (local && partypos::ReachedPoint2d(bot,home.x,home.y,HunterPostRadius))
            {
                Point const here{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                if (shot(here) && ClearRelay(bot,s,here)) { post=here; return true; }
            }
            if (shot(post) && ClearRelay(bot,s,post)) return true;
            float const a=std::atan2(first->GetPositionY()-Y,first->GetPositionX()-X);
            float travel=1000.f;
            for (float turn:{0.f,.25f,-.25f})
                for (float r:{GuardRadius,58.f,64.f})
                {
                    Point p=Ring(a+turn,r);
                    if (local)
                    {
                        float const offset=std::hypot(p.x-home.x,p.y-home.y);
                        if (offset>HunterPostRadius)
                        {
                            p.x=home.x+(p.x-home.x)*HunterPostRadius/offset;
                            p.y=home.y+(p.y-home.y)*HunterPostRadius/offset;
                        }
                    }
                    float const d=bot->GetDistance2d(p.x,p.y,DIST_CALC_NONE);
                    if (d>=travel || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || !shot(p) || !ClearRelay(bot,s,p)) continue;
                    post=p;
                    travel=d;
                }
            return travel<1000.f;
        }

        bool WaterShotPost(Player* bot, State const& s, size_t slot, Point& post, Unit* current)
        {
            Creature* first=nullptr;
            float best=current ? current->GetDistance2d(X,Y) : 1000.f;
            for (ObjectGuid guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Enchanted || Sector(c)!=slot
                    || !bot->CanAttack(c) || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                float const r=c->GetDistance2d(X,Y);
                if (r>PlatformRadius && r<best) { best=r; first=c; }
            }
            return first && FindWaterShot(bot,s,first,post);
        }

        // Only spread while the front water is still outside the guard
        // ring. A nearer runner immediately switches back to direct damage.
        bool SpreadCorruption(PlayerbotAI* ai,State& s,Unit* front)
        {
            Player* bot=ai->GetBot();
            unsigned const id=bot->GetGUIDLow();
            if (bot->getClass()!=CLASS_WARLOCK || !OuterWater(s,id,front) || !s.Available(bot)
                || ai->SkillIssuedThisTick() || bot->HasGCD(nullptr) || bot->IsNonMeleeSpellCasted(false)) return false;
            uint32 const spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","corruption")->Get();
            if (!spell || !bot->IsSpellReady(spell)) return false;
            Unit* pick=nullptr;
            for (ObjectGuid guid:s.nearby)
            {
                Creature* water=s.Get(bot,guid);
                if (!OuterWater(s,id,water) || water->GetSpellAuraHolder(spell,bot->GetObjectGuid())
                    || !bot->CanAttack(water) || !bot->IsWithinLOSInMap(water)
                    || !ai->CanCastSpell(spell,water,EFFECT_MASK_ALL)) continue;
                if (!pick || water->GetDistance2d(X,Y)<pick->GetDistance2d(X,Y)) pick=water;
            }
            if (!pick) return false;
            botmove::Face(bot,pick);
            return ai->CastSpell(spell,pick);
        }

        // A free instant can protect someone already in the chase corridor
        // even at the stair lip. This never authorizes normal damage early.
        bool BridgeSlow(PlayerbotAI* ai,State& s)
        {
            Player* bot=ai->GetBot();
            if (ai->SkillIssuedThisTick() || bot->HasGCD(nullptr)
                || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            uint32 const spell=bot->getClass()==CLASS_SHAMAN ? 25464u :
                bot->getClass()==CLASS_HUNTER && !bot->HasAura(34477) ? 5116u :
                bot->getClass()==CLASS_MAGE ? 31589u :
                bot->getClass()==CLASS_WARLOCK ? 18223u : 0u;
            bool const ready=spell && bot->HasSpell(spell) && bot->IsSpellReady(spell);
            bool const net=bot->GetSkillValue(SKILL_TAILORING)>=300;
            if (!ready && !net) return false;
            for (auto const& k:s.kites)
            {
                Creature* c=s.Get(bot,k.strider);
                if (!c || !c->IsAlive() || !c->IsInCombat() || !c->GetVictim()
                    || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                    || !bot->CanAttack(c) || c->HasAuraType(SPELL_AURA_MOD_STUN)
                    || c->HasAuraType(SPELL_AURA_MOD_ROOT)) continue;
                // A hunter below the lip must not start a pull down the stairs.
                if (c->GetVictim()!=bot && HunterBelowLip(bot)) continue;
                bool const urgent=ChaseRoom(c,XY(c->GetVictim()))<StriderClearance;
                if (!urgent && !k.onDeck) continue;
                bool covered=false;
                for (Aura* aura:c->GetAurasByType(SPELL_AURA_MOD_DECREASE_SPEED))
                    if (aura->GetAuraDuration()<0 || aura->GetAuraDuration()>1500) { covered=true; break; }
                if (covered || !bot->IsWithinLOSInMap(c)) continue;
                if (ready && bot->IsWithinDistInMap(c,spell==25464 ? 20.f : spell==5116 ? 35.f : 30.f))
                {
                    botmove::Face(bot,c);
                    if (ai->CanCastSpell(spell,c,EFFECT_MASK_ALL) && ai->CastSpell(spell,c)) return true;
                }
                if (urgent && net && TailoringNet(ai).Throw(bot,c)) return true;
            }
            return false;
        }

        // The active channel owns its whole circle, regardless of other
        // slows, remaining chill duration or expected direction of travel.
        bool CoversStrider(Player* mage,Spell* channel,Creature* walker)
        {
            float x,y,z;
            channel->m_targets.getDestination(x,y,z);
            float radius=GetSpellRadius(sSpellRadiusStore.LookupEntry(channel->m_spellInfo->EffectRadiusIndex[EFFECT_INDEX_0]));
            mage->ApplySpellMod(channel->m_spellInfo->Id,SPELLMOD_RADIUS,radius,false);
            return radius>0.f && (walker->GetDistance(x,y,z,DIST_CALC_NONE)<=radius*radius
                || IncomingSnow(mage,x,y,z,radius)==walker);
        }

        // Intercept the visible chase at the outer guard ring. Re-evaluate
        // when the victim changes, without following the add down the stairs.
        float StairBearing(Creature* walker)
        {
            float x=walker->GetPositionX()-X,y=walker->GetPositionY()-Y;
            float const outside=x*x+y*y-GuardRadius*GuardRadius;
            Unit* victim=walker->GetVictim();
            if (outside>0.f && victim && victim->IsAlive())
            {
                float const dx=victim->GetPositionX()-X-x,dy=victim->GetPositionY()-Y-y;
                float const inward=-(x*dx+y*dy);
                float const disc=inward*inward-outside*(dx*dx+dy*dy);
                if (inward>0.f && disc>=0.f)
                {
                    float const t=outside/(inward+std::sqrt(disc));
                    if (t<=1.f) { x+=t*dx; y+=t*dy; }
                }
            }
            return std::atan2(y,x);
        }

        bool SustainBlizzard(PlayerbotAI* ai,State& s,Creature* walker)
        {
            Player* bot=ai->GetBot();
            bool const assigned=SnowAssignment(bot,walker);
            bool const safe=assigned && ChaseRoom(walker,XY(bot))>=StriderSpace(bot,walker);
            // A live chill can outlast coverage at the old location.
            if (Spell* channel=bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                channel && channel->m_spellInfo && channel->m_spellInfo->Id==10)
            {
                if (safe && CoversStrider(bot,channel,walker)) return true;
                bot->InterruptSpell(CURRENT_CHANNELED_SPELL,false);
            }
            if (!safe) return false;
            Point center{walker->GetPositionX(),walker->GetPositionY(),walker->GetPositionZ()};
            Point lead{};
            bool const ahead=SnowLead(bot,walker,lead)
                && bot->GetDistance(lead.x,lead.y,lead.z,DIST_CALC_NONE)<=37.f*37.f;
            if (ahead) center=lead;
            // Move to the stair flank on first sight, outside the approach lane.
            // Do not wait at the raid post for Concussive Shot to expire.
            bool const visible=bot->IsWithinLOSInMap(walker);
            bool const canLead=ahead && bot->IsWithinLOS(lead.x,lead.y,lead.z+1.f);
            if (!canLead && (!visible || bot->GetDistance(walker,true,DIST_CALC_NONE)>37.f*37.f)
                && walker->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true))
            {
                float const a=StairBearing(walker);
                float const side=std::sin(std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X)-a)>=0.f ? 1.f : -1.f;
                for (float radius:{GuardRadius-5.f,PlatformRadius})
                    for (float offset:{side*.5f,-side*.5f,side*.7f,-side*.7f})
                    {
                        if (radius>PlatformRadius && walker->GetDistance2d(X,Y)<GuardRadius) continue;
                        Point p=Ring(a+offset,radius);
                        if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                            || !ClearRelay(bot,s,p) || CrossesElite(bot,s,p)) continue;
                        if (partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)) return true;
                        if (Advance(bot,p)) return true;
                    }
                return true;
            }
            // Pre-position only. Spend the first channel on the platform.
            if (!s.OnDeck(walker)) return true;
            if (!visible && !canLead) return false;
            if (!canLead) center={walker->GetPositionX(),walker->GetPositionY(),walker->GetPositionZ()};

            // A strider just beyond cast range can still be covered by the
            // outer edge of the spell. Keep the lead point when it was legal.
            float const distanceSq=bot->GetDistance(center.x,center.y,center.z,DIST_CALC_NONE);
            if (distanceSq>30.f*30.f)
            {
                if (distanceSq>37.f*37.f) return false;
                float const a=std::atan2(center.y-bot->GetPositionY(),center.x-bot->GetPositionX());
                center={bot->GetPositionX()+29.5f*std::cos(a),bot->GetPositionY()+29.5f*std::sin(a),center.z};
                if (!partypos::TerrainOK(bot->GetMap(),center.z+2.f,center.x,center.y,center.z)
                    || bot->GetDistance(center.x,center.y,center.z,DIST_CALC_NONE)>30.f*30.f
                    || (walker->GetDistance(center.x,center.y,center.z,DIST_CALC_NONE)>8.f*8.f
                        && IncomingSnow(bot,center.x,center.y,center.z,8.f)!=walker)) return false;
            }
            if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
            if (bot->IsMoving() || bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()
                || bot->IsNonMeleeSpellCasted(false,false,true)) return true;
            if (!encountercombat::TryBlizzardSlow(ai,{walker},center.x,center.y,center.z,true)) return false;
            sLog.outString("[VASHJ] blizzard=%s walker=%u at %.1f %.1f lead=%u gap=%.1f",bot->GetName(),
                walker->GetGUIDLow(),center.x,center.y,unsigned(canLead),walker->GetDistance(center.x,center.y,center.z));
            return true;
        }
    }

    // The relief mage tries the real cast on its own tick. No handoff
    // is committed until the new ground spell has actually started.
    static bool TakeSnow(PlayerbotAI* ai,State& s,Creature* walker)
    {
        Player* bot=ai->GetBot();
        Player* owner=Member(bot,s.slowMage);
        if (!owner || !walker || !walker->IsAlive() || !walker->IsInCombat()
            || !s.Available(bot) || bot->IsMoving() || bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false)
            || ChaseRoom(walker,XY(bot))<StriderSpace(bot,walker) || !bot->IsWithinDistInMap(walker,37.f)
            || !bot->IsWithinLOSInMap(walker) || !bot->IsSpellReady(10u)) return false;
        PlayerbotAI* primary=owner->GetPlayerbotAI();
        if (!primary) return false;
        Spell* ch=owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        bool const yielding=ChaseRoom(walker,XY(owner))<StriderSpace(owner,walker);
        if (!yielding && ch && ch->m_spellInfo && ch->m_spellInfo->Id==10 && CoversStrider(owner,ch,walker))
            return false;
        auto const* snow=sSpellTemplate.LookupEntry<SpellEntry>(10u);
        if (!snow || bot->GetPower(POWER_MANA)<Spell::CalculatePowerCost(snow,bot)) return false;
        bool const unable=owner->IsCrowdControlled() || owner->HasAura(Panic) || yielding || !owner->IsWithinDistInMap(walker,37.f)
            || !owner->IsWithinLOSInMap(walker) || owner->GetPower(POWER_MANA)<Spell::CalculatePowerCost(snow,owner);
        if (!unable)
        {
            auto bursting=[&](PlayerbotAI* who) {
                Player* mage=who->GetBot();
                return mage->HasAura(12042) || mage->HasAura(11129) || mage->HasAura(12472)
                    || combatcooldowns::HasBurstCandidate(who,walker);
            };
            bool const activeBurst=bursting(primary);
            bool const spareBurst=bursting(ai);
            if (activeBurst!=spareBurst ? spareBurst
                : bot->GetPowerPercent(POWER_MANA)<owner->GetPowerPercent(POWER_MANA)) return false;
        }
        std::swap(s.slowMage,s.reliefMage);
        // A movement or GCD wait also consumes a tick. It is not a handoff.
        bool const handled=SustainBlizzard(ai,s,walker);
        Spell* active=bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (!handled || !active || !active->m_spellInfo || active->m_spellInfo->Id!=10)
        {
            std::swap(s.slowMage,s.reliefMage);
            return handled;
        }
        if (ch && owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL)==ch && ch->m_spellInfo && ch->m_spellInfo->Id==10)
            owner->InterruptSpell(CURRENT_CHANNELED_SPELL,false);
        sLog.outString("[VASHJ] snow-swap=%s to=%s mana=%.1f/%.1f",owner->GetName(),bot->GetName(),
            owner->GetPowerPercent(POWER_MANA),bot->GetPowerPercent(POWER_MANA));
        return true;
    }

    static bool FreeFromSpores(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (bot->getClass()!=CLASS_PALADIN || !bot->IsSpellReady(Freedom) || bot->HasGCD(nullptr)
            || bot->IsNonMeleeSpellCasted(false)) return false;
        Player* victim=nullptr;
        for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if (!p || !p->IsAlive() || !p->IsInMap(bot) || !p->HasAura(Entangle)
                || !p->HasAura(ToxicSpores) || p->HasAura(Freedom)
                || !ai->CanCastSpell(Freedom,p,EFFECT_MASK_ALL)) continue;
            if (p==bot) { victim=p; break; }
            if (!victim || p->GetHealthPercent()<victim->GetHealthPercent()) victim=p;
        }
        return victim && ai->CastSpell(Freedom,victim);
    }

    Player* GroundingAnchor(Player* bot)
    {
        auto s=Active(bot);
        if (!s || s->phase==2) return nullptr;
        for (unsigned id:s->tanks)
            if (auto* tank=Member(bot,id); tank && !tank->HasCharmer() && bot->GetGroup()->SameSubGroup(bot,tank))
                return tank;
        return nullptr;
    }

    Creature* RecoveryElite(Player* bot,bool& inPosition)
    {
        auto s=Active(bot);
        if (!s || s->phase!=2 || !s->Available(bot) || s->lightningTarget) return nullptr;
        auto const slot=std::find(s->healers.begin(),s->healers.end(),bot->GetGUIDLow());
        if (slot==s->healers.end()) return nullptr;
        // Only a designated tank paladin can approach. Everyone else must
        // already be in place and have a real Wisdom judgement to proc.
        bool const approach=bot->getClass()==CLASS_PALADIN && slot-s->healers.begin()<2;
        Point const here{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
        if (!SafeRelay(bot,*s,here)) return nullptr;
        Creature* best=nullptr;
        for (ObjectGuid guid:s->nearby)
        {
            auto* c=s->Get(bot,guid);
            if (!c || c->GetEntry()!=Elite || !c->IsAlive() || !c->GetVictim()
                || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                || !c->CanReachWithMeleeAttack(c->GetVictim())
                || !std::any_of(s->tanks.begin(),s->tanks.end(),[&](unsigned id) {
                    return Member(bot,id)==c->GetVictim(); })) continue;
            bool const wand=bot->getClass()==CLASS_PRIEST && bot->HasSpell(5019) && bot->IsWithinDistInMap(c,30.f);
            bool const ready=(wand || (bot->CanReachWithMeleeAttack(c) && partypos::IsBehindTarget(c,here.x,here.y)))
                && bot->IsWithinLOSInMap(c);
            if (!approach && (!ready || !paladinaura::JudgementUp(c,true))) continue;
            if (best)
            {
                bool const judged=paladinaura::JudgementUp(c,true), prior=paladinaura::JudgementUp(best,true);
                if (ready!=inPosition ? !ready : judged!=prior ? !judged :
                    bot->GetDistance(c)>=bot->GetDistance(best)) continue;
            }
            best=c;
            inPosition=ready;
        }
        return best;
    }

    bool ApproachRecoveryElite(Player* bot,Creature* elite)
    {
        auto s=encountergroup::VashjState(bot);
        PlayerbotAI* ai=bot->GetPlayerbotAI();
        if (!s || !ai || !ai->CanMove() || ai->IsJumping()) return false;
        Player* patient=nullptr;
        bool dedicated=false;
        HealDuty(bot,patient,dedicated);
        auto safe=[&](float x,float y,float z) {
            return std::hypot(x-X,y-Y)>=EliteStackRadius
                && (!patient || (patient->GetDistance2d(x,y)<=35.f
                && patient->IsWithinLOS(x,y,z+bot->GetCollisionHeight()))) && SafeRelay(bot,*s,{x,y,z});
        };
        Point post{};
        float const reach=bot->GetCombinedCombatReach(elite,true);
        return partypos::FindNearestCombatPosition(bot,elite,0.f,reach-.25f,post.x,post.y,post.z,
            true,true,false,false,false,safe) && Move(bot,post,.5f);
    }

    // A tank can use its own party's live Grounding aura. Do not redirect
    // healing or move the pack on the strength of a cast request alone.
    static bool CoverTank(PlayerbotAI* ai,State const& s,Creature* lady)
    {
        Player* bot=ai->GetBot();
        Unit* victim=lady->GetVictim();
        if (!victim || victim==bot || bot->HasCharmer() || bot->IsCrowdControlled()
            || ai->SkillIssuedThisTick() || bot->HasAura(StaticCharge) || bot->HasAura(ToxicSpores)) return false;
        uint32 const spell=State::TauntSpell(bot);
        if (!bot->HasSpell(spell) || !bot->IsSpellReady(spell)) return false;
        if (s.HoldingElite(bot,bot)) return false;
        auto taunt=[&](Unit* target) {
            return bot->CanAttack(target) && ai->CanCastSpell(spell,target,EFFECT_MASK_ALL)
                && ai->CastSpell(spell,target);
        };
        bool const held=std::any_of(s.tanks.begin(),s.tanks.end(),[&](unsigned id) {
            return Member(bot,id)==victim;
        });
        if (!held || !victim->HasAura(Grounding))
        {
            if (auto* next=s.GroundedRelief(bot,lady)) return next==bot && taunt(lady);
            if (!held) return taunt(lady);
        }
        if (s.phase!=3) return false;
        // Taunt only hostile, actively charmed raid members. Never put them
        // on the damage list or spend the boss tank's taunt on them.
        for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if (!p || !p->IsAlive() || !p->IsInMap(bot) || !p->HasAura(Persuasion)
                || !p->HasCharmer(lady->GetObjectGuid()) || !p->CanHaveThreatList()
                || p->HasBreakableByDamageCrowdControlAura()) continue;
            Unit* target=p->GetVictim();
            if (target && target->IsPlayer() && static_cast<Player*>(target)->GetGroup()==bot->GetGroup() && target!=bot
                && !PlayerbotAI::IsTank(static_cast<Player*>(target)) && taunt(p)) return true;
        }
        return false;
    }

    static bool ChargeCrowded(Player* bot,bool charged,float x,float y,float distance)
    {
        for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if (p && p!=bot && p->IsAlive() && p->IsInMap(bot) && !p->IsGameMaster()
                && (charged || p->HasAura(StaticCharge)) && p->GetDistance2d(x,y)<distance) return true;
        }
        return false;
    }

    static bool FinalPost(PlayerbotAI* ai,State& s,bool tank,bool healer)
    {
        Player* bot=ai->GetBot();
        unsigned const id=bot->GetGUIDLow();
        auto* boss=s.Get(bot,s.boss);
        std::vector<hazard::Hazard> pools;
        AppendSporePools(bot,s,pools);
        auto poisoned=[&](float x,float y) {
            return std::any_of(pools.begin(),pools.end(),[&](hazard::Hazard const& zone) {
                return hazard::HazardBlocks(bot,zone,x,y,zone.z);
            });
        };
        // Reject blocked endpoints before ranking them. Reuse the escape
        // snapshot, and avoid a full route query when already in position.
        std::vector<hazard::Hazard> hazards;
        bool scanned=false;
        auto routes=[&]() -> std::vector<hazard::Hazard> const& {
            if (!scanned)
            {
                hazards=botmove::RouteHazards(bot);
                scanned=true;
            }
            return hazards;
        };
        auto clear=[&](float px,float py,float pz) {
            return !poisoned(px,py) && botmove::OutsideHazards(bot,routes(),G3D::Vector3(px,py,pz));
        };
        bool const charged=bot->HasAura(StaticCharge);
        auto crowded=[&](float x,float y) {
            return ChargeCrowded(bot,charged,x,y,10.f);
        };
        float const x=bot->GetPositionX(),y=bot->GetPositionY();
        bool const mt=tank && id==s.BossTank(bot);
        bool const spread=s.finalAngle.count(id)!=0;
        bool const addTank=tank && !mt;
        float const cx=spread || addTank ? boss->GetPositionX() : X;
        float const cy=spread || addTank ? boss->GetPositionY() : Y;
        // Keep shamans inside grounding range without oscillating at the
        // Entangle edge. Only retreat inside 17.4 yd, aim for 19 yd.
        bool const innerShaman=s.phase==3 && spread && bot->getClass()==CLASS_SHAMAN;
        float const clearance=innerShaman ? 17.4f : RootClearance;
        bool const close=s.phase==3 && spread && std::hypot(x-cx,y-cy)<clearance;
        bool const pool=poisoned(x,y);
        // A charmed ally can leave hostile ground effects under a firing position.
        std::list<hazard::Hazard> stored;
        if (!pool && s.phase==3) hazard::BuildStoredHazards(bot,stored);
        bool const floor=pool || std::any_of(stored.begin(),stored.end(),[&](hazard::Hazard const& zone) {
            return zone.kind==hazard::HazardKind::GroundAoe && botmove::RouteHazardBlocks(bot,zone,x,y,bot->GetPositionZ());
        });
        bool const danger=floor || close || (!mt && crowded(x,y))
            || (mt && boss->GetVictim()==bot && poisoned(boss->GetPositionX(),boss->GetPositionY()));
        if (floor || close)
        {
            // Keep an admitted escape instead of changing the goal every tick.
            // A blocked shortest exit must not consume every update at a mesh seam.
            auto const result=pool ? botmove::EscapeFromHazards(bot,routes(),s.sporeBudget)
                                   : botmove::EscapeFromHazards(bot,routes());
            if (result==botmove::HazardEscape::Moving || result==botmove::HazardEscape::Deferred) return true;
        }
        if (s.phase==3 && mt && boss->GetVictim()==bot && !floor)
        {
            // Once clear, hold the fight where it is. Never tow her back
            // through a pool just to restore the initial tank bearing.
            float const bx=boss->GetPositionX(),by=boss->GetPositionY();
            // Sample the shaman and caster rings. Off-deck samples are not
            // firing positions and do not count as poison at the current site.
            auto lanes=[&](float cx,float cy,unsigned& toxic) {
                unsigned free=0;
                toxic=0;
                for (unsigned i=0;i<16;++i)
                {
                    float const a=Tau*i/16.f,dx=std::cos(a),dy=std::sin(a);
                    for (float r:{19.f,28.f})
                    {
                        float const px=cx+r*dx,py=cy+r*dy;
                        if (!InsideDeck(StairLip,px,py)) continue;
                        if (poisoned(px,py)) ++toxic;
                        else ++free;
                    }
                }
                return free;
            };
            // Relocate a dry boss only when at least one third of the on-deck
            // samples are flooded and a move restores four or more positions.
            unsigned toxic=0;
            unsigned const open=pools.empty() ? 0 : lanes(bx,by,toxic);
            bool const wet=poisoned(bx,by);
            if (!wet && (!toxic || 3*toxic<open+toxic))
            {
                if (s.poolTank==id) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                s.poolTank=0;
                return false;
            }
            auto safePull=[&](Point const& center,Point const& seat) {
                if (!InsideDeck(StairLip,seat.x,seat.y) || !InsideDeck(StairLip,center.x,center.y)
                    || !clear(center.x,center.y,center.z) || !clear(seat.x,seat.y,seat.z)
                    || crowded(seat.x,seat.y)) return false;
                for (auto const& zone:pools)
                    if (std::hypot(center.x-zone.x,center.y-zone.y)<=hazard::Reach(zone)+spread::BossCarryTolerance)
                        return false;
                return true;
            };
            auto covered=[&](Point const& seat) {
                for (unsigned h:s.healers)
                    if (Player* p=Member(bot,h); p && !p->HasCharmer() && p->GetDistance2d(seat.x,seat.y)<=36.f
                        && p->IsWithinLOS(seat.x,seat.y,seat.z+bot->GetCollisionHeight())) return true;
                return false;
            };
            unsigned blocked=0;
            if (s.poolTank!=id || !safePull(s.poolCenter,s.poolSeat)
                || (!wet && (!covered(s.poolSeat) || lanes(s.poolCenter.x,s.poolCenter.y,blocked)<open+4)))
            {
                s.poolTank=0;
                struct Shooter { float x,y,range; };
                std::vector<Shooter> shooters;
                for (unsigned who:s.ranged)
                    if (Player* p=Member(bot,who); p && !p->HasCharmer() && p->GetPlayerbotAI()
                        && !poisoned(p->GetPositionX(),p->GetPositionY()))
                        shooters.push_back({p->GetPositionX(),p->GetPositionY(),WaterRange(p)});
                float const bearing=std::atan2(y-by,x-bx);
                float const reach=boss->GetCombinedCombatReach(bot,true);
                // Prefer healer coverage first, then avoid losing firing positions.
                int quality=-1;
                float best=1e9f;
                for (float distance:{6.f,10.f,16.f,24.f,32.f,GuardRadius})
                {
                    for (unsigned n=0;n<16;++n)
                    {
                        float const a=bearing+Tau*n/16.f,dx=std::cos(a),dy=std::sin(a);
                        Point c{bx+distance*dx,by+distance*dy,Z};
                        Point t{c.x+reach*dx,c.y+reach*dy,Z};
                        float cost=std::hypot(t.x-x,t.y-y);
                        if (!InsideDeck(StairLip,t.x,t.y) || (quality==3 && cost>=best)) continue;
                        unsigned const free=lanes(c.x,c.y,blocked);
                        if (!wet && free<open+4) continue;
                        cost+=2.f*(32-free);
                        for (auto const& p:shooters)
                            if (std::hypot(c.x-p.x,c.y-p.y)>p.range) cost+=2.f;
                        if (quality==3 && cost>=best) continue;
                        if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,c.x,c.y,c.z)
                            || !partypos::TerrainOK(bot->GetMap(),Z+2.f,t.x,t.y,t.z)
                            || !safePull(c,t)) continue;
                        bool const support=covered(t);
                        if (!support && !wet) continue;
                        int const rank=(support ? 2 : 0)+(free>=open ? 1 : 0);
                        if (rank<quality || (rank==quality && cost>=best)) continue;
                        quality=rank;
                        s.poolTank=id;
                        s.poolCenter=c;
                        s.poolSeat=t;
                        best=cost;
                    }
                    if (quality==3 && best<=distance) break;
                }
            }
            if (!s.poolTank) return false;
            encounterposition::FixedBossPoint point;
            point.boss=boss;
            point.center=s.poolCenter;
            point.seat=s.poolSeat;
            point.requireThreatLead=false;
            point.steerHazards=true;
            encounterposition::DriveBossToPoint(ai,bot,point,MovementOwner::BossMechanic,s.carryAt,s.carryLogAt);
            return false;
        }
        if (!danger && !tank && !healer && !s.kites.empty())
        {
            auto* walker=s.Get(bot,s.Assignment(id)->strider);
            if (s.SnowDuty(id) && SustainBlizzard(ai,s,walker)) return true;
            if (id==s.reliefMage && s.kites.size()==1 && TakeSnow(ai,s,walker)) return true;
        }
        if (!danger && bot->IsNonMeleeSpellCasted(false)) return false;
        float angle=std::atan2(y-cy,x-cx), radius=std::hypot(x-cx,y-cy);
        Player* patient=nullptr;
        bool dedicated=false;
        if (healer) HealDuty(bot,patient,dedicated);
        // A healer who just escaped on another flank must not run back
        // through Entangle for a seat. Release only our own return route;
        // the healing layer may still move to reach a patient.
        if (s.phase==3 && healer && spread && !danger && !charged
            && radius<=(innerShaman ? 22.f : 25.f)
            && (!patient || (bot->IsWithinDistInMap(patient,36.f) && bot->IsWithinLOSInMap(patient))))
        {
            if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
            return false;
        }
        Unit* focus=nullptr;
        if (tank)
        {
            // An off-tank must not return through the raid while carrying
            // Static Charge. Prefer the middle ring even when fleeing a neighbour.
            if (addTank && (charged || crowded(x,y)))
            {
                if (charged && !danger && radius>=10.f && radius<=15.f)
                {
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    return false;
                }
                auto isolated=[&](float px,float py,float pz) {
                    return !crowded(px,py) && clear(px,py,pz) && !CrossesElite(bot,s,{px,py,pz});
                };
                Point exit{};
                if (partypos::FindNearestCombatPosition(bot,boss,10.f,15.f,
                    exit.x,exit.y,exit.z,false,false,false,false,false,isolated))
                    return EscapeStarted(bot,Move(bot,exit,.5f));
                if (charged && !danger) return false;
            }
            // Pick up loose adds before bringing them to the live boss position.
            if (!danger)
            {
                std::vector<Unit*> targets;
                TankTargets(bot,targets);
                // Stay available for an immediate taunt after leaving a pool.
                if (targets.empty() && addTank && bot->CanReachWithMeleeAttack(boss))
                    return false;
                for (Unit* c:targets)
                    if (c->GetVictim()!=bot)
                    {
                        uint32 const spell=State::TauntSpell(bot);
                        if (c!=boss && bot->IsSpellReady(spell) && ai->CanCastSpell(spell,c,EFFECT_MASK_ALL)
                            && ai->CastSpell(spell,c)) return true;
                        if (!bot->CanReachWithMeleeAttack(c)) return Approach(bot,c,2.f);
                        return false;
                    }
                if (mt && radius<15.f && x<X-4.f && bot->CanReachWithMeleeAttack(boss)) return false;
            }
            if (mt)
            {
                angle=Tau*.5f;
                radius=10.f;
            }
            else
            {
                // Stand on separate flanks opposite the main tank. Pull through
                // the boss first when an elite is still outside the cleave pack.
                Player* main=Member(bot,s.BossTank(bot));
                float const away=main ? std::atan2(cy-main->GetPositionY(),cx-main->GetPositionX()) : 0.f;
                angle=away+(id==s.collector ? -1.1f : 1.1f);
                radius=4.f;
                for (ObjectGuid guid:s.nearby)
                    if (Creature* elite=s.Get(bot,guid); elite && elite->GetEntry()==Elite && elite->IsAlive()
                        && elite->GetVictim()==bot && elite->GetDistance2d(cx,cy)>8.f)
                    {
                        angle=std::atan2(cy-elite->GetPositionY(),cx-elite->GetPositionX());
                        break;
                    }
            }
        }
        else if (charged)
        {
            if (!danger) return !healer && ai->IsMelee(bot);
            // A free point on the far side of the room may require crossing
            // Entangle. Search from the carrier and check the route before moving.
            Point exit{};
            auto isolated=[&](float px,float py,float pz) {
                return !crowded(px,py) && clear(px,py,pz) && !CrossesElite(bot,s,{px,py,pz});
            };
            if (partypos::FindNearestCombatPosition(bot,boss,clearance+1.6f,38.f,
                exit.x,exit.y,exit.z,false,false,false,false,false,isolated))
            {
                return EscapeStarted(bot,Move(bot,exit,.5f));
            }
            radius=32.f;
        }
        else if (auto it=s.finalAngle.find(id); it!=s.finalAngle.end())
        {
            focus=healer ? nullptr : Focus(bot,false);
            // Once a ranged attacker has a safe firing position, retire the
            // previous return path and keep lower-priority moves from restarting it.
            if (s.phase==3 && !danger && focus && (focus->GetEntry()==Boss || focus->GetEntry()==Sporebat) && !ai->IsMelee(bot)
                && (!innerShaman || radius<=22.f) && bot->IsWithinDistInMap(focus,WaterRange(bot))
                && bot->IsWithinLOSInMap(focus))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            if (!danger && focus && (IsElemental(focus) || (s.phase==3 && (focus->GetEntry()==Strider || focus->GetEntry()==Elite)
                && bot->IsWithinDistInMap(focus,WaterRange(bot)) && bot->IsWithinLOSInMap(focus)))) return false;
            if (s.phase==2 && !s.kites.empty())
            {
                // Stay on the firing side of the chase. Do not cross the
                // arena to match a seat while the last strider is alive.
                if (radius>=RootClearance+1.6f && radius<=29.f
                    && (!focus || (bot->IsWithinDistInMap(focus,WaterRange(bot)) && bot->IsWithinLOSInMap(focus)))) return false;
            }
            // After a dodge, regain range on this side. Assigned angles
            // still govern the transition and healer coverage.
            else if (s.phase!=3 || healer || ai->IsMelee(bot)) angle=it->second;
            radius=innerShaman ? 19.f : healer ? 22.f
                : bot->getClass()==CLASS_HUNTER ? 30.f : 28.f;
            if (!danger && partypos::ReachedPoint2d(bot,cx+radius*std::cos(angle),cy+radius*std::sin(angle),3.f)
                && (!focus || (bot->IsWithinDistInMap(focus,WaterRange(bot)) && bot->IsWithinLOSInMap(focus)))) return false;
        }
        else if (!danger) return false;
        if (danger && !charged)
        {
            angle=std::atan2(y-cy,x-cx);
            radius=std::clamp(std::hypot(x-cx,y-cy),innerShaman ? 19.f : spread ? 22.f : 8.f,28.f);
        }
        float const range=focus ? WaterRange(bot) : 0.f;
        float best=1e9f;
        Point goal{};
        for (float turn:{0.f,.4f,-.4f,.8f,-.8f,1.2f,-1.2f,1.6f,-1.6f,2.f,-2.f,2.4f,-2.4f,2.8f,-2.8f,3.14f})
            for (float r:{radius,std::max(6.f,radius-6.f),std::min(29.f,radius+6.f)})
            {
                if ((spread && r<clearance+1.6f) || (addTank && !danger && r>6.f)) continue;
                Point p=Ring(angle+turn,r);
                p.x+=cx-X;
                p.y+=cy-Y;
                float const score=danger ? std::hypot(x-p.x,y-p.y) : radius*std::abs(turn)+std::abs(r-radius);
                if (score>=best || (danger && partypos::ReachedPoint2d(bot,p.x,p.y,1.6f))
                    || ((!tank || addTank) && crowded(p.x,p.y))
                    || (s.phase==2 && !ClearRelay(bot,s,p))
                    || (!tank && CrossesElite(bot,s,p))
                    || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z) || !clear(p.x,p.y,p.z)) continue;
                if (!danger && patient && (patient->GetDistance2d(p.x,p.y)>36.f
                    || !patient->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight()))) continue;
                if (!danger && focus && (focus->GetDistance2d(p.x,p.y)>range
                    || !focus->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight()))) continue;
                best=score;
                goal=p;
            }
        if (best==1e9f || partypos::ReachedPoint2d(bot,goal.x,goal.y,1.6f)) return false;
        bool const moved=Advance(bot,goal);
        return danger ? EscapeStarted(bot,moved) : moved;
    }


    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (!bot || !bot->IsAlive() || bot->isRealPlayer()) return false;
        auto s=Active(bot);
        if (!s) return false;
        auto* boss=s->Get(bot,s->boss);
        unsigned const id=bot->GetGUIDLow();
        bool tank=PlayerbotAI::IsTank(bot);
        bool const healer=PlayerbotAI::IsHeal(bot);
        auto it=s->angle.find(id);
        if (s->phase==3 && (!bot->HasAura(ToxicSpores) || bot->HasAura(Entangle))
            && FreeFromSpores(ai)) return true;
        bool const wrath=s->phase==2 && !bot->GetItemByEntry(Core) && GuardWrath(ai,*s);
        bool const slowed=s->phase>=2 && !s->kites.empty() && !bot->GetItemByEntry(Core) && BridgeSlow(ai,*s);
        if ((s->phase==3 || (s->phase==2 && !bot->GetItemByEntry(Core))) && !s->kites.empty()
            && ai->CanMove() && !ai->IsJumping() && GiveWay(bot,*s))
        {
            s->Ready(bot,false);
            return true;
        }
        if (slowed || wrath) return true;
        if (s->phase==2 && CoreDuty(bot,*s)) return true;
        if (tank && s->phase!=2 && CoverTank(ai,*s,boss)) return true;
        if (s->phase==2 && bot->GetItemByEntry(Core)) return false;
        // A loose elite can face the raid before the pickup. A firing
        // position check alone misses healers and the Blizzard channel.
        if ((s->phase==2 || (s->phase==3 && !tank)) && ai->CanMove() && !ai->IsJumping()
            && !bot->GetItemByEntry(Core))
            for (auto guid:s->nearby)
            {
                Creature* elite=s->Get(bot,guid);
                if (!elite || elite->GetEntry()!=Elite || !elite->IsAlive() || !elite->GetVictim()
                    || (tank && (elite->GetVictim()==bot
                        || (id==s->collector && s->pickups[guid]==id)))
                    || !elite->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                // Move towards the pickup before the elite passes the tank.
                // Cap each step on the victim's side of the projected approach.
                bool const hunted=!tank && s->phase==2 && elite->GetVictim()==bot;
                float const lead=hunted ? ChaseLead(elite,bot) : 0.f;
                float const reach=bot->GetCombinedCombatReach(elite,true);
                bool const urgent=hunted && elite->GetDistance(bot)<=lead+reach;
                if (hunted && lead>0.f && (urgent || !bot->IsNonMeleeSpellCasted(false)))
                {
                    auto const owner=s->pickups.find(guid);
                    Player* pickup=owner==s->pickups.end() ? nullptr : Member(bot,owner->second);
                    if (pickup && !pickup->CanReachWithMeleeAttack(elite))
                    {
                        float const axis=bot->GetAngle(pickup);
                        float const distance=std::hypot(pickup->GetPositionX()-bot->GetPositionX(),
                            pickup->GetPositionY()-bot->GetPositionY());
                        LanePoint const from=XY(bot),mob=XY(elite);
                        float const space=std::min(lead+reach,std::hypot(mob.x-from.x,mob.y-from.y));
                        for (float turn:{0.f,.8f,-.8f,1.4f,-1.4f})
                        {
                            float const step=std::min(lead,distance*std::cos(turn));
                            Point p{from.x+step*std::cos(axis+turn),from.y+step*std::sin(axis+turn),bot->GetPositionZ()};
                            if (partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)
                                || pullback::SegmentDistance(mob,from,{p.x,p.y,0.f})+.01f<space
                                || !partypos::TerrainOK(bot->GetMap(),p.z+2.f,p.x,p.y,p.z)
                                || !ClearRelay(bot,*s,p) || CrossesElite(bot,*s,p)) continue;
                            if (Advance(bot,p)) return EscapeStarted(bot,true);
                        }
                    }
                }
                if (!urgent && !EliteUnsafe(bot,*s,elite,bot->GetPositionX(),bot->GetPositionY())) continue;
                if (EliteLane(bot,*s,elite,bot->GetPositionX(),bot->GetPositionY()))
                {
                    float const heading=elite->GetAngle(elite->GetVictim());
                    float const side=std::sin(elite->GetAngle(bot)-heading)>=0.f ? 1.f : -1.f;
                    for (float sign:{side,-side})
                    {
                        float const step=bot->GetCombinedCombatReach(elite,true)+2.f;
                        Point p{bot->GetPositionX()-sign*step*std::sin(heading),
                            bot->GetPositionY()+sign*step*std::cos(heading),bot->GetPositionZ()};
                        if (!partypos::TerrainOK(bot->GetMap(),p.z+2.f,p.x,p.y,p.z)
                            || CrossesElite(bot,*s,p) || !ClearRelay(bot,*s,p)) continue;
                        if (Advance(bot,p)) return EscapeStarted(bot,true);
                    }
                }
                float const away=elite->GetAngle(bot);
                for (float turn:{0.f,.8f,-.8f,1.57f,-1.57f})
                {
                    Point p{bot->GetPositionX()+8.f*std::cos(away+turn),
                            bot->GetPositionY()+8.f*std::sin(away+turn),bot->GetPositionZ()};
                    if (!partypos::TerrainOK(bot->GetMap(),p.z+2.f,p.x,p.y,p.z)
                        || CrossesElite(bot,*s,p) || !ClearRelay(bot,*s,p)) continue;
                    return EscapeStarted(bot,Advance(bot,p));
                }
            }
        if (!ai->CanMove() || ai->IsJumping()) return false;
        if (s->phase==3) return FinalPost(ai,*s,tank,healer);
        if (s->phase==1 && bot->HasAura(StaticCharge) && boss->GetVictim()!=bot)
        {
            // Separate from players, even when the carrier is already on the outer ring.
            if (!ChargeCrowded(bot,true,bot->GetPositionX(),bot->GetPositionY(),10.f))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return !healer && ai->IsMelee(bot);
            }
            Point exit{};
            auto isolated=[&](float px,float py,float) {
                return InsideDeck(StairLip,px,py) && !ChargeCrowded(bot,true,px,py,12.f);
            };
            if (partypos::FindNearestCombatPosition(bot,boss,8.f,38.f,
                exit.x,exit.y,exit.z,false,false,false,false,false,isolated))
            {
                Point const origin{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                if (!EscapeStarted(bot,Move(bot,exit,.5f))) return false;
                // Repeated escapes keep the first departure point. Melee and tanks resume pursuit.
                if (!tank && (healer || !ai->IsMelee(bot)))
                    s->chargeOrigins.emplace(id,origin);
                return true;
            }
            return false;
        }
        if (s->phase==1 && !bot->HasAura(StaticCharge))
        {
            auto const saved=s->chargeOrigins.find(id);
            if (saved!=s->chargeOrigins.end())
            {
                Point const p=saved->second;
                Unit* anchor=healer ? boss->GetVictim() : boss;
                if (!tank && boss->GetVictim()!=bot && anchor && anchor->IsAlive()
                    && !partypos::ReachedPoint2d(bot,p.x,p.y,1.6f)
                    && InsideDeck(StairLip,p.x,p.y) && !ChargeCrowded(bot,false,p.x,p.y,12.f))
                {
                    float const reach=partypos::UsableCombatCenterRange(bot,anchor,
                        healer ? partypos::ROLE_HEALER : partypos::ROLE_RANGED);
                    float const d2=anchor->GetDistance(p.x,p.y,p.z,DIST_CALC_NONE);
                    float const minimum=bot->getClass()==CLASS_HUNTER
                        ? partypos::HunterMinimumShotCenterRange(bot,anchor) : 0.f;
                    if (d2<=reach*reach && d2>=minimum*minimum && partypos::SlotHasLosTo(anchor,bot,p.x,p.y,p.z))
                    {
                        // Finish the current cast. A rejected return releases normal positioning.
                        if (bot->IsNonMeleeSpellCasted(false,false,true)) return false;
                        if (Move(bot,p)) return true;
                    }
                }
                s->chargeOrigins.erase(saved);
            }
        }
        if (s->phase==2 && bot->HasAura(StaticCharge) && boss->GetVictim()!=bot)
        {
            float angle=std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X);
            if (Move(bot,Ring(angle,38.f))) return true;
            return it==s->angle.end();
        }
        if (s->phase!=2)
        {
            if (tank && !bot->CanReachWithMeleeAttack(boss))
            {
                if (Approach(bot,boss,1.5f))
                {
                    dpsfsm::TickTankMovingInstants(ai,true);
                    return true;
                }
            }
            // The relief paladin can be in melee without an offensive victim.
            // Keep Wisdom on the engaged boss across the P1 tank swaps.
            if (s->phase==1 && id==s->collector && boss->GetVictim() && bot->CanReachWithMeleeAttack(boss)
                && !bot->HasAura(StaticCharge) && !paladinaura::JudgementUp(boss,true)
                && !ai->SkillIssuedThisTick() && !bot->HasGCD(nullptr) && !bot->IsNonMeleeSpellCasted(false)
                && bot->IsSpellReady(20271))
            {
                uint32 const seal=ai->GetAiObjectContext()->GetValue<uint32>("spell id","seal of wisdom")->Get();
                if (seal && bot->HasAura(seal))
                {
                    botmove::Face(bot,boss);
                    if (ai->CanCastSpell(20271,boss,EFFECT_MASK_ALL) && ai->CastSpell(20271,boss)) return true;
                }
                else if (seal && bot->IsSpellReady(seal) && ai->CanCastSpell(seal,bot,EFFECT_MASK_ALL)
                    && ai->CastSpell(seal,bot)) return true;
            }
            // P1 has no assigned firing ring. Keep normal range and healing movement.
            return false;
        }
        Point dodge{};
        if (LightningPost(bot,boss,*s,dodge))
        {
            if (partypos::ReachedPoint2d(bot,dodge.x,dodge.y,.6f)) return false;
            return EscapeStarted(bot,Move(bot,dodge,.6f));
        }
        // Leave the handoff clear before the next elite faces the raid.
        // Core duty and immediate escapes take precedence over normal posts.
        if (!tank && (healer || !ai->IsMelee(bot)) && !bot->IsNonMeleeSpellCasted(false)
            && id!=s->relay && id!=s->looter && bot->GetDistance2d(X,Y,DIST_CALC_NONE)<EliteStackRadius*EliteStackRadius)
        {
            float const a=boss->GetAngle(bot);
            for (float offset:{0.f,.52f,-.52f,1.05f,-1.05f,1.57f,-1.57f})
            {
                Point p=Ring(a+offset,RaidRadius);
                if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                    || CrossesElite(bot,*s,p) || !ClearRelay(bot,*s,p)) continue;
                return Advance(bot,p);
            }
        }
        // On phase entry the raid can still be at the door. Only the inner
        // team needs to come in; release positioning as soon as pickups begin.
        if (s->pickups.empty() && s->kites.empty() && bot->GetDistance2d(X,Y)>PlatformRadius
            && !s->Guard(id) && !s->Inner(id) && !Chosen(*s,id) && id!=s->looter && id!=s->coreTank
            && (id==s->collector || (it!=s->angle.end() && !FieldPatient(bot,*s))))
        {
            Point const entry=id==s->collector ? Ring(0.f,0.f) : Ring(it->second,12.f);
            if (!bot->IsNonMeleeSpellCasted(false) && Advance(bot,entry)) return true;
        }
        if (id==s->coreTank)
        {
            // Once the last core is at the pillar, bring the stair tank
            // back before threat resets. Keep both elite tanks on their adds.
            if (s->FinalCoreReady(bot)
                && (s->announced || s->UntilFinalOpen(WorldTimer::getMSTime())<=8000u)
                && !s->HoldingElite(bot,bot))
            {
                if (bot->CanReachWithMeleeAttack(boss) && bot->IsWithinLOSInMap(boss))
                {
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    botmove::Face(bot,boss);
                    return true;
                }
                Point const post=Ring(boss->GetAngle(bot),3.f);
                if (ClearRelay(bot,*s,post) && !CrossesElite(bot,*s,post))
                {
                    Advance(bot,post);
                    return true;
                }
            }
            if (id==s->looter)
                if (auto* poison=s->Get(bot,s->tainted); poison && poison->IsAlive())
                {
                    if (!bot->CanReachWithMeleeAttack(poison)) return RunToCore(bot,*s,poison);
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    if (bot->CanAttack(poison) && bot->IsWithinLOSInMap(poison))
                    {
                        botmove::Face(bot,poison);
                        bot->Attack(poison,true);
                        return false; // Allow the tank rotation on this assignment only.
                    }
                    return true;
                }
            if (Creature* water=AssistWater(bot,*s,true))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                botmove::Face(bot,water);
                bot->Attack(water,true);
                return false;
            }
            // Stay on this stair's upper lip after passing. The return
            // assignment in CoreDuty takes precedence over assisting here.
            bool const passed=s->carrier && s->carrier!=id;
            Point const staging=Ring(std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X),passed ? 22.f : 0.f);
            if ((passed ? !partypos::ReachedPoint2d(bot,staging.x,staging.y,1.6f)
                        : bot->GetDistance2d(X,Y)>PlatformRadius) && ClearRelay(bot,*s,staging)
                && !CrossesElite(bot,*s,staging)) return Advance(bot,staging);
            return true;
        }
        if (tank)
        {
            Player* pal=Member(bot,s->collector);
            Point stack{boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()};
            bool holding=false, assignedElite=false;
            for (auto guid:s->nearby)
            {
                auto* c=s->Get(bot,guid);
                if (!c || c->GetEntry()!=Elite || !c->IsAlive()) continue;
                Unit* victim=c->GetVictim();
                if (victim==bot) holding=true;
                if (s->pickups[guid]!=id) continue;
                assignedElite=true;
                // A forced victim during Righteous Defense is not a secure pickup.
                if (victim==bot && (bot!=pal || !c->HasAura(31790))) continue;
                if (bot!=pal)
                {
                    if (bot->getClass()==CLASS_DRUID)
                        for (uint32 spell:{6795u,16979u})
                            if (bot->IsSpellReady(spell) && ai->CanCastSpell(spell,c,EFFECT_MASK_ALL)
                                && ai->CastSpell(spell,c)) return true;
                    if (!bot->CanReachWithMeleeAttack(c)) return Approach(bot,c,2.f);
                    continue;
                }
                if (bot->IsNonMeleeSpellCasted(false)) return true;
                if (victim && victim!=bot)
                {
                    // Prepare the damaging judgement while the bear still
                    // holds aggro, not during the short forced attack.
                    if (victim==Member(bot,s->interceptTank))
                    {
                        uint32 const seal=ai->GetAiObjectContext()->GetValue<uint32>("spell id","seal of righteousness")->Get();
                        if (seal && !bot->HasAura(seal) && bot->IsSpellReady(seal)
                            && ai->CanCastSpell(seal,bot,EFFECT_MASK_ALL) && ai->CastSpell(seal,bot)) return true;
                    }
                    static char const* const trace=std::getenv("PB_TACTIC_TRACE");
                    bool const audit=sPlayerbotAIConfig.simMode && trace && *trace=='1';
                    bool const front=audit && bot->HasInArc(c);
                    bool const ready=bot->IsSpellReady(31789);
                    SpellCastResult check=SPELL_FAILED_DONT_REPORT;
                    // As in PalTaunt, target the attacker. Righteous Defense
                    // resolves its friendly victim via implied targeting.
                    bool const allowed=ready && ai->CanCastSpell(31789,c,EFFECT_MASK_ALL,true,nullptr,false,false,false,&check);
                    if (allowed && ai->CastSpell(31789,c))
                    {
                        sLog.outString("[VASHJ] pickup=%u from=%s to=%s",c->GetGUIDLow(),victim->GetName(),bot->GetName());
                        if (!bot->CanReachWithMeleeAttack(c)) Approach(bot,c,2.f);
                        return true;
                    }
                    if (audit)
                    {
                        uint32 const stamp=WorldTimer::getMSTime();
                        uint32& last=s->pickupLogAt[guid];
                        if (!last || WorldTimer::getMSTimeDiff(last,stamp)>=3000)
                        {
                            last=stamp;
                            sLog.outString("[VASHJ] inst=%u elite=%u from=%s to=%s 31789 blocked=%s check=%d known=%d gcd=%d issued=%d frontBefore=%d dist=%.2f",
                                bot->GetInstanceId(),c->GetGUIDLow(),victim->GetName(),bot->GetName(),
                                !ready?"not-ready":!allowed?"precheck":"cast",ready?int(check):-1,
                                ai->HasSpell(31789),bot->HasGCD(nullptr),ai->SkillIssuedThisTick(),front,bot->GetDistance(c));
                        }
                    }
                }

                // Build threat during the taunt, before dragging the elite back.
                bool const melee=bot->CanReachWithMeleeAttack(c);
                if (!ai->SkillIssuedThisTick() && !bot->HasGCD(nullptr))
                {
                    auto spell=[&](char const* name) {
                        return ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                    };
                    auto hit=[&](uint32 ability) {
                        if (!ability || !bot->IsSpellReady(ability) || !ai->CanCastSpell(ability,c,EFFECT_MASK_ALL)) return false;
                        botmove::Face(bot,c);
                        return ai->CastSpell(ability,c);
                    };
                    uint32 const seal=spell("seal of righteousness");
                    bool const righteous=seal && bot->HasAura(seal);
                    bool const judged=righteous && hit(20271);
                    if (!judged && !melee && hit(spell("avenger's shield"))) return true;
                    if (!righteous && seal && bot->IsSpellReady(seal) && ai->CanCastSpell(seal,bot,EFFECT_MASK_ALL))
                        ai->CastSpell(seal,bot);
                }
                if (!melee) return Approach(bot,c,2.f) || ai->SkillIssuedThisTick();
                return ai->SkillIssuedThisTick(); // Allow the normal melee rotation at contact.
            }
            // Prefer the inner stack, but keep a local post on either
            // side of the generators until the route back is clear.
            float stackTolerance=EliteStackRadius;
            if (holding)
            {
                Player* carrier=Member(bot,s->carrier);
                if (carrier==bot || (carrier && !carrier->GetItemByEntry(Core))) carrier=nullptr;
                if (carrier) stackTolerance=4.f;
                auto clear=[&](Point const& p) {
                    if (!ClearRelay(bot,*s,p) || CrossesElite(bot,*s,p)) return false;
                    if (!carrier) return true;
                    if (carrier->GetDistance2d(p.x,p.y)<14.f) return false;
                    for (auto guid:s->nearby)
                        if (auto* c=s->Get(bot,guid); c && c->IsAlive() && c->GetEntry()==Elite && c->GetVictim()==bot)
                            if (pullback::SegmentDistance(XY(carrier),XY(c),{p.x,p.y,0.f})
                                <std::min(14.f,carrier->GetDistance2d(c->GetPositionX(),c->GetPositionY()))-.1f) return false;
                    return true;
                };
                Point const here{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
                if (partypos::ReachedPoint2d(bot,X,Y,EliteStackRadius) && clear(here))
                    stack=here;
                else if (!clear(stack))
                {
                    stackTolerance=1.6f;
                    if (partypos::ReachedPoint2d(bot,X,Y,GuardRadius) && clear(here))
                        stack=here;
                    else
                    {
                        float const axis=std::atan2(here.y-Y,here.x-X);
                        float best=0.f;
                        for (float radius:{18.f,27.f,36.f,GuardRadius})
                            for (float turn:{0.f,.6f,-.6f,1.2f,-1.2f})
                            {
                                Point p=Ring(axis+turn,radius);
                                float const travel=std::hypot(p.x-here.x,p.y-here.y);
                                if ((best>0.f && travel>=best) || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                                    || !clear(p)) continue;
                                best=travel;
                                stack=p;
                            }
                        if (best<=0.f)
                        {
                            botmove::StopOwned(bot,MovementOwner::BossMechanic);
                            return false;
                        }
                    }
                }
            }
            if (holding && !partypos::ReachedPoint2d(bot,stack.x,stack.y,stackTolerance))
            {
                if (Move(bot,stack,stackTolerance)) dpsfsm::TickTankMovingInstants(ai,true);
                return true;
            }
            // Random entrance. Stage centrally near the next wave,
            // without pulling a held elite away from the stack.
            uint32 const elapsed=WorldTimer::getMSTimeDiff(s->eliteAt,WorldTimer::getMSTime());
            if ((bot==pal || id==s->interceptTank) && id!=s->coreTank
                && !assignedElite && !holding && !bot->HasAura(StaticCharge)
                && elapsed>=41000 && elapsed<49000)
            {
                Point const post=Ring(0.f,0.f);
                if (!partypos::ReachedPoint2d(bot,post.x,post.y,1.6f))
                {
                    if (CrossesElite(bot,*s,post) || !ClearRelay(bot,*s,post)) return false;
                    return Advance(bot,post);
                }
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return true;
            }
        }
        bool const snowScout=id==s->slowMage || id==s->reliefMage;
        if (snowScout && s->kites.empty() && !s->Guard(id) && id!=s->looter
            && !bot->HasAura(StaticCharge) && !bot->GetItemByEntry(Core) && id!=s->relay)
        {
            uint32 const elapsed=WorldTimer::getMSTimeDiff(s->waveAt,WorldTimer::getMSTime());
            if (elapsed>=41000u && elapsed<68000u)
            {
                // Cover opposite halves before the random entrance is known.
                // The stair lip may be blocked by the elite pack.
                float const side=id==s->slowMage ? 0.f : Tau*.5f;
                for (float offset:{0.f,.55f,-.55f,1.f,-1.f})
                {
                    // Stage nearer the centre so either flank can reach the stair lip.
                    Point post=Ring(side+offset,PlatformRadius);
                    if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,post.x,post.y,post.z)
                        || CrossesElite(bot,*s,post)) continue;
                    if (partypos::ReachedPoint2d(bot,post.x,post.y,1.6f)) break;
                    if (bot->IsNonMeleeSpellCasted(false)) return true;
                    if (Advance(bot,post)) return true;
                }
                if (elapsed>=56000 && elapsed<63000) return true;
                // Keep firing at reachable elites until the first Blizzard.
                Unit* elite=Focus(bot,false);
                return !elite || !bot->IsWithinDistInMap(elite,30.f)
                    || !bot->IsWithinLOSInMap(elite);
            }
        }
        auto guard=std::find(s->guards.begin(),s->guards.end(),id);
        Unit* target=(!tank && !healer) ? Focus(bot,ai->IsMelee(bot)) : nullptr;
        // Stage during the final core hold. Never delay the opener or
        // withdraw the stair guards, interceptors or their field healers.
        if (s->finalCarrier && s->finalCarrier==s->carrier
            && !tank && s->finalAngle.count(id) && !s->Guard(id) && !s->Inner(id)
            && s->Available(bot) && !Chosen(*s,id) && !FieldPatient(bot,*s)
            && (s->kites.empty() || healer || (target && target->GetEntry()==Strider))
            && (!target || !IsElemental(target)))
        {
            Player* holder=Member(bot,s->finalCarrier);
            Player* patient=nullptr;
            bool dedicated=false;
            if (holder && holder->GetItemByEntry(Core)
                && (!healer || !HealDuty(bot,patient,dedicated) || !dedicated))
            {
                if (FinalPost(ai,*s,false,healer)) return true;
                if (healer || !target || (bot->IsWithinDistInMap(target,WaterRange(bot))
                    && bot->IsWithinLOSInMap(target))) return false;
            }
        }
        auto* duty=s->Assignment(id);
        Creature* walker=duty ? s->Get(bot,duty->strider) : nullptr;
        // On first sight send the closer prepared mage, even outside cast
        // range. Once the owner can cast, TakeSnow controls mana rotation.
        if (id==s->reliefMage && s->kites.size()==1 && walker && walker->IsAlive() && walker->IsInCombat()
            && s->Available(bot) && ChaseRoom(walker,XY(bot))>=StriderSpace(bot,walker) && bot->HasSpell(10)
            && walker->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true))
        {
            Player* owner=Member(bot,s->slowMage);
            auto const* snow=sSpellTemplate.LookupEntry<SpellEntry>(10u);
            if (owner && (!owner->IsWithinDistInMap(walker,37.f) || !owner->IsWithinLOSInMap(walker))
                && !owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL)
                && (bot->GetDistance(walker)+8.f<owner->GetDistance(walker)
                    || (!owner->IsWithinLOSInMap(walker) && bot->IsWithinDistInMap(walker,37.f)
                        && bot->IsWithinLOSInMap(walker)))
                && snow && bot->GetPower(POWER_MANA)>=Spell::CalculatePowerCost(snow,bot))
                std::swap(s->slowMage,s->reliefMage);
        }
        if (id==s->reliefMage && s->kites.size()==1 && TakeSnow(ai,*s,walker)) return true;
        if (s->SnowDuty(id) && walker && walker->IsAlive()) target=walker;
        if (s->SnowDuty(id) && SustainBlizzard(ai,*s,walker)) return true;
        Creature* tainted=Chosen(*s,id) ? s->Get(bot,s->tainted) : nullptr;
        bool const water=target && target->GetEntry()==Enchanted;
        if (id==s->looter && target && target->GetEntry()==Tainted && ai->IsMelee(bot))
            return !bot->CanReachWithMeleeAttack(target) && RunToCore(bot,*s,target);
        // Spend only a free instant on platform water. Preserve the main target and movement.
        if (!water && !tainted && !tank && !healer && (!target || target->GetEntry()!=Tainted)
            && !ai->SkillIssuedThisTick() && !bot->HasGCD(nullptr) && !bot->IsNonMeleeSpellCasted(false,false,true))
        {
            if (Creature* add=AssistWater(bot,*s,ai->IsMelee(bot),true))
            {
                auto hit=[&](char const* name) {
                    uint32 const spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                    if (!spell || !bot->IsSpellReady(spell) || !ai->CanCastSpell(spell,add,EFFECT_MASK_ALL)) return false;
                    botmove::Face(bot,add);
                    return ai->CastSpell(spell,add);
                };
                switch (bot->getClass())
                {
                    case CLASS_WARLOCK: if (hit("shadowburn")) return true; break;
                    case CLASS_SHAMAN: if (hit("earth shock") || hit("frost shock")) return true; break;
                    case CLASS_MAGE: if (hit("fire blast") || hit("ice lance")) return true; break;
                    case CLASS_HUNTER: if (hit("arcane shot")) return true; break;
                }
            }
        }
        bool const urgentWater=water && target->GetDistance2d(X,Y)<=PlatformRadius;
        if (water && !tank && ai->IsMelee(bot))
        {
            if (bot->CanReachWithMeleeAttack(target)) return false;
            Point const step{target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()};
            if (ClearRelay(bot,*s,step)) Advance(bot,step);
            else botmove::Hold(bot,MovementOwner::BossMechanic);
            return true;
        }
        // GiveWay has already handled actual danger. Do not run to a
        // different post while a platform water is in shooting range.
        if (urgentWater || (water && s->Inner(id)) || (target && target->GetEntry()==Tainted && !tainted))
        {
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        // Take a flank before drawing threat. Do not interrupt a shot or
        // displace guards, interceptors, relay players or the Blizzard caster.
        if (walker && target==walker && walker->IsAlive() && !tank && !healer && !ai->IsMelee(bot)
            && guard==s->guards.end() && !s->Inner(id) && !tainted && s->Available(bot)
            && bot->GetDistance2d(X,Y)<GuardLaneRadius && walker->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
            && ai->CanMove() && !bot->IsNonMeleeSpellCasted(false)
            && CloseStriderRange(bot,*s,walker,partypos::RangedRotationRange(bot,30.f))) return true;
        // Move during the first slow setup, but leave damage admission to Focus.
        if (walker && walker->IsAlive() && walker->IsInCombat()
            && !tank && !healer && !ai->IsMelee(bot) && guard==s->guards.end() && !s->Inner(id)
            && !water && !tainted && s->Available(bot) && (!target || (duty->onDeck && target->GetEntry()==Elite))
            && !walker->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)
            && walker->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
            && ai->CanMove() && !bot->IsNonMeleeSpellCasted(false))
        {
            float const reach=partypos::RangedRotationRange(bot,30.f);
            if ((!bot->IsWithinDistInMap(walker,reach) || !bot->IsWithinLOSInMap(walker))
                && CloseStriderRange(bot,*s,walker,reach)) return true;
        }
        if (bot->getClass()==CLASS_HUNTER && std::any_of(s->kites.begin(),s->kites.end(),[&](auto const& k) {
            auto* add=s->Get(bot,k.strider);
            return add && add->IsAlive() && add->GetVictim()==bot;
        }))
        {
            // GiveWay already ran. Do not resume a downhill guard route mid-chase.
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        if (guard!=s->guards.end() && (!tainted || !tainted->IsAlive()))
        {
            bool sidestep;
            size_t const slot=guard-s->guards.begin();
            Point corner=GuardPost(bot,*s,slot,sidestep);
            // A later spawn already in range must not pin a hunter on
            // the wrong side of a stair while an older water walks past.
            bool const intercept=!sidestep && (!water || bot->getClass()==CLASS_HUNTER)
                && WaterShotPost(bot,*s,slot,corner,water ? target : nullptr);
            // Do not chain ordinary shots from a distant poison or dodge post.
            bool const returning=!sidestep && !intercept && bot->getClass()==CLASS_HUNTER
                && !partypos::ReachedPoint2d(bot,corner.x,corner.y,HunterPostRadius);
            if (water && !intercept && !returning)
            {
                if (SpreadCorruption(ai,*s,target)) return true;
                if (bot->IsWithinDistInMap(target,WaterRange(bot)) && bot->IsWithinLOSInMap(target))
                {
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    return false;
                }
            }
            // GiveWay owns emergencies. Before an ordinary reset check the
            // leg, not just the destination, and keep firing from safety.
            if (!partypos::ReachedPoint2d(bot,corner.x,corner.y,1.6f))
            {
                if (!ClearRelay(bot,*s,corner))
                {
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    return false;
                }
                s->Ready(bot,false);
                if (Advance(bot,corner)) return true;
            }
        }
        if (water) return false;
        if (auto* mob=tainted;mob && mob->IsAlive())
        {
            // Release an obsolete Auto Shot only when the new shot or
            // the approach is ready. A rejected path must not cancel a cast.
            auto releaseOldShot=[&] {
                if (Spell* repeat=bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL);
                    repeat && repeat->m_targets.getUnitTargetGuid()!=mob->GetObjectGuid())
                    bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            };
            // The supporting shaman reaches the stair with only a few
            // seconds left. Shock before spending the global on new totems.
            if (id==s->taintedSupport && bot->getClass()==CLASS_SHAMAN && bot->IsWithinDistInMap(mob,20.f)
                && !ai->SkillIssuedThisTick() && !bot->HasGCD(nullptr) && !bot->IsNonMeleeSpellCasted(false))
            {
                botmove::Face(bot,mob);
                for (char const* shock:{"earth shock","frost shock"})
                    if (ai->CanCastSpell(shock,mob,EFFECT_MASK_ALL) && ai->CastSpell(shock,mob)) return true;
            }
            float const reach=WaterRange(bot);
            if (bot->IsWithinDistInMap(mob,reach) && bot->IsWithinLOSInMap(mob))
            {
                releaseOldShot();
                if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return false;
            }
            // The stair approach is connected to the matching post. Stop
            // on the first frame with range and line of sight.
            float const radius=73.f;
            Point p=Ring(std::atan2(mob->GetPositionY()-Y,mob->GetPositionX()-X),radius);
            if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) return false;
            // Hunters need a firing line, not an exact stop on the stair.
            // Advance on the admitted path and recheck range and LOS each tick.
            if (!FindWaterShot(bot,*s,mob,p) && !ClearRelay(bot,*s,p))
            {
                if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return true;
            }
            bool const moved=Advance(bot,p);
            if (moved && !bot->movespline->Finalized()) releaseOldShot();
            return EscapeStarted(bot,moved);
        }
        // Hold the current firing position through the cast. Repeated short
        // corrections otherwise interrupt the same spell on every attempt.
        // GiveWay has already handled any real approach.
        bool const holdShot=walker && target==walker && bot->getClass()==CLASS_WARLOCK
            && walker->IsAlive() && bot->IsWithinDistInMap(walker,partypos::RangedRotationRange(bot,30.f))
            && bot->IsWithinLOSInMap(walker) && !CrossesElite(bot,*s,{bot->GetPositionX(),bot->GetPositionY(),Z});
        if (holdShot) botmove::Hold(bot,MovementOwner::Mechanic);
        if (bot->IsNonMeleeSpellCasted(false)) return false;
        uint32 const now=WorldTimer::getMSTime();
        if ((!s->stunAt || WorldTimer::getMSTimeDiff(s->stunAt,now)>800) && !bot->HasGCD(nullptr))
            for (ObjectGuid guid:s->nearby)
            {
                Creature* c=s->Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Strider || !s->OnDeck(c) || c->HasAuraType(SPELL_AURA_MOD_STUN)) continue;
                if (HunterBelowLip(bot) && c->GetVictim()!=bot) continue;
                // Do not interrupt the Blizzard channel to cast a net.
                if (!s->SnowDuty(id) && !healer && !tank && !bot->isRealPlayer()
                    && bot->GetSkillValue(SKILL_TAILORING)>=300 && !c->HasAuraType(SPELL_AURA_MOD_ROOT)
                    && c->GetVictim() && bot->IsWithinLOSInMap(c) && TailoringNet(ai).Throw(bot,c))
                {
                    s->stunAt=now;
                    return true;
                }
                uint32 spell=bot->getClass()==CLASS_PALADIN ? 10308 : bot->getClass()==CLASS_WARLOCK ? 30414 :
                    bot->getClass()==CLASS_HUNTER ? 19577 :
                    bot->getClass()==CLASS_DRUID && tank ? 8983 : 0;
                if (!spell || !bot->HasSpell(spell) || !bot->IsSpellReady(spell) || bot->GetDistance(c)>30.f) continue;
                bool cast=false;
                if (spell==19577)
                {
                    Pet* pet=bot->GetPet();
                    if (pet && pet->GetVictim()==c && pet->IsWithinDistInMap(c,7.f))
                        cast=ai->CanCastSpell(spell,bot,EFFECT_MASK_ALL) && ai->CastSpell(spell,bot);
                }
                else if (spell==30414)
                    cast=ai->CastSpell(spell,c->GetPositionX(),c->GetPositionY(),c->GetPositionZ());
                else if (bot->IsWithinDistInMap(c,10.f))
                {
                    botmove::Face(bot,c);
                    cast=ai->CanCastSpell(spell,c,EFFECT_MASK_ALL) && ai->CastSpell(spell,c);
                }

                if (cast)
                {
                    s->stunAt=now;
                    sLog.outString("[VASHJ] control=%u by=%s",spell,bot->GetName());
                    return true;
                }
            }
        if (holdShot || it==s->angle.end()) return false;
        Point raid=RaidPost(bot,*s,id);
        if (s->Inner(id) && !water && s->Available(bot) && (!target || target->GetEntry()!=Tainted))
        {
            Point intercept;
            if (InterceptPost(bot,*s,intercept))
            {
                if (partypos::ReachedPoint2d(bot,intercept.x,intercept.y,1.6f)) return false;
                return Advance(bot,intercept);
            }
        }
        if (s->Inner(id) && bot->GetDistance2d(X,Y)>PlatformRadius && SafeRaidReturn(bot,*s,raid))
            return Advance(bot,raid);
        if (s->Inner(id) && !target && SafeRaidReturn(bot,*s,raid))
            return Move(bot,raid,1.f);
        if (!healer && !ai->IsMelee(bot) && guard==s->guards.end()
            && !s->SnowDuty(id) && target
            && (target->GetEntry()==Strider || target->GetEntry()==Elite))
        {
            float const d=bot->GetDistance(target);
            // Fire from the current side whenever possible. Only pick a
            // new firing angle to restore range, LOS or cleave clearance.
            float const reach=partypos::RangedRotationRange(bot,30.f);
            if (d<=reach && bot->IsWithinLOSInMap(target)
                && !CrossesElite(bot,*s,{bot->GetPositionX(),bot->GetPositionY(),Z}))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            if (target->GetEntry()==Strider && !s->Inner(id))
                return s->Available(bot) && !Chosen(*s,id) && CloseStriderRange(bot,*s,target,reach);
            if (CrossesElite(bot,*s,raid))
            {
                float const angle=std::atan2(raid.y-Y,raid.x-X);
                for (float offset:{0.f,.52f,-.52f,1.05f,-1.05f,1.57f,-1.57f})
                {
                    if (s->Inner(id) && std::abs(offset)>1.05f) break;
                    Point const side=Ring(angle+offset,12.f);
                    float const range=target->GetDistance2d(side.x,side.y);
                    if ((target->GetEntry()==Strider && range<15.f) || (!s->Inner(id) && range>29.f && range>=d)
                        || !ClearRelay(bot,*s,side) || CrossesElite(bot,*s,side)) continue;
                    return Move(bot,side,1.f);
                }
            }
        }
        if (healer)
        {
            // GiveWay and lightning already ran. Heal a critical field
            // partner in reach before chasing the next escort position.
            if (Player* patient=FieldPatient(bot,*s); patient && patient->GetHealthPercent()<50.f
                && bot->IsWithinDistInMap(patient,35.f) && bot->IsWithinLOSInMap(patient))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            // Returning from the stairs can cross the strider between safe
            // endpoints. Heal in place until the same corridor as a relay is clear.
            if (!SafeRaidReturn(bot,*s,raid))
            {
                if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return false;
            }
            return Move(bot,raid,1.f);
        }
        if (guard!=s->guards.end()) return false;
        // After a tainted kill the support assignment is already gone. Check
        // the return leg before moving back through a live chase, even when
        // both ends are clear. Keep shooting from the outside while it passes.
        if (!s->kites.empty() && !s->SnowDuty(id) && !SafeRaidReturn(bot,*s,raid))
        {
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        if (target && target->GetEntry()!=Strider)
        {
            if (bot->IsWithinDistInMap(target,29.f) && bot->IsWithinLOSInMap(target)) return false;
            return Approach(bot,target,24.f);
        }
        return false;
    }
}
