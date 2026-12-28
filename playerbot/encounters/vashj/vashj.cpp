#include "playerbot/CombatResourcePolicy.h"
#include "playerbot/CombatCooldowns.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BotMovement.h"
#include "playerbot/HazardModel.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PartySupply.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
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
#include "Entities/Pet.h"
#include "playerbot/HunterMisdirection.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace ai::vashj
{
    namespace
    {
        constexpr unsigned Enchanted=21958, Tainted=22009, Elite=22055, Strider=22056;
        constexpr unsigned StaticCharge=38280, Barrier=38112, Core=31088, Spores=22207;
        constexpr unsigned ForkedLightning=38145;
        constexpr unsigned Panic=38258;
        constexpr float X=29.83f, Y=-923.27f, Z=42.9f;
        constexpr float PlatformRadius=27.f;
        // Map 548: top of the stairs, outside the inner water interception ring.
        constexpr float StairLip=58.f;
        constexpr float KiteRadius=30.f, GuardRadius=46.f;
        constexpr float Tau=6.2831853f;
        using Point = spread::Point;

        constexpr size_t Sectors=4;

        size_t Sector(Unit const* mob)
        {
            float a=std::atan2(mob->GetPositionY()-Y,mob->GetPositionX()-X);
            if (a<0.f) a+=Tau;
            // Each observed lane spans both sides of a cardinal axis.
            // Split at the diagonals so a wave has one hunter per lane.
            return size_t(a*Sectors/Tau+.5f)%Sectors;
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

        bool Advance(Player* bot,Point const& goal,char const** reason=nullptr)
        {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            return encounterposition::MoveToPoint(bot,goal,{},nullptr,1.6f,false,reason,spread::RouteEnd::Advance);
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
        std::vector<ObjectGuid> nearby;
        ObjectGuid corpse, tainted;
        unsigned collector=0, interceptTank=0, coreTank=0, standby=0, slowMage=0, reliefMage=0, taintedHunter=0, taintedSupport=0;
        unsigned lightningTarget=0;
        bool raidDodges=false;
        std::map<unsigned,Point> lightningPosts;
        struct Kite
        {
            ObjectGuid strider;
            unsigned kiter=0, redirect=0;
            Point post{};
            bool circling=false, acquired=false, narrow=false, onDeck=false;
            uint32 logAt=0;
        };
        std::vector<Kite> kites;
        std::vector<unsigned> lookouts;
        uint32 waveAt=0, eliteAt=0;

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

        bool Kiting(unsigned id) const
        {
            if (kites.empty()) return id==standby;
            return std::any_of(kites.begin(),kites.end(),[id](Kite const& k) { return k.kiter==id; });
        }

        bool KiteHealer(unsigned id) const
        {
            return phase==2 && !kites.empty() && kites.front().kiter && healers.size()>2 && healers[2]==id;
        }

        // Keep damage on the oldest. Give the second mage the new
        // approach while the first channel is still needed.
        Kite* Assignment(unsigned id)
        {
            if (id==reliefMage && kites.size()>1) return &kites.back();
            for (auto& k:kites)
                if (k.kiter==id || k.redirect==id) return &k;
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
        unsigned relayOption=0;
        std::vector<unsigned> blockedRelays;
        float relayDistance=0.f;

        void RejectRoute(unsigned id)
        {
            blockedRelays.push_back(id);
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
            return id!=slowMage && id!=looter && id!=relay && !Kiting(id)
                && std::find(inner.begin(),inner.end(),id)!=inner.end();
        }

        bool Available(Player* player,bool guardShot=false) const
        {
            if (!player || player->HasAura(Panic) || player->HasAura(StaticCharge)) return false;
            unsigned const id=player->GetGUIDLow();
            return !SnowDuty(id) && (id!=relay || (guardShot && player->getClass()==CLASS_HUNTER)) && id!=looter && !Kiting(id)
                && ((guardShot && id==carrier) || !player->GetItemByEntry(Core));
        }

        Creature* Get(Player* bot,ObjectGuid guid) const
        {
            return guid ? bot->GetMap()->GetAnyTypeCreature(guid) : nullptr;
        }

        unsigned BossTank(Player* bot) const
        {
            for (unsigned id:{main,coreTank,collector})
                if (Member(bot,id)) return id;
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
                phase=next;
                if (phase==2) waveAt=eliteAt=now;
                sLog.outString("[VASHJ] phase=%u hp=%.1f",phase,lady->GetHealthPercent());
            }
            if (phase==1) return;
            CreatureList list;
            GetCreatureListWithEntryInGrid(list,lady,{Enchanted,Elite,Strider,Spores},120.f);
            if (phase==2) GetCreatureListWithEntryInGrid(list,lady,Tainted,120.f);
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
                        auto& pickup=pickups[c->GetObjectGuid()];
                        Player* pal=Member(bot,collector);
                        if (phase==3)
                        {
                            // Keep the existing pack. The freed runner takes the
                            // pickup bear's add as that bear reacquires Vashj.
                            unsigned const mt=BossTank(bot);
                            bool const keep=pal && collector!=mt && (c->GetVictim()==pal || pickup==collector);
                            if (!keep && coreTank!=mt && Member(bot,coreTank)) pickup=coreTank;
                            else pickup=pal && collector!=mt ? collector : mt;
                            continue;
                        }
                        // P2 ownership survives temporary aggro changes. Split live
                        // elites by workload, then by distance to the new arrival.
                        if (!Member(bot,pickup))
                        {
                            pickup=0;
                            std::pair<unsigned,float> best{~0u,0.f};
                            for (unsigned id:tanks)
                                if (Player* t=Member(bot,id);t && id!=coreTank)
                                {
                                    unsigned count=0;
                                    for (auto const& prior:pickups)
                                        if (prior.second==id)
                                            if (auto* other=Get(bot,prior.first);other && other->IsAlive()) ++count;
                                    auto score=std::make_pair(count,t->GetDistance(c));
                                    if (score<best) {best=score; pickup=id;}
                                }
                            if (pickup) sLog.outString("[VASHJ] elite=%u owner=%u",c->GetGUIDLow(),pickup);
                        }
                    }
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
            if (phase==2 && (!Member(bot,slowMage) || !Member(bot,reliefMage)))
            {
                Player* mage=Member(bot,slowMage);
                Player* partner=nullptr;
                for (unsigned id:ranged)
                {
                    Player* p=Member(bot,id);
                    if (!p || p->getClass()!=CLASS_MAGE || Guard(id) || p->isRealPlayer() || !p->HasSpell(10)
                        || !encountercombat::HasImprovedBlizzard(p) || id==relay || id==looter
                        || Kiting(id) || p->GetItemByEntry(Core)) continue;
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
            // Reserve a ranged kiter before assigning the first tainted team.
            if (kites.empty() && !Member(bot,standby))
                for (unsigned id:ranged)
                    if (Player* p=Member(bot,id);p && !Guard(id) && p->getClass()==CLASS_WARLOCK && id!=relay && id!=looter
                        && !p->GetItemByEntry(Core)) { standby=id;break; }
            for (auto& k:kites)
            {
                // A slowed strider can change hands before the assigned runner hits it.
                // Require real threat before assigning the new chase.
                Creature* walker=Get(bot,k.strider);
                if (!walker || !walker->IsAlive()) continue;
                // Observe the arrival once. Kiting back across the lip must not
                // disable attacks, interrupt Blizzard or release the assigned runner.
                if (!k.onDeck && walker->GetDistance2d(X,Y)<=StairLip)
                {
                    k.onDeck=true;
                    sLog.outString("[VASHJ] strider=%u on-deck",walker->GetGUIDLow());
                }
                Player* current=Member(bot,k.kiter);
                Unit* victim=walker->GetVictim();
                if (!k.acquired && current && victim==current && walker->getThreatManager().getThreat(current)>0.f)
                {
                    k.acquired=true;
                    sLog.outString("[VASHJ] pickup=%u by=%s",walker->GetGUIDLow(),current->GetName());
                }
                if (victim && victim!=current && victim->IsPlayer()
                    && (k.acquired || (current && walker->IsInCombat() && walker->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)))
                    && std::find(ranged.begin(),ranged.end(),victim->GetGUIDLow())!=ranged.end())
                {
                    // A kill can switch targets before or just after the next
                    // group scan. Keep the confirmed pickup through that gap.
                    unsigned const other=victim->GetGUIDLow();
                    Player* nextKiter=Member(bot,other);
                    if (nextKiter && nextKiter->GetPlayerbotAI() && !nextKiter->isRealPlayer()
                        && other!=slowMage && other!=reliefMage && !Inner(other) && !Guard(other) && !Kiting(other) && other!=looter && other!=relay && !nextKiter->GetItemByEntry(Core)
                        && (!current || walker->getThreatManager().getThreat(nextKiter)>walker->getThreatManager().getThreat(current)))
                    {
                        k.kiter=other;
                        k.acquired=true;
                        k.redirect=0;
                        k.circling=false;
                        sLog.outString("[VASHJ] strider=%u kite=%s overtook=%s",walker->GetGUIDLow(),
                            nextKiter->GetName(),current ? current->GetName() : "fallen");
                        continue;
                    }
                }
                if (current) continue;
                k.acquired=false;
                k.redirect=0;
                k.circling=false;
                {
                    float best=1000.f;
                    k.kiter=0;
                    for (unsigned id:ranged)
                    {
                        Player* p=Member(bot,id);
                        if (!p || !p->GetPlayerbotAI() || !p->GetPlayerbotAI()->IsRanged(p)
                            || Kiting(id) || Inner(id) || id==slowMage || id==reliefMage || id==relay || id==looter || p->GetItemByEntry(Core)
                            || std::find(guards.begin(),guards.end(),id)!=guards.end()) continue;
                        float score=p->GetDistance(walker)+(p->getClass()==CLASS_WARLOCK ? 0.f : 500.f);
                        if (score<best) {best=score;k.kiter=id;}
                    }
                    if (Player* p=Member(bot,k.kiter))
                        sLog.outString("[VASHJ] strider=%u kite=%s",walker->GetGUIDLow(),p->GetName());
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
                    if (!Guard(id) && id!=slowMage && id!=reliefMage && !Kiting(id) && Member(bot,id))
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
                        if (!p || id==slowMage || id==reliefMage || Guard(id) || Kiting(id)
                            || std::find(inner.begin(),inner.end(),id)!=inner.end()) continue;
                        if (pass==0 && p->getClass()!=CLASS_PRIEST) continue;
                        if (pass==1 && p->getClass()!=CLASS_SHAMAN && p->getClass()!=CLASS_MAGE) continue;
                        inner.push_back(id);
                        sLog.outString("[VASHJ] inner-water=%s",p->GetName());
                    }
                if (runners.empty()) runners=inner;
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
                        if (Player* p=Member(bot,id);Available(p) && p->getClass()!=CLASS_HUNTER)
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
            if (Available(current)) return;
            Creature* mob=Get(bot,found);
            if (!mob) return;
            // Send the sector owner, or the nearest free guard if absent.
            // Other ranged stay on the strider instead of running down the stairs.
            Player* hunter=Member(bot,guards[Sector(mob)]);
            if (!Available(hunter))
            {
                hunter=nullptr;
                for (unsigned id:guards)
                    if (Player* p=Member(bot,id);Available(p) && (!hunter || mob->GetDistance(p)<mob->GetDistance(hunter)))
                        hunter=p;
            }
            // A brief panic on the stair must not send a distant guard
            // across the room. Hand off only to a hunter who can shoot now.
            if (current && current->HasAura(Panic) && (!hunter
                || !hunter->IsWithinDistInMap(mob,35.f) || !hunter->IsWithinLOSInMap(mob))) return;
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
            else if (r.member.healer) s->healers.push_back(id);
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
                if (r.member.classId==CLASS_WARLOCK) s->lookouts.push_back(id);
                if (r.member.classId==CLASS_HUNTER && s->guards.size()<Sectors) s->guards.push_back(id);
            }
        }
        // Keep a warlock free for the strider. A posted warlock must not
        // leave the stairs to scout the next spawn or run a core.
        while (s->guards.size()<Sectors && s->lookouts.size()>1)
        {
            s->guards.push_back(s->lookouts.front());
            s->lookouts.erase(s->lookouts.begin());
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
        // Keep hunters on one lamp arc even after casualties. Other
        // ranged spread over the remaining platform rim.
        std::vector<unsigned> hunters,casters;
        for (unsigned id:s->ranged)
        {
            auto* p=boss->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
            (p && p->getClass()==CLASS_HUNTER ? hunters : casters).push_back(id);
        }
        float const arc=hunters.empty() ? 0.f : casters.empty() ? 1.f : .25f;
        for (size_t i=0;i<hunters.size();++i)
            s->finalAngle[hunters[i]]=Tau*(.125f+arc*(i+.5f)/hunters.size());
        for (size_t i=0;i<casters.size();++i)
            s->finalAngle[casters[i]]=Tau*(.125f+arc+(1.f-arc)*(i+.5f)/casters.size());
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
            if (!s.kites.empty() && s.Kiting(id)) return false;
            return id && (id==s.taintedHunter || id==s.taintedSupport);
        }

        // Keep the raid just south of the boss and the elite stack north.
        // Do not aim from the exact centre: even a small step flips the cone.
        constexpr float GuardDegrees[Sectors]={0.f,90.f,192.f,271.f};

        using LanePoint = pullback::Point;

        LanePoint XY(Unit const* unit)
        {
            return {unit->GetPositionX(),unit->GetPositionY(),0.f};
        }

        // Share the near-flank turn with players yielding to the strider.
        float NextTurn(Unit* runner,Creature* walker)
        {
            float const a=std::atan2(runner->GetPositionY()-Y,runner->GetPositionX()-X);
            float const b=std::atan2(walker->GetPositionY()-Y,walker->GetPositionX()-X);
            float const turn=std::sin(a-b)>=0.f ? 1.f : -1.f;
            float const next=a+turn*.52f;
            // A pickup from the middle must not cut back across the raid.
            if (runner->GetDistance2d(X,Y)<PlatformRadius && std::cos(next-b)<std::cos(.94f))
                return b+turn*.94f;
            return next;
        }

        // Follow the actual victim after a threat swap. A planned post
        // belongs only to the assigned kiter.
        float ChaseRoom(Creature* c,State::Kite const& k,LanePoint const& p)
        {
            Unit* victim=c->GetVictim();
            if (!victim || !victim->IsPlayer()) return 1000.f;
            Point const next=victim->GetGUIDLow()==k.kiter && k.circling && !partypos::ReachedPoint2d(victim,k.post.x,k.post.y,1.6f)
                ? k.post : Ring(NextTurn(victim,c),KiteRadius);
            return std::min(pullback::SegmentDistance(p,XY(c),XY(victim)),
                pullback::SegmentDistance(p,XY(c),{next.x,next.y,0.f}));
        }

        // Keep the three tank/kite healers. A quadrant healer also covers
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

        bool FieldPost(Player* bot,State const& s,Player* hunter,Point& post)
        {
            // The platform lip breaks healing LOS to the lower steps. Start
            // towards the visible tainted spawn before the first poison tick.
            Unit* aim=hunter;
            if (Chosen(s,hunter->GetGUIDLow()))
                if (auto* mob=s.Get(bot,s.tainted);mob && mob->IsAlive()) aim=mob;
            float const a=std::atan2(aim->GetPositionY()-Y,aim->GetPositionX()-X);
            bool const chasing=Chosen(s,hunter->GetGUIDLow());
            // For a stationary wounded guard, close only the missing range.
            // Stay on the inner side of the chase whenever LOS permits.
            if (!chasing && (PlayerbotAI::IsTank(hunter)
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
                    Point p=Ring(a,std::max(0.f,r-gap));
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
                if (ChaseRoom(c,k,end)<14.f || pullback::SegmentDistance(XY(c),XY(bot),end)<14.f)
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
            // Cover the whole inner ring, even opposite the raid.
            if (s.KiteHealer(id)) return Ring(Tau*.5f,2.f);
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
                            && ChaseRoom(c,k,{home.x,home.y,0.f})<14.f)
                            return Ring(a,9.f);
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
            if (PlayerbotAI::IsTank(p) || p->isRealPlayer() || id==s.looter || id==s.relay
                || p->GetItemByEntry(Core) || p->HasAura(StaticCharge) || s.KiteHealer(id) || FieldPatient(p,s)
                || std::find(s.guards.begin(),s.guards.end(),id)!=s.guards.end()
                || (!s.kites.empty() && (s.Kiting(id) || id==s.slowMage))) return true;
            if (Chosen(s,id))
                if (Creature* mob=s.Get(p,s.tainted);mob && mob->IsAlive()) return true;
            return false;
        }

        // Learned cleaves protect standing positions, but are intentionally
        // absent from global path obstacles. Check short central firing moves
        // against the live fronts without blocking a move out of a cleave.
        bool CrossesElite(Player* bot,State const& s,Point const& p)
        {
            float const x=bot->GetPositionX(),y=bot->GetPositionY();
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || c->GetEntry()!=Elite || !c->IsAlive() || !c->GetVictim()
                    || (s.phase==2 && c->GetVictim()==bot && PlayerbotAI::IsTank(bot))
                    || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                if (partypos::MeleeFrontUnsafe(bot,c,p.x,p.y)) return true;
                if (partypos::MeleeFrontUnsafe(bot,c,x,y)) continue;
                for (float f:{.25f,.5f,.75f})
                    if (partypos::MeleeFrontUnsafe(bot,c,x+(p.x-x)*f,y+(p.y-y)*f)) return true;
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
                        Point const side=Ring(a,6.f);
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
            if (!s.raidDodges)
            {
                if (it==s.lightningPosts.end()) return false;
                post=it->second;
                return true;
            }
            if (bot==marked || HasFieldDuty(bot,s)) return false;
            float const x=boss->GetPositionX(),y=boss->GetPositionY();
            float const facing=boss->GetOrientation(),bearing=boss->GetAngle(marked);
            auto unsafe=[&](float px,float py) {
                return quagmirran::Unsafe(px-x,py-y,0.f,radius,bot->GetCombatReach(),facing,bearing,cone,false);
            };
            if (it!=s.lightningPosts.end() && !unsafe(it->second.x,it->second.y))
            {
                post=it->second;
                return true;
            }
            if (!unsafe(bot->GetPositionX(),bot->GetPositionY())) return false;
            for (auto const& exit:quagmirran::SprayExits(bot->GetPositionX()-x,bot->GetPositionY()-y,
                facing,bearing,cone,radius,false,false,0.f,14.f))
            {
                post={x+exit.x,y+exit.y,Z};
                if (!partypos::TerrainOK(bot->GetMap(),bot->GetPositionZ()+2.f,post.x,post.y,post.z)) continue;
                if (CrossesElite(bot,s,post)) continue;
                s.lightningPosts[id]=post;
                return true;
            }
            return false;
        }

        bool CanRedirectHere(Player* bot,State const& s,Creature* walker)
        {
            return s.OnDeck(walker) && walker->IsAlive() && walker->IsInCombat() && !walker->IsIgnoringMisdirection()
                && bot->CanAttack(walker) && bot->IsWithinDistInMap(walker,35.f)
                && walker->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                && bot->IsWithinLOSInMap(walker,true);
        }

        Point GuardPost(Player* bot,State const& s,size_t slot,bool& sidestep)
        {
            // Stand between the incoming paths to avoid the hunter dead zone.
            // Keep both dodge posts outside the chase, including the north turn.
            float const a=Tau*GuardDegrees[slot]/360.f;
            float const step=slot==0 ? .5f : .44f;
            // Balance the weakest firing line across all 19 stair paths.
            constexpr float angles[]={-3.f,84.f,192.f,273.f};
            constexpr float radii[]={46.f,58.f,50.f,56.f};
            Point home=Ring(angles[slot]*Tau/360.f,radii[slot]);
            if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,home.x,home.y,home.z))
                home=Ring(a,58.f);
            // A lateral dodge must not also pull the hunter inward onto
            // the incoming strider. Keep the north stair's tested exits.
            float const outside=slot==0 ? GuardRadius : 58.f;
            Point const left=Ring(a-step,outside);
            Point const right=Ring(a+step,outside);
            float leftRoom=24.f*24.f,rightRoom=24.f*24.f;
            sidestep=false;
            for (auto const& duty:s.kites)
            {
                Creature* c=s.Get(bot,duty.strider);
                if (!c || !c->IsAlive() || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                if (ChaseRoom(c,duty,{home.x,home.y,0.f})>=14.f
                    && (c->GetDistance2d(X,Y,DIST_CALC_NONE)<=KiteRadius*KiteRadius
                        || c->GetDistance2d(home.x,home.y,DIST_CALC_NONE)>=24.f*24.f)) continue;
                sidestep=true;
                auto clearance=[&](Point const& p)
                {
                    float const lane=ChaseRoom(c,duty,{p.x,p.y,0.f});
                    return std::min(lane*lane,c->GetDistance2d(p.x,p.y,DIST_CALC_NONE));
                };
                leftRoom=std::min(leftRoom,clearance(left));
                rightRoom=std::min(rightRoom,clearance(right));
            }
            if (!sidestep) return home;
            // Stay on the near side when either post is clear. Chasing
            // a slightly better endpoint can cross the entire fear lane.
            if (leftRoom==rightRoom || std::min(leftRoom,rightRoom)>=18.f*18.f)
                return bot->GetDistance2d(left.x,left.y)<bot->GetDistance2d(right.x,right.y) ? left : right;
            return leftRoom>rightRoom ? left : right;
        }

        // Split the stairs between the two melee. Work from the outside
        // in and leave platform runners to the fixed ranged interceptors.
        Creature* StairWater(Player* bot,State const& s,size_t side)
        {
            Creature* pick=nullptr;
            float best=0.f;
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Enchanted || !bot->CanAttack(c)
                    || c->GetDistance2d(X,Y)<=PlatformRadius) continue;
                if (s.melee.size()>1 && Sector(c)/2!=side) continue;
                float const distance=bot->GetDistance(c);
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
                || (!s.kites.empty() && (s.Kiting(id) || s.SnowDuty(id))))) return nullptr;

            bool const hunter=bot->getClass()==CLASS_HUNTER;
            Creature* pick=nullptr;
            float best=PlatformRadius;
            for (auto guid:s.nearby)
            {
                Creature* c=s.Get(bot,guid);
                if (!c || !c->IsAlive() || !IsElemental(c)) continue;
                bool const poison=c->GetEntry()==Tainted;
                if (poison && (instantOnly || pick)) continue;
                float const r=c->GetDistance2d(X,Y);
                if (!poison && r>best) continue;
                if (melee ? !bot->CanReachWithMeleeAttack(c)
                    : !bot->IsWithinDistInMap(c,hunter ? 35.f : 30.f)
                        || (hunter && bot->IsWithinDistInMap(c,5.f))) continue;
                if (!bot->CanAttack(c) || !bot->IsWithinLOSInMap(c)) continue;
                pick=c;
                if (!poison) best=r;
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
            return state->phase == 1 && actor.Matches(Role::Damage) ? Window::Conserve : Window::Ordinary;

        if (target->GetEntry() != Enchanted) return Window::Ordinary;
        if (state->phase != 2 || target->GetDistance2d(X, Y) <= PlatformRadius) return Window::Urgent;

        // Only the posted hunter/mage economizes. A substitute intercepting a
        // leak, a kiter or a core runner cannot inherit a guard's restrictions.
        unsigned const id = bot->GetGUIDLow();
        if (state->Guard(id) && state->Available(bot, true)
            && (actor.Matches(Role::Damage, CLASS_HUNTER, {Spec::BeastMastery, Spec::Marksmanship, Spec::Survival})
                || actor.Matches(Role::Damage, CLASS_MAGE, {Spec::Arcane, Spec::Fire, Spec::Frost})))
            return Window::Conserve;
        return Window::Urgent;
    }

    void AppendStriderObstacles(Player* bot, std::vector<hazard::Hazard>& out)
    {
        // Use already observed striders, without refreshing assignments from
        // inside a route query. Panic is a periodic fear, not a damage aura.
        auto s=encountergroup::VashjState(bot);
        if (!s || s->phase!=2) return;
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
            zone.radius=11.f; // Panic pulse, before the shared route margin
            out.push_back(zone);
        }
    }

    bool MaintainFocusDots(Player* bot, Unit* focus, Unit* other)
    {
        if (!FreeStriderDamage(bot,focus)) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s || !s->Available(bot) || Chosen(*s,bot->GetGUIDLow())) return false;
        if (!other) return true;
        // Keep one secondary elite per caster. Never start a chain of
        // secondary DoTs before landing damage on the primary.
        if (focus->getThreatManager().getThreat(bot)<=0.f) return false;
        for (auto guid:s->nearby)
            if (auto* add=s->Get(bot,guid); add && add!=other && add->GetEntry()==Elite && add->IsAlive())
                for (auto* aura:add->GetAurasByType(SPELL_AURA_PERIODIC_DAMAGE))
                    if (aura->GetCasterGuid()==bot->GetObjectGuid()) return false;
        Unit* holder=other->GetVictim();
        return other->GetEntry()==Elite && holder && std::any_of(s->tanks.begin(),s->tanks.end(),
            [&](unsigned id) { return Member(bot,id)==holder; });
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
        if (!s || s->phase!=2) return false;
        unsigned const id=bot->GetGUIDLow();
        return id==s->slowMage || id==s->reliefMage;
    }

    bool FreeStriderDamage(Player* bot,Unit* target)
    {
        // Normal damage, secondary DoTs and burst share the live slow.
        // Pickup history belongs to the kite movement, not DPS admission.
        if (!bot || !target || target->GetEntry()!=Strider || !target->IsAlive()
            || !target->IsInCombat()) return false;
        auto s=encountergroup::VashjState(bot);
        if (!s || s->phase!=2) return false;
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
        if (!s || s->phase!=2 || !s->SnowDuty(bot->GetGUIDLow()) || s->kites.empty()) return false;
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
        if (!victim || victim==mage || !victim->IsAlive() || walker->IsStopped()
            || !walker->IsVisibleForOrDetect(mage,mage->GetCamera().GetBody(),true)) return false;
        float const a=walker->GetAngle(victim);
        // Once in reach, cover the current position as well as the next pulse.
        // A long projection misses a strider that switches victims mid-cast.
        float const cap=mage->GetDistance(walker,true,DIST_CALC_NONE)<=37.f*37.f ? 6.f : 16.f;
        float const lead=std::min({cap,2.f*walker->GetSpeed(MOVE_RUN),
            walker->GetDistance2d(victim->GetPositionX(),victim->GetPositionY())});
        if (lead<=0.f) return false;
        p={walker->GetPositionX()+lead*std::cos(a),walker->GetPositionY()+lead*std::sin(a),walker->GetPositionZ()};
        return partypos::TerrainOK(mage->GetMap(),p.z+2.f,p.x,p.y,p.z);
    }

    Creature* IncomingSnow(Player* mage,float x,float y,float z,float radius)
    {
        if (!mage || mage->GetMapId()!=MapId || radius<=0.f) return nullptr;
        auto s=encountergroup::VashjState(mage);
        if (!s || s->phase!=2 || !s->SnowDuty(mage->GetGUIDLow())) return nullptr;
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
        return Member(bot,s->kites.empty() ? s->standby : s->kites.front().kiter);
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

    bool OwnsPost(Player* bot)
    {
        auto s=Active(bot);
        if (!s) return false;
        unsigned const id=bot->GetGUIDLow();
        return s->angle.count(id) || (s->phase==2 && id==s->coreTank) || bot->HasAura(StaticCharge)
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
            for (auto guid:s->nearby)
                if (auto* c=s->Get(bot,guid); c && c->IsAlive() && c->GetEntry()==Elite)
                {
                    auto* addTank=Member(bot,slot==0 ? s->collector : slot==2 ? s->coreTank : 0);
                    if (addTank && c->GetVictim()==addTank) { tank=addTank; break; }
                }
            dedicated=tank && tank->GetHealth()<tank->GetMaxHealth();
            return true;
        }
        // Preserve both tank assignments. The first raid healer follows
        // the live handoff and can help the raid while the kiter is full.
        if (s->KiteHealer(*it))
        {
            tank=Member(bot,s->kites.front().kiter);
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
        tank=main ? Member(bot,s->main) : nullptr;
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
        if (s->phase==3)
        {
            unsigned const id=bot->GetGUIDLow();
            if (id==s->BossTank(bot)) out.push_back(s->Get(bot,s->boss));
            for (auto guid:s->nearby)
                if (auto* c=s->Get(bot,guid);c && c->IsAlive() && c->GetEntry()==Elite && s->pickups[guid]==id)
                    out.push_back(c);
            return true;
        }
        if (out.empty()) out.push_back(s->Get(bot,s->boss));
        return true;
    }

    bool BurnElites(Player* bot,Unit* target)
    {
        if (!target || target->GetEntry()!=Elite) return false;
        auto s=Active(bot);
        if (!s || s->phase<2) return false;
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
        if (!focus || !focus->IsAlive() || (focus->GetEntry()!=Strider && focus->GetEntry()!=Elite)) return nullptr;
        auto s=Active(bot);
        if (!s || s->phase<2 || (s->phase==2 && (!s->Available(bot) || Chosen(*s,bot->GetGUIDLow())))) return nullptr;
        auto tanked=[&](Unit* enemy) {
            return enemy->GetVictim() && std::any_of(s->tanks.begin(),s->tanks.end(),[&](unsigned id) {
                return Member(bot,id)==enemy->GetVictim();
            });
        };
        if (focus->GetEntry()==Strider)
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
            if ((s->HasDeckStrider() && bot->getClass()!=CLASS_WARLOCK)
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
                if (auto* urgent=AssistWater(bot,*s,melee)) return urgent;
                if (auto* water=WaterInReach(bot,*s,melee)) return water;
                Creature* lowest=nullptr;
                for (auto guid:s->nearby)
                    if (auto* c=s->Get(bot,guid); c && c->GetEntry()==Elite && c->IsAlive()
                        && bot->CanAttack(c) && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                        && (!lowest || c->GetHealth()<lowest->GetHealth())) lowest=c;
                if (lowest) return lowest;
            }
            return s->Get(bot,s->boss);
        }
        auto* duty=s->Assignment(bot->GetGUIDLow());
        Creature* walker=duty ? s->Get(bot,duty->strider) : nullptr;
        if (walker && !walker->IsAlive()) walker=nullptr;
        // The normal rotation must not start another Arcane Blast between
        // two Blizzard channels. Tick still moves this mage into cast range.
        if (walker && s->SnowDuty(bot->GetGUIDLow()) && AssignedBlizzardSlow(bot,walker)) return nullptr;
        if (walker && bot->GetGUIDLow()==duty->kiter)
            return FreeStriderDamage(bot,walker) ? walker : nullptr;
        // Once the stair hunter commits, let the interceptors cover ordinary water.
        if (Chosen(*s,bot->GetGUIDLow()) || bot->GetGUIDLow()==s->looter)
            if (auto* poison=s->Get(bot,s->tainted);poison && poison->IsAlive()) return poison;
        if (auto* urgent=AssistWater(bot,*s,melee)) return urgent;
        if (melee && !PlayerbotAI::IsTank(bot))
        {
            auto const slot=std::find(s->melee.begin(),s->melee.end(),bot->GetGUIDLow());
            if (slot!=s->melee.end() && slot-s->melee.begin()<2)
                return StairWater(bot,*s,size_t(slot-s->melee.begin()));
        }
        // A guard can still finish a reachable platform leak in its sector.
        // Keep its assignment for the next tick and never chase a distant water.
        Creature* water=WaterInReach(bot,*s,melee);
        if (water && water->GetDistance2d(X,Y)<=PlatformRadius) return water;
        if (water) return water;
        if (duty && duty->redirect==bot->GetGUIDLow() && bot->HasAura(34477))
            if (auto* kite=Member(bot,duty->kiter);kite && bot->getHostileRefManager().GetThreatRedirectionTarget()==kite)
                if (CanRedirectHere(bot,*s,walker)) return walker;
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
            if (c->GetEntry()==Elite && melee) score-=450.f;
            else if (c->GetEntry()==Strider && !melee && guard && c==walker && slowed && d<30.f)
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
        bool RelayPoint(Player* from,Player* to,Point end,Point& result,unsigned& option)
        {
            float x=from->GetPositionX(), y=from->GetPositionY();
            float d=std::hypot(end.x-x,end.y-y);
            float heading=std::atan2(end.y-y,end.x-x);
            unsigned index=0;
            for (float step:{37.f,32.f,27.f,22.f,17.f,12.f,7.f})
            {
                if (step==37.f ? d>step : step>=d) continue;
                for (float turn:{0.f,.32f,-.32f,.65f,-.65f,1.f,-1.f})
                {
                    if (step==37.f && turn!=0.f) break;
                    if (index++<option) continue;
                    Point p{x+std::min(d,step)*std::cos(heading+turn),
                        y+std::min(d,step)*std::sin(heading+turn),Z};
                    if (std::hypot(end.x-p.x,end.y-p.y)>=d-.1f
                        || !partypos::TerrainOK(from->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || std::hypot(std::hypot(p.x-x,p.y-y),p.z-from->GetPositionZ())>38.f
                        || !from->IsWithinLOS(p.x,p.y,p.z+to->GetCollisionHeight())) continue;
                    option=index;
                    result=p;
                    return true;
                }
            }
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

        bool LiveStrider(Player* bot,State const& s,uint32 now)
        {
            for (auto const& k:s.kites)
                if (auto* c=s.Get(bot,k.strider); c && c->IsAlive()) return true;
            // Cover a new spawn between scans. Elites and remaining water
            // are handled across the phase change; do not miss the gap.
            if (now!=s.scan)
                if (Creature* lady=s.Get(bot,s.boss))
                    return GetClosestCreatureWithEntry(lady,Strider,120.f)!=nullptr;
            return false;
        }

        bool ClearRelay(Player* receiver,State const& s,Point const& post)
        {
            // The landing can be safe on the stairs while the run from the
            // centre crosses Panic. Recheck the remaining leg as it moves.
            LanePoint const start=XY(receiver),end{post.x,post.y,0.f};
            for (auto const& k:s.kites)
            {
                Creature* c=s.Get(receiver,k.strider);
                if (!c || !c->IsAlive() || !c->IsVisibleForOrDetect(receiver,receiver->GetCamera().GetBody(),true)) continue;
                if (pullback::SegmentDistance(XY(c),start,end)<18.f) return false;
                for (float t:{.25f,.5f,.75f,1.f})
                    if (ChaseRoom(c,k,{start.x+t*(end.x-start.x),start.y+t*(end.y-start.y),0.f})<16.f)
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
            auto consider=[&](float angle,float radius,float limit) {
                Point p{walker->GetPositionX()+radius*std::cos(angle),walker->GetPositionY()+radius*std::sin(angle),Z};
                if (std::hypot(p.x-X,p.y-Y)>limit) return;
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
            // A shorter inside shot is valid if it clears the same chase lane.
            for (float angle:{toward,toward+.52f,toward-.52f,inward,inward+.52f,inward-.52f})
                consider(angle,gap,PlatformRadius);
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
            if (dodge) return !partypos::ReachedPoint2d(bot,post.x,post.y,1.6f);
            post=here;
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
                if (bot->IsNonMeleeSpellCasted(false,false,hunter)
                    || (s.itemAt && WorldTimer::getMSTimeDiff(s.itemAt,now)<600)) return true;
                GameObject* goal=nullptr;
                unsigned active=0;
                for (unsigned i=0;i<4;++i)
                    if (auto* go=Generator(bot,i))
                    {
                        ++active;
                        if (!goal || bot->GetDistance(go)<bot->GetDistance(goal)) goal=go;
                    }
                if (!goal) return true;
                if (goal->IsAtInteractDistance(bot) && goal->CanUseNow(bot))
                {
                    if (active==1 && LiveStrider(bot,s,now))
                        return PlayerbotAI::IsTank(bot) || !Focus(bot,bot->GetPlayerbotAI()->IsMelee(bot));
                    SpellCastTargets targets;
                    targets.setGOTarget(goal);
                    targets.m_targetMask=TARGET_FLAG_GAMEOBJECT;
                    s.itemAt=now;
                    if (hunter) bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                    bot->CastItemUseSpell(item,targets,0,1);
                    sLog.outString("[VASHJ] use=%u by=%s locked=%u",goal->GetEntry(),bot->GetName(),
                        unsigned(goal->HasFlag(GAMEOBJECT_FLAGS,GO_FLAG_NO_INTERACT)));
                    return true;
                }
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
                    // Prefer a legal inward throw now, even if another runner
                    // is still travelling to the nominal landing point.
                    auto ready=[&](Player* to) {
                        return to && to!=bot && !to->HasAura(Panic) && !to->HasAura(StaticCharge)
                            && bot->IsWithinDistInMap(to,39.f) && bot->IsWithinLOSInMap(to)
                            && AcceptsThrow(bot,to,item);
                    };
                    Player* next=nullptr;
                    float best=bot->GetDistance(goal);
                    auto immediate=[&](unsigned candidate) {
                        Player* other=Member(bot,candidate);
                        if (!s.Available(other) || other->getClass()==CLASS_HUNTER || candidate==s.reliefMage || s.Guard(candidate) || s.Kiting(candidate)
                            || candidate==s.slowMage || Chosen(s,candidate) || other->IsMoving()
                            || (s.Inner(candidate) && WaterInReach(other,s,false))
                            || other->GetDistance(goal)>=best || !ready(other)) return;
                        Point const at{other->GetPositionX(),other->GetPositionY(),other->GetPositionZ()};
                        if (!ClearRelay(other,s,at) || CrossesElite(other,s,at)) return;
                        next=other;
                        best=other->GetDistance(goal);
                    };
                    for (unsigned candidate:s.melee) immediate(candidate);
                    if (!next && s.coreTank)
                        if (Player* tank=Member(bot,s.coreTank); tank && tank->getAttackers().empty()
                            && tank->GetDistance2d(X,Y)<=PlatformRadius) immediate(s.coreTank);
                    // Preserve warlock uptime unless the relay would otherwise stall.
                    for (bool warlock:{false,true})
                    {
                        if (next) break;
                        for (unsigned candidate:s.ranged)
                            if (auto* p=Member(bot,candidate); p && (p->getClass()==CLASS_WARLOCK)==warlock)
                                immediate(candidate);
                    }
                    bool const parking=!next && s.coreTank && s.firstSender==s.coreTank && s.looter!=s.coreTank;
                    if (parking)
                    {
                        Player* tank=Member(bot,s.coreTank);
                        if (ready(tank) && tank->getAttackers().empty()
                            && ClearRelay(tank,s,{tank->GetPositionX(),tank->GetPositionY(),tank->GetPositionZ()}))
                            next=tank;
                    }
                    if (!next) return !WaterInReach(bot,s,false);
                    s.returnHunter=parking ? id : 0;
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
                // A runner caught in the strider's Panic cannot take the
                // core. Release the post so another caster can run it now.
                if (receiver && (receiver->HasAura(Panic) || (s.relay==s.coreTank
                    && (s.looter==s.coreTank || !receiver->getAttackers().empty()))))
                {
                    sLog.outString("[VASHJ] relay-unavailable=%s",receiver->GetName());
                    receiver=nullptr;
                    s.relay=0;
                    s.relayOption=0;
                }
                if (!receiver)
                {
                    // Rank recipients by distance to the nominal landing point.
                    float const distance=bot->GetDistance2d(goal->GetPositionX(),goal->GetPositionY());
                    float const fraction=distance<37.f ? 1.f : 32.f/distance;
                    Point p{bot->GetPositionX()+(goal->GetPositionX()-bot->GetPositionX())*fraction,
                        bot->GetPositionY()+(goal->GetPositionY()-bot->GetPositionY())*fraction, Z};
                    if (fraction==1.f) p=Station(goal);
                    float best=2000.f;
                    auto blocked=[&](unsigned who) {
                        return std::find(s.blockedRelays.begin(),s.blockedRelays.end(),who)!=s.blockedRelays.end();
                    };
                    // The sector hunter takes the first throw from below.
                    // The pickup can rejoin the chain after reaching the platform.
                    if (id==s.firstSender)
                    {
                        Player* guard=Member(bot,s.guards[Sector(bot)]);
                        Point move{};
                        if (s.Available(guard) && !blocked(guard->GetGUIDLow()) && CanReceiveCore(guard)
                            && !guard->IsMoving() && (guard->getClass()!=CLASS_HUNTER || s.hunterReady[guard->GetGUIDLow()])
                            && !HunterNeedsMove(guard,s,move)
                            && bot->IsWithinDistInMap(guard,39.f) && bot->IsWithinLOSInMap(guard)
                            && AcceptsThrow(bot,guard,item)) receiver=guard;
                    }
                    bool inPlace=false;
                    // Prefer platform melee, then the idle pickup tank. Never
                    // wait for a runner still outside or a tank holding adds.
                    if (!receiver)
                    {
                        auto consider=[&](unsigned candidate,bool runner)
                        {
                            Player* other=Member(bot,candidate);
                            if (runner && (!other || other->GetDistance2d(X,Y)>PlatformRadius
                                || (candidate==s.coreTank && (!other->getAttackers().empty() || id==s.firstSender))
                                || !ClearRelay(other,s,p) || CrossesElite(other,s,p))) return;
                            if (!other || other==bot || candidate==s.reliefMage || blocked(candidate) || !s.Available(other) || Chosen(s,candidate)
                                || (s.Inner(candidate) && WaterInReach(other,s,false))
                                || (other->getClass()==CLASS_HUNTER || s.Guard(candidate)) || !CanReceiveCore(other)) return;
                            // On the last leg prefer an immediate safe inward
                            // pass over waiting for a runner to reach a post.
                            if ((runner || active==1) && !s.relayOption && !other->IsMoving()
                                && other->GetDistance2d(goal->GetPositionX(),goal->GetPositionY())<distance
                                && bot->IsWithinDistInMap(other,39.f) && bot->IsWithinLOSInMap(other)
                                && AcceptsThrow(bot,other,item))
                            {
                                Point const at{other->GetPositionX(),other->GetPositionY(),other->GetPositionZ()};
                                if (ClearRelay(other,s,at) && !CrossesElite(other,s,at)
                                    && (!inPlace || other->GetDistance(goal)<receiver->GetDistance(goal)))
                                {
                                    receiver=other;
                                    inPlace=true;
                                }
                            }
                            if (inPlace) return;
                            // Within each tier prefer a free ranged player over an interceptor.
                            float const score=other->GetDistance2d(p.x,p.y)+(s.Inner(candidate) ? 1000.f : 0.f);
                            if (score<best) { best=score; receiver=other; }
                        };
                        for (unsigned candidate:s.melee) consider(candidate,true);
                        if (!receiver && s.coreTank) consider(s.coreTank,true);
                        for (bool warlock:{false,true})
                        {
                            if (receiver) break;
                            for (unsigned candidate:s.ranged)
                                if (auto* member=Member(bot,candidate); member && (member->getClass()==CLASS_WARLOCK)==warlock)
                                    consider(candidate,false);
                        }
                    }
                    if (!receiver)
                    {
                        // Retry earlier runners only after trying the other available teammates.
                        s.blockedRelays.clear();
                        s.itemAt=now;
                        return waitForRelay();
                    }
                    unsigned option=s.relayOption;
                    // Finish on the raid side if the same throw reaches it.
                    // Returning through the activated generator can trap a caster.
                    Point const inside=Station(goal,-2.6f);
                    unsigned direct=0;
                    if (inPlace || (id==s.firstSender && !receiver->IsMoving()
                        && (receiver->getClass()==CLASS_HUNTER || (!option
                            && receiver->GetDistance2d(goal->GetPositionX(),goal->GetPositionY())<distance))
                        && bot->IsWithinDistInMap(receiver,39.f) && bot->IsWithinLOSInMap(receiver)
                        && AcceptsThrow(bot,receiver,item)))
                        p={receiver->GetPositionX(),receiver->GetPositionY(),receiver->GetPositionZ()};
                    else if (!option && receiver->getClass()!=CLASS_HUNTER && !s.Guard(receiver->GetGUIDLow())
                        && std::hypot(inside.x-bot->GetPositionX(),inside.y-bot->GetPositionY())<=37.f
                        && RelayPoint(bot,receiver,inside,p,direct) && direct==1 && ClearRelay(receiver,s,p))
                        option=direct;
                    else if (!RelayPoint(bot,receiver,Station(goal),p,option))
                    {
                        s.RejectRoute(receiver->GetGUIDLow());
                        return waitForRelay();
                    }
                    // A hazardous first landing is not a reason to send
                    // every other runner to that same point.
                    while (!ClearRelay(receiver,s,p) || CrossesElite(receiver,s,p))
                    {
                        if (receiver->getClass()!=CLASS_HUNTER && !s.Guard(receiver->GetGUIDLow())
                            && RelayPoint(bot,receiver,Station(goal),p,option)) continue;
                        s.RejectRoute(receiver->GetGUIDLow());
                        return waitForRelay();
                    }
                    s.relayOption=option;
                    s.relayPost=p;
                    s.relayDistance=receiver->GetDistance2d(p.x,p.y);
                    s.relay=receiver->GetGUIDLow();
                    s.relayAt=now;
                    sLog.outString("[VASHJ] relay=%s from=%s %.1f %.1f to %.1f %.1f %.1f",receiver->GetName(),bot->GetName(),
                        bot->GetPositionX(),bot->GetPositionY(),p.x,p.y,p.z);
                }
                bool const arrived=partypos::ReachedPoint2d(receiver,s.relayPost.x,s.relayPost.y,1.f);
                Point move{};
                if (arrived && HunterNeedsMove(receiver,s,move))
                {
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
                    if (!ClearRelay(bot,s,s.relayPost) || CrossesElite(bot,s,s.relayPost))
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
                s.firstSender=id;
                s.corpse.Clear();
                s.tainted.Clear();
                s.looter=0;
            }
            return true;
        }

        // Use only the visible pursuit. A nearby ally already inside the
        // corridor is safe to leave behind, never to run back across.
        bool ClearLane(Player* bot,LanePoint const& start,Point const& post,float margin=14.f)
        {
            LanePoint const end{post.x,post.y,0.f};
            for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* p=ref->getSource();
                if (!p || p==bot || !p->IsAlive() || !p->IsInWorld() || p->IsGameMaster() || !bot->IsInMap(p)) continue;
                float const room=pullback::SegmentDistance(XY(p),start,end);
                if (room<margin && (p->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<margin*margin
                    || (room+.25f)*(room+.25f)<p->GetDistance2d(start.x,start.y,DIST_CALC_NONE))) return false;
            }
            return true;
        }

        bool OutsideRaid(LanePoint const& start,Point const& post)
        {
            float const floor=std::min(26.f,std::hypot(start.x-X,start.y-Y));
            return pullback::SegmentDistance({X,Y,0.f},start,{post.x,post.y,0.f})+.01f>=floor;
        }

        bool ClearLane(Player* bot,Creature* walker,Point const& post,float margin=14.f)
        {
            // Keep the runner on the ring. The strider cuts a shorter chord:
            // check it against the actual raid, even when it clips the inside.
            LanePoint const start=XY(walker);
            LanePoint const runner=walker->GetVictim()==bot ? XY(bot) : start;
            return OutsideRaid(runner,post) && ClearLane(bot,start,post,margin);
        }

        // Keep the original direction when the chase is clear. Try a shorter
        // arc, the other flank and an outside detour before entering a crowd.
        bool ClearKitePost(Player* bot,Creature* walker,float next,Point& post,float margin=14.f)
        {
            LanePoint const self=XY(bot), mob=XY(walker);
            float const a=std::atan2(self.y-Y,self.x-X);
            float const b=std::atan2(mob.y-Y,mob.x-X);
            float const clearance=std::min(15.f,std::hypot(mob.x-self.x,mob.y-self.y));
            // A clear endpoint can still send the runner back into the chase.
            // Prefer an open turn that preserves the lead, even at the platform edge.
            float const lead=walker->GetVictim()==bot ? walker->GetDistance2d(self.x,self.y,DIST_CALC_NONE) : 0.f;
            float best=0.f;
            float const preferred=lead ? std::min(39.f,std::hypot(self.x-X,self.y-Y))-1.f : 0.f;
            for (float radius:{KiteRadius,PlatformRadius,28.f,36.f,39.f,42.f})
            {
                // If both turns are blocked, the actual victim can step
                // radially out short of the guard ring, never stage there.
                bool const outward=radius>36.f;
                if (outward && !lead) break;
                if (radius==PlatformRadius && lead==0.f) continue;
                for (float angle:{next,a+.52f,a-.52f,a+.2f,a-.2f,b+.94f,b-.94f,a+.82f,a-.82f,b+.68f,b-.68f,a,a+.05f,a-.05f})
                {
                    // A pursued caster at the outer edge needs tangential exits too.
                    if (outward && std::abs(angle-a)>.82f) continue;
                    Point p=Ring(angle,radius);
                    float const gap=walker->GetDistance2d(p.x,p.y,DIST_CALC_NONE);
                    if (partypos::ReachedPoint2d(bot,p.x,p.y,3.f)
                        || gap<20.f*20.f || (gap<=best && (gap<lead || radius<preferred))
                        || pullback::SegmentDistance(mob,self,{p.x,p.y,0.f})+.01f<clearance
                        || !ClearLane(bot,walker,p,margin)) continue;
                    post=p;
                    // Keep an escape on the current ring ahead of an inward chord.
                    if (gap>=lead && radius>=preferred) return true;
                    best=gap;
                }
            }
            return best>0.f;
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

        bool GiveWay(Player* bot,State& s,Creature* trapped=nullptr)
        {
            Creature* danger=trapped;
            State::Kite const* lane=nullptr;
            // Every mobile role yields to Panic, including the elite tanks.
            bool const shooter=std::find(s.ranged.begin(),s.ranged.end(),bot->GetGUIDLow())!=s.ranged.end();
            float const buffer=shooter ? 21.f : 18.f;
            float nearest=trapped ? trapped->GetDistance2d(bot->GetPositionX(),bot->GetPositionY(),DIST_CALC_NONE)
                                  : 24.f*24.f;
            for (auto const& k:s.kites)
            {
                Creature* c=s.Get(bot,k.strider);
                if (!c || !c->IsAlive()
                    || !c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
                float const d=c->GetDistance2d(bot->GetPositionX(),bot->GetPositionY(),DIST_CALC_NONE);
                if (danger && d>=nearest) continue;
                Unit* victim=c->GetVictim();
                if (victim==bot)
                {
                    // The assigned runner already maintains the normal outer turn.
                    float const limit=k.kiter==bot->GetGUIDLow() ? 26.f : 28.f;
                    if (d>=limit*limit) continue;
                }
                else if (d>=buffer*buffer && ChaseRoom(c,k,XY(bot))>=16.f) continue;
                danger=c;
                lane=&k;
                nearest=d;
            }
            if (!danger) return false;
            Unit* victim=danger->GetVictim();
            Point goal{};
            bool found=false;
            // At close range a turn can give the pursuing add a shortcut.
            // Try the existing short escape first, then the normal ring.
            bool const escape=victim==bot && nearest<26.f*26.f;
            if (!trapped && victim==bot && !escape)
            {
                float const turn=NextTurn(bot,danger);
                found=ClearKitePost(bot,danger,turn,goal) || ClearKitePost(bot,danger,turn,goal,12.f);
            }
            if (lane && !trapped && victim!=bot && nearest>=buffer*buffer)
            {
                // Clear the turn before resuming a shot or heal. Keep guards
                // outside the chase and their healers on the inside.
                auto const post=std::find(s.guards.begin(),s.guards.end(),bot->GetGUIDLow());
                if (post!=s.guards.end())
                    goal=GuardPost(bot,s,post-s.guards.begin(),found);
                else if (PlayerbotAI::IsHeal(bot))
                {
                    goal=RaidPost(bot,s,bot->GetGUIDLow());
                    // A safe home can be on the far side of the chase.
                    found=SafeRaidReturn(bot,s,goal);
                }
                if (found && (!ClearRelay(bot,s,goal) || partypos::ReachedPoint2d(bot,goal.x,goal.y,1.6f)
                    || ChaseRoom(danger,*lane,{goal.x,goal.y,0.f})<16.f
                    || danger->GetDistance2d(goal.x,goal.y,DIST_CALC_NONE)<buffer*buffer)) found=false;
            }
            bool const foundHome=found;
            if (!found)
            {
                float const away=danger->GetAngle(bot);
                // Prefer lateral clearance when standing between a strider and its victim.
                float best=std::min(12.f,std::sqrt(nearest));
                for (float turn:{0.f,.65f,-.65f,1.25f,-1.25f})
                {
                    Point p{bot->GetPositionX()+12.f*std::cos(away+turn),
                        bot->GetPositionY()+12.f*std::sin(away+turn),Z};
                    float room=escape ? 40.f : 24.f;
                    for (auto const& k:s.kites)
                        if (auto* c=s.Get(bot,k.strider); c && c->IsAlive()
                            && c->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true))
                        {
                            LanePoint const end{p.x,p.y,0.f};
                            Unit* target=c->GetVictim();
                            LanePoint const to=target && target!=bot ? XY(target) : XY(c);
                            room=std::min(room,pullback::SegmentDistance(end,XY(c),to));
                            if (target!=bot)
                            {
                                // Do not cross the pulse to reach a safe endpoint.
                                if (pullback::SegmentDistance(XY(c),XY(bot),end)+.01f
                                    <std::min(16.f,c->GetDistance2d(bot->GetPositionX(),bot->GetPositionY())))
                                {
                                    room=0.f;
                                    break;
                                }
                                room=std::min(room,ChaseRoom(c,k,end));
                            }
                        }
                    // Do not chain escape steps down a stair while leading
                    // the strider. Other players can still yield to the outside.
                    if (room<=best || (escape && room<=std::sqrt(nearest))
                        || ((trapped || victim==bot)
                        && (std::hypot(p.x-X,p.y-Y)>(escape ? 42.f : 36.f) || !ClearLane(bot,danger,p)))
                        || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) continue;
                    goal=p;
                    best=room;
                    found=true;
                }
            }
            if (!found && escape && !trapped)
            {
                float const turn=NextTurn(bot,danger);
                found=ClearKitePost(bot,danger,turn,goal) || ClearKitePost(bot,danger,turn,goal,12.f);
            }
            if (!found) return false;
            if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
            char const* reason=nullptr;
            if (Advance(bot,goal,&reason))
            {
                if (auto* duty=s.Assignment(bot->GetGUIDLow()); duty && duty->strider==danger->GetObjectGuid())
                {
                    if (escape && duty->kiter==bot->GetGUIDLow()) duty->circling=false;
                    RunningShot(bot,s,danger);
                }
                return true;
            }
            if (reason && !std::strcmp(reason,"planning-deferred")) return true;
            // A rejected home/turn may still leave room for a lateral exit.
            if (!trapped && foundHome) GiveWay(bot,s,danger);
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
            if (!first) return false;
            float const reach=WaterRange(bot);
            auto shot=[&](Point const& p)
            {
                float const d=first->GetDistance(p.x,p.y,p.z);
                return d<=reach && (bot->getClass()!=CLASS_HUNTER || d>5.f)
                    && first->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight());
            };
            if (shot(post) && ClearRelay(bot,s,post)) return true;
            float const a=std::atan2(first->GetPositionY()-Y,first->GetPositionX()-X);
            float travel=1000.f;
            for (float turn:{0.f,.25f,-.25f})
                for (float r:{GuardRadius,58.f,64.f})
                {
                    Point p=Ring(a+turn,r);
                    float const d=bot->GetDistance2d(p.x,p.y,DIST_CALC_NONE);
                    if (d>=travel || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                        || !shot(p) || !ClearRelay(bot,s,p)) continue;
                    post=p;
                    travel=d;
                }
            return travel<1000.f;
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

        bool CoverChill(PlayerbotAI* ai,Creature* walker)
        {
            Player* bot=ai->GetBot();
            // Establish the first slow in reach without waiting for a pickup.
            if (!walker || !walker->IsAlive() || walker->GetVictim()==bot || !walker->IsInCombat()
                || !bot->IsWithinDistInMap(walker,20.f) || !bot->IsSpellReady(25464)
                || ai->SkillIssuedThisTick() || bot->HasGCD(nullptr) || bot->IsNonMeleeSpellCasted(false))
                return false;
            // Permafrost extends Blizzard chill. Layer the 8 s shock while
            // in range, then let it run down before another shaman casts.
            for (Aura* aura:walker->GetAurasByType(SPELL_AURA_MOD_DECREASE_SPEED))
            {
                int32 const left=aura->GetAuraDuration();
                if (left<0 || left>1500) return false;
            }
            if (!bot->CanAttack(walker) || !bot->IsWithinLOSInMap(walker)) return false;
            botmove::Face(bot,walker);
            return ai->CanCastSpell(25464,walker,EFFECT_MASK_ALL) && ai->CastSpell(25464,walker);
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
            // Use the same 11 yd panic boundary as ranged movement below.
            // Dropping the channel at 13 left the mage casting damage in place.
            bool const safe=assigned && walker->GetVictim()!=bot && bot->GetDistance(walker)>=11.f;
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
            || bot->IsNonMeleeSpellCasted(false) || walker->GetVictim()==bot
            || bot->GetDistance(walker)<11.f || !bot->IsWithinDistInMap(walker,37.f)
            || !bot->IsWithinLOSInMap(walker) || !bot->IsSpellReady(10u)) return false;
        PlayerbotAI* primary=owner->GetPlayerbotAI();
        if (!primary) return false;
        Spell* ch=owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (ch && ch->m_spellInfo && ch->m_spellInfo->Id==10 && CoversStrider(owner,ch,walker))
            return false;
        auto const* snow=sSpellTemplate.LookupEntry<SpellEntry>(10u);
        if (!snow || bot->GetPower(POWER_MANA)<Spell::CalculatePowerCost(snow,bot)) return false;
        bool const unable=owner->IsCrowdControlled() || owner->HasAura(Panic) || walker->GetVictim()==owner
            || owner->GetDistance(walker)<11.f || !owner->IsWithinDistInMap(walker,37.f)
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

    static bool FinalPost(PlayerbotAI* ai,State& s,bool tank,bool healer)
    {
        Player* bot=ai->GetBot();
        unsigned const id=bot->GetGUIDLow();
        auto* boss=s.Get(bot,s.boss);
        auto poisoned=[&](float x,float y) {
            for (auto guid:s.nearby)
                if (auto* c=s.Get(bot,guid); c && c->GetEntry()==Spores && c->IsAlive()
                    && c->GetDistance2d(x,y)<8.f) return true;
            return false;
        };
        bool const charged=bot->HasAura(StaticCharge);
        auto crowded=[&](float x,float y) {
            for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* p=ref->getSource();
                if (p && p!=bot && p->IsAlive() && p->IsInMap(bot) && !p->IsGameMaster()
                    && (charged || p->HasAura(StaticCharge)) && p->GetDistance2d(x,y)<10.f) return true;
            }
            return false;
        };
        float const x=bot->GetPositionX(),y=bot->GetPositionY();
        bool const mt=tank && id==s.BossTank(bot);
        bool const danger=poisoned(x,y) || (!tank && crowded(x,y))
            || (mt && boss->GetVictim()==bot && poisoned(boss->GetPositionX(),boss->GetPositionY()));
        if (!danger && bot->IsNonMeleeSpellCasted(false)) return false;
        float angle=std::atan2(y-Y,x-X), radius=std::hypot(x-X,y-Y);
        Unit* focus=nullptr;
        if (tank)
        {
            // Face the boss away from the add pack. Move the melee group
            // only when the boss or its tank would stand in poison.
            if (!danger)
            {
                std::vector<Unit*> targets;
                TankTargets(bot,targets);
                if (targets.empty()) return false;
                for (Unit* c:targets)
                    if (c->GetVictim()!=bot)
                    {
                        uint32 const spell=bot->getClass()==CLASS_DRUID ? 6795u : 31789u;
                        if (c!=boss && bot->IsSpellReady(spell) && ai->CanCastSpell(spell,c,EFFECT_MASK_ALL)
                            && ai->CastSpell(spell,c)) return true;
                        if (!bot->CanReachWithMeleeAttack(c)) return Approach(bot,c,2.f);
                        return false;
                    }
                if (mt && radius<15.f && x<X-4.f && bot->CanReachWithMeleeAttack(boss)) return false;
            }
            angle=mt ? Tau*.5f : id==s.collector ? -.2f : .2f;
            radius=10.f;
        }
        else if (charged)
        {
            if (!danger) return !healer && ai->IsMelee(bot);
            radius=32.f;
        }
        else if (auto it=s.angle.find(id); it!=s.angle.end())
        {
            focus=healer ? nullptr : Focus(bot,false);
            if (!danger && focus && IsElemental(focus)) return false;
            angle=it->second;
            radius=healer ? 15.f : 22.f;
            if (!healer)
            {
                if (auto post=s.finalAngle.find(id); post!=s.finalAngle.end()) angle=post->second;
                if (bot->getClass()==CLASS_HUNTER) radius=25.f;
            }
            else if (!danger && radius<=18.f)
            {
                Player* patient=nullptr;
                bool busy=false;
                if (HealDuty(bot,patient,busy) && busy && bot->IsWithinDistInMap(patient,36.f)
                    && bot->IsWithinLOSInMap(patient)) return false;
            }
            // Keep a usable firing position after stepping out of a pool.
            if (!danger && partypos::ReachedPoint2d(bot,X+radius*std::cos(angle),Y+radius*std::sin(angle),6.f)
                && (!focus || (bot->IsWithinDistInMap(focus,WaterRange(bot)) && bot->IsWithinLOSInMap(focus)))) return false;
        }
        else if (!danger) return false;
        if (danger && !charged)
        {
            angle=std::atan2(y-Y,x-X);
            radius=std::clamp(std::hypot(x-X,y-Y),8.f,25.f);
        }

        float const range=focus ? WaterRange(bot) : 0.f;
        float best=1e9f;
        Point goal{};
        for (float turn:{0.f,.4f,-.4f,.8f,-.8f,1.2f,-1.2f,1.6f,-1.6f,2.f,-2.f,2.4f,-2.4f,2.8f,-2.8f,3.14f})
            for (float r:{radius,std::max(6.f,radius-6.f),std::min(29.f,radius+6.f)})
            {
                Point p=Ring(angle+turn,r);
                float const score=danger ? std::hypot(x-p.x,y-p.y) : radius*std::abs(turn)+std::abs(r-radius);
                if (score>=best || (danger && partypos::ReachedPoint2d(bot,p.x,p.y,1.6f))
                    || poisoned(p.x,p.y) || (!tank && crowded(p.x,p.y))
                    || (!tank && CrossesElite(bot,s,p))
                    || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) continue;
                if (!danger && focus && (focus->GetDistance2d(p.x,p.y)>range
                    || !focus->IsWithinLOS(p.x,p.y,p.z+bot->GetCollisionHeight()))) continue;
                best=score;
                goal=p;
            }
        if (best==1e9f || partypos::ReachedPoint2d(bot,goal.x,goal.y,1.6f)) return false;
        if (danger && bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
        return Advance(bot,goal);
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
        // Cancel both ranks on every assigned warlock, even while movement
        // is locked or the hunter is still setting up the redirect.
        if (s->phase==2 && !s->kites.empty() && s->Kiting(id) && bot->getClass()==CLASS_WARLOCK)
            for (uint32 blessing:{1038u,25895u})
                if (bot->HasAura(blessing))
                {
                    bot->RemoveAurasDueToSpell(blessing);
                    sLog.outString("[VASHJ] cancel-salvation=%s spell=%u",bot->GetName(),blessing);
                }
        if (s->phase==2 && !s->kites.empty() && !bot->GetItemByEntry(Core)
            && ai->CanMove() && !ai->IsJumping() && GiveWay(bot,*s))
        {
            s->Ready(bot,false);
            return true;
        }
        if (s->phase==2 && CoreDuty(bot,*s)) return true;
        if (s->phase==2 && bot->GetItemByEntry(Core)) return false;
        // A loose elite can face the raid before the pickup. A firing
        // position check alone misses healers and the Blizzard channel.
        if ((s->phase==2 || (s->phase==3 && !tank)) && ai->CanMove() && !ai->IsJumping()
            && !bot->GetItemByEntry(Core))
            for (auto guid:s->nearby)
            {
                Creature* elite=s->Get(bot,guid);
                if (!elite || elite->GetEntry()!=Elite || !elite->IsAlive() || !elite->GetVictim()
                    || (tank && elite->GetVictim()==bot)
                    || !elite->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)
                    || !partypos::MeleeFrontUnsafe(bot,elite,bot->GetPositionX(),bot->GetPositionY())) continue;
                float const away=elite->GetAngle(bot);
                for (float turn:{0.f,.8f,-.8f,1.57f,-1.57f})
                {
                    Point p{bot->GetPositionX()+8.f*std::cos(away+turn),
                            bot->GetPositionY()+8.f*std::sin(away+turn),bot->GetPositionZ()};
                    if (!partypos::TerrainOK(bot->GetMap(),p.z+2.f,p.x,p.y,p.z)
                        || CrossesElite(bot,*s,p) || !ClearRelay(bot,*s,p)) continue;
                    if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
                    return Advance(bot,p);
                }
            }
        if (!ai->CanMove() || ai->IsJumping()) return false;
        if (s->phase==3) return FinalPost(ai,*s,tank,healer);
        if (bot->HasAura(StaticCharge) && boss->GetVictim()!=bot)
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
            if (it==s->angle.end() || bot->IsNonMeleeSpellCasted(false)) return false;
            if (healer)
                if (Player* main=Member(bot,s->main); main && main->GetHealthPercent()<90.f
                    && bot->IsWithinDistInMap(main,36.f) && bot->IsWithinLOSInMap(main)) return false;
            Point p=Ring(it->second,healer ? 15.f : 24.f);
            // The pull can leave Vashj well off centre. Keep the assigned
            // spread, clipping only unreachable P1 firing posts to cast range.
            if (s->phase==1 && !healer)
            {
                float const dx=p.x-boss->GetPositionX(), dy=p.y-boss->GetPositionY();
                float const range=std::hypot(dx,dy);
                float const limit=bot->getClass()==CLASS_PRIEST
                    ? partypos::MaxSpellRange(ai,{"mind flay"},24.f) : 30.f;
                if (range>limit)
                {
                    p.x=boss->GetPositionX()+dx*limit/range;
                    p.y=boss->GetPositionY()+dy*limit/range;
                }
            }
            // The ranged ring crosses the raised platform edge.
            if (!healer && !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) return false;
            return Move(bot,p);
        }
        Point dodge{};
        if (LightningPost(bot,boss,*s,dodge))
        {
            if (partypos::ReachedPoint2d(bot,dodge.x,dodge.y,.6f)) return false;
            if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
            Move(bot,dodge,.6f);
            return true;
        }
        // On phase entry the raid can still be at the door. Only the inner
        // team needs to come in; release positioning as soon as pickups begin.
        if (s->pickups.empty() && s->kites.empty() && bot->GetDistance2d(X,Y)>PlatformRadius
            && !s->Guard(id) && !s->Inner(id) && !Chosen(*s,id) && id!=s->looter && id!=s->coreTank
            && (id==s->collector || (it!=s->angle.end() && !FieldPatient(bot,*s))))
        {
            Point const entry=id==s->collector ? Ring(0.f,5.f) : Ring(it->second,12.f);
            if (!bot->IsNonMeleeSpellCasted(false) && Advance(bot,entry)) return true;
        }
        if (id==s->coreTank)
        {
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
            Point stack=Ring(0.f,5.f);
            bool holding=false, assignedElite=false;
            for (auto guid:s->nearby)
            {
                auto* c=s->Get(bot,guid);
                if (!c || c->GetEntry()!=Elite || !c->IsAlive()) continue;
                Unit* victim=c->GetVictim();
                if (victim==bot) holding=true;
                if (s->pickups[guid]!=id) continue;
                assignedElite=true;
                if (victim==bot) continue;
                if (bot!=pal)
                {
                    if (bot->getClass()==CLASS_DRUID)
                        for (uint32 spell:{6795u,16979u})
                            if (bot->IsSpellReady(spell) && ai->CanCastSpell(spell,c,EFFECT_MASK_ALL)
                                && ai->CastSpell(spell,c)) return true;
                    if (!bot->CanReachWithMeleeAttack(c)) return Approach(bot,c,2.f);
                }
                else if (victim)
                {
                    // Righteous Defense can pull multiple attackers off its
                    // friendly target. Never sweep the bear's pack onto us.
                    if (victim==Member(bot,s->interceptTank)) continue;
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
            }
            // Keep the usual stack if both the destination and the pull
            // are clear. A rooted carrier cannot step out of a cleave.
            if (Player* carrier=Member(bot,s->carrier); carrier && carrier!=bot && carrier->GetItemByEntry(Core)
                && holding)
            {
                float const away=std::atan2(Y-carrier->GetPositionY(),X-carrier->GetPositionX());
                if (carrier->GetDistance2d(stack.x,stack.y)<18.f) stack=Ring(away,18.f);
                {
                    auto clear=[&](Point const& p) {
                        if (carrier->GetDistance2d(p.x,p.y)<14.f) return false;
                        for (auto guid:s->nearby)
                            if (auto* c=s->Get(bot,guid); c && c->IsAlive() && c->GetEntry()==Elite && c->GetVictim()==bot)
                                if (pullback::SegmentDistance(XY(carrier),XY(c),{p.x,p.y,0.f})
                                    <std::min(14.f,carrier->GetDistance2d(c->GetPositionX(),c->GetPositionY()))-.1f) return false;
                        return true;
                    };
                    if (!clear(stack))
                    {
                        float const side=carrier->GetAngle(bot);
                        for (float turn:{1.f,-1.f,.6f,-.6f,0.f})
                        {
                            Point p{carrier->GetPositionX()+16.f*std::cos(side+turn),
                                carrier->GetPositionY()+16.f*std::sin(side+turn),Z};
                            if (std::hypot(p.x-X,p.y-Y)>PlatformRadius || !clear(p)
                                || !partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)
                                || !ClearRelay(bot,*s,p)) continue;
                            stack=p;
                            break;
                        }
                        if (!clear(stack))
                        {
                            botmove::StopOwned(bot,MovementOwner::BossMechanic);
                            return false;
                        }
                    }
                }
            }
            if (holding && !partypos::ReachedPoint2d(bot,stack.x,stack.y,4.f))
            {
                if (Move(bot,stack,4.f)) dpsfsm::TickTankMovingInstants(ai,true);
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
        // The entrance varies. Spread the warlocks only near the observed
        // one-minute interval, then assign the closest to the visible add.
        bool const snowScout=id==s->slowMage || id==s->reliefMage;
        if (s->kites.empty() && !s->Guard(id) && id!=s->looter && (bot->getClass()==CLASS_WARLOCK || snowScout)
            && !bot->HasAura(StaticCharge) && !bot->GetItemByEntry(Core) && id!=s->relay)
        {
            uint32 const elapsed=WorldTimer::getMSTimeDiff(s->waveAt,WorldTimer::getMSTime());
            auto slot=std::find(s->lookouts.begin(),s->lookouts.end(),id);
            if (elapsed>=(snowScout ? 41000u : 51000u) && elapsed<68000 && (snowScout || slot!=s->lookouts.end()))
            {
                // Cover opposite halves before the random entrance is known.
                // The stair lip may be blocked by the elite pack.
                if (snowScout)
                {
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
                }
                else
                {
                    float const angle=Tau*(1.f/9.f+float(slot-s->lookouts.begin())/float(s->lookouts.size()));
                    Point const post=Ring(angle,32.f);
                    if (!partypos::ReachedPoint2d(bot,post.x,post.y,1.6f))
                    {
                        if (bot->IsNonMeleeSpellCasted(false)) return false;
                        if (Advance(bot,post)) return true;
                    }
                }
                // Keep firing at reachable elites until the pickup GCD.
                Unit* elite=Focus(bot,false);
                return (!snowScout && elapsed>=58000) || !elite || !bot->IsWithinDistInMap(elite,30.f)
                    || !bot->IsWithinLOSInMap(elite);
            }
        }
        auto guard=std::find(s->guards.begin(),s->guards.end(),id);
        Unit* target=(!tank && !healer) ? Focus(bot,ai->IsMelee(bot)) : nullptr;
        auto* duty=s->Assignment(id);
        // A free hunter can help the next pickup from its own post. Never
        // switch a live redirect to a different pair.
        if (duty && bot->getClass()==CLASS_HUNTER && !bot->HasAura(34477) && duty->redirect!=id)
            for (auto& candidate:s->kites)
                if (!candidate.redirect && Member(bot,candidate.kiter)
                    && CanRedirectHere(bot,*s,s->Get(bot,candidate.strider)))
                {
                    duty=&candidate;
                    break;
                }
        Creature* walker=duty ? s->Get(bot,duty->strider) : nullptr;
        Player* kite=walker && walker->IsAlive() ? Member(bot,duty->kiter) : nullptr;
        // On first sight send the closer prepared mage, even outside cast
        // range. Once the owner can cast, TakeSnow controls mana rotation.
        if (id==s->reliefMage && s->kites.size()==1 && walker && walker->IsAlive() && walker->IsInCombat()
            && s->Available(bot) && walker->GetVictim()!=bot && bot->HasSpell(10)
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
        // Cover either approach without changing the raid's damage target.
        if (bot->getClass()==CLASS_SHAMAN && !healer && !tank && !tainted
            && (!target || (target->GetEntry()!=Tainted && !water)))
            for (auto const& k:s->kites)
                if (k.onDeck && CoverChill(ai,s->Get(bot,k.strider))) return true;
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
        // Move during the first slow setup, but leave damage admission to Focus.
        if (walker && walker->IsAlive() && walker->IsInCombat() && walker->GetVictim()!=bot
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
        // All four hunters normally have a corner. Slow from the post before
        // returning to the outer wave; never leave the post to seek a shot.
        if (bot->getClass()==CLASS_HUNTER && (!tainted || !tainted->IsAlive()) && !bot->HasAura(34477)
            && bot->IsSpellReady(5116) && !bot->HasGCD(nullptr) && !bot->IsNonMeleeSpellCasted(false,false,true))
            for (auto const& k:s->kites)
            {
                Creature* add=s->Get(bot,k.strider);
                if (!k.onDeck || !add || !add->IsAlive() || !add->IsInCombat()
                    || add->HasAuraType(SPELL_AURA_MOD_STUN) || !bot->IsWithinDistInMap(add,35.f)
                    || !bot->IsWithinLOSInMap(add,true)) continue;
                // Bridge a fading slow on the approach, before melee range.
                bool covered=false;
                for (Aura* aura:add->GetAurasByType(SPELL_AURA_MOD_DECREASE_SPEED))
                    if (aura->GetAuraDuration()<0 || aura->GetAuraDuration()>1000) { covered=true; break; }
                if (covered) continue;
                botmove::Face(bot,add);
                if (ai->CanCastSpell(5116,add,EFFECT_MASK_ALL) && ai->CastSpell(5116,add)) return true;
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
            if (water && !intercept)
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
        // Never arm at approach range or pull a runner off a live core target.
        if (kite && kite!=bot && kite->getClass()==CLASS_WARLOCK && bot->getClass()==CLASS_HUNTER
            && (!tainted || !tainted->IsAlive()) && CanRedirectHere(bot,*s,walker)
            && !bot->IsNonMeleeSpellCasted(false,false,true))
        {
            bool const armed=bot->HasAura(34477);
            if (armed && bot->getHostileRefManager().GetThreatRedirectionTarget()==kite)
            {
                // Stop a stale target, but let the normal hunter rotation
                // finish a live Auto Shot already aimed at this strider.
                if (Spell* repeat=bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL))
                {
                    if (repeat->m_targets.getUnitTargetGuid()==walker->GetObjectGuid()) return false;
                    bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                }
                if (bot->HasGCD(nullptr)) return true;
                if (misdirection::Shoot(ai,kite,walker))
                {
                    sLog.outString("[VASHJ] shot=%s to=%s strider=%u",bot->GetName(),kite->GetName(),walker->GetGUIDLow());
                    return true;
                }
            }
            else if (!armed && !duty->redirect
                && !bot->HasGCD(nullptr) && bot->IsSpellReady(34477)
                && ai->CanCastSpell(34477,kite,EFFECT_MASK_ALL) && ai->CastSpell(34477,kite))
            {
                bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                duty->redirect=id;
                sLog.outString("[VASHJ] misdirect=%s to=%s strider=%u",bot->GetName(),kite->GetName(),walker->GetGUIDLow());
                return true;
            }
        }
        if (auto* mob=tainted;mob && mob->IsAlive())
        {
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
                if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return false;
            }
            // The lower north stair blocks the direct route from the guard.
            // The upper landing already puts the tainted elemental in shot range.
            float const radius=s->Guard(id) && Sector(mob)==0 ? 64.f : 73.f;
            Point p=Ring(std::atan2(mob->GetPositionY()-Y,mob->GetPositionX()-X),radius);
            if (!partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) return false;
            // Hunters need a firing line, not an exact stop on the stair.
            // Advance on the admitted path and recheck range and LOS each tick.
            if (!ClearRelay(bot,*s,p))
            {
                if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return true;
            }
            return Advance(bot,p);
        }
        if (walker && walker->IsAlive())
        {
            float d=bot->GetDistance(walker);
            if (kite==bot)
            {
                // A fork followed by an instant Mind Blast killed a kiter
                // from 54%. Allow a stone before the ordinary 50% threshold
                // without dropping a running leg or cancelling a healthy cast.
                float const hp=bot->GetHealthPercent();
                bool const recovered=hp<65.f && !ai->SkillIssuedThisTick()
                    && partysupply::TryEmergencyConsumable(ai,hp>50.f);
                // A running strider can hit at 14.5 yd centre to centre.
                // Keep each leg stable so MoveToPoint can continue the same
                // route, including its hazard checks, without restarting it.
                // The threat switch can precede the change of chase target.
                // Leave on a real lead, never on an incoming misdirection alone.
                Unit* victim=walker->GetVictim();
                bool const pursued=victim==bot || (victim && walker->getThreatManager().getThreat(bot)
                    > walker->getThreatManager().getThreat(victim));
                // Even a slowed strider cuts across the runner's turn. Keep
                // the same running margin through the last pulse of a slow.
                bool const slowed=walker->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED);
                // Pick up from spell range, then reach the ring before stopping
                // for another cast. A slowed strider can still cut the corner.
                bool const leaveCenter=pursued && bot->GetDistance2d(X,Y)<PlatformRadius;
                bool const finishTurn=pursued && duty->circling
                    && !partypos::ReachedPoint2d(bot,duty->post.x,duty->post.y,1.6f);
                bool const fullSpeed=pursued && !slowed && !walker->HasAuraType(SPELL_AURA_MOD_STUN);
                bool const stunnedLead=duty->acquired && !victim && walker->HasAuraType(SPELL_AURA_MOD_STUN);
                // A long lead on a smaller circle cuts the chase across the raid.
                if (leaveCenter || finishTurn || d<16.f || (fullSpeed && d<walker->GetSpeed(MOVE_RUN)*2.f+28.f)
                    || ((pursued || stunnedLead) && d<28.f))
                {
                    if (!duty->circling || partypos::ReachedPoint2d(bot,duty->post.x,duty->post.y,3.f)
                        || walker->GetDistance2d(duty->post.x,duty->post.y,DIST_CALC_NONE)<20.f*20.f
                        || !ClearLane(bot,walker,duty->post,duty->narrow && victim==bot ? 12.f : 14.f))
                    {
                        float const next=NextTurn(bot,walker);
                        // Panic (38258) has an 11 yd radius. If all 14 yd lanes
                        // are blocked, keep one extra yard instead of standing
                        // still under melee. GiveWay still clears the full lane.
                        duty->narrow=!ClearKitePost(bot,walker,next,duty->post);
                        if (duty->narrow && (victim!=bot || !ClearKitePost(bot,walker,next,duty->post,12.f)))
                        {
                            duty->circling=false;
                            // Never fall through to a stationary cast while boxed in.
                            if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
                            GiveWay(bot,*s,walker);
                            return true;
                        }
                        duty->circling=true;
                    }
                    if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
                    // A deferred route is still a movement tick. Falling through
                    // here restarts a stationary rotation while being chased.
                    char const* reason=nullptr;
                    uint32 const now=WorldTimer::getMSTime();
                    // This is a running leg, not a precision stop. Keep native
                    // path and hazard admission on both the full and short leg.
                    Point goal=duty->post;
                    if (Advance(bot,goal,&reason)) { RunningShot(bot,*s,walker); return true; }
                    if (reason && !std::strcmp(reason,"planning-deferred")) return true;
                    if (reason && !std::strcmp(reason,"hazard-route"))
                    {
                        float const a=std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X);
                        float const b=std::atan2(duty->post.y-Y,duty->post.x-X);
                        Point const shorter=Ring(a+.5f*std::atan2(std::sin(b-a),std::cos(b-a)),KiteRadius);
                        if (!partypos::ReachedPoint2d(bot,shorter.x,shorter.y,3.f)
                            && walker->GetDistance2d(shorter.x,shorter.y)>d && ClearLane(bot,walker,shorter))
                        {
                            goal=shorter;
                            if (Advance(bot,goal,&reason)) { duty->post=goal; RunningShot(bot,*s,walker); return true; }
                        }
                    }
                    if (WorldTimer::getMSTimeDiff(duty->logAt,now)>1500)
                    {
                        duty->logAt=now;
                        sLog.outString("[VASHJ] kite-move=%s strider=%u dist=%.1f reason=%s from=%.1f,%.1f goal=%.1f,%.1f",
                            bot->GetName(),walker->GetGUIDLow(),d,reason ? reason : "move",
                            bot->GetPositionX(),bot->GetPositionY(),goal.x,goal.y);
                    }
                    duty->circling=false;
                    GiveWay(bot,*s,walker);
                    return true;
                }
                duty->circling=false;
                // Never stop to hard-cast into an unslowed chase.
                if (fullSpeed || recovered) return true;
                if (bot->IsNonMeleeSpellCasted(false)) return false;
                // Do not run through the raid to regain cast range while
                // being chased, including a brief stun between two legs.
                bool const inRange=bot->IsWithinDistInMap(walker,partypos::RangedRotationRange(bot,30.f));
                if (!inRange && (pursued || (duty->acquired && !victim)))
                {
                    if (bot->IsMoving()) botmove::StopOwned(bot,MovementOwner::BossMechanic);
                    return true;
                }
                // A stair lip can break the firing line.
                // Reuse the clear flank until the pickup has a firing line.
                bool const occluded=!pursued && !duty->acquired && inRange
                    && !bot->IsWithinLOSInMap(walker);
                if (occluded || (!inRange && walker->GetDistance2d(X,Y)>40.f))
                {
                    // Pick up on a flank with room for the following turn.
                    // A radial approach leaves too little lead after the first cast.
                    float const a=std::atan2(walker->GetPositionY()-Y,walker->GetPositionX()-X);
                    float const here=std::atan2(bot->GetPositionY()-Y,bot->GetPositionX()-X);
                    // Keep a prepared firing line while the add comes upstairs.
                    if (!occluded && !duty->acquired && walker->GetDistance2d(X,Y)>53.f
                        && bot->GetDistance2d(X,Y)>=29.f && std::cos(here-a)>.65f) return true;
                    float const side=std::sin(here-a)>=0.f ? 1.f : -1.f;
                    for (float turn:{side,-side})
                    {
                        Point const pickup=Ring(a+turn*.68f,28.f);
                        Point const exit=Ring(a+turn*1.20f,KiteRadius);
                        if (occluded && (partypos::ReachedPoint2d(bot,pickup.x,pickup.y,2.f)
                            || !walker->IsWithinLOS(pickup.x,pickup.y,pickup.z+bot->GetCollisionHeight()))) continue;
                        if (!ClearLane(bot,walker,pickup) || !ClearLane(bot,LanePoint{pickup.x,pickup.y,0.f},exit)) continue;
                        if (partypos::ReachedPoint2d(bot,pickup.x,pickup.y,2.f)) return true;
                        return Move(bot,pickup,2.f);
                    }
                    Point goal{};
                    if (ClearKitePost(bot,walker,a+.68f,goal)) return Move(bot,goal,2.f);
                    return false;
                }
                // Use the ordinary rotation only after a real slow. Do not
                // force a high-threat opener while the strider runs full speed.
                if (!slowed) return true;
            }
        }
        // Hold the current firing position through the cast. Repeated short
        // corrections otherwise interrupt the same spell on every attempt.
        // Higher-priority escapes and the actual kiter keep their movement.
        bool const holdShot=walker && target==walker && bot->getClass()==CLASS_WARLOCK
            && !s->Kiting(id) && walker->GetVictim()!=bot && walker->IsAlive()
            && bot->GetDistance(walker)>=14.f && bot->IsWithinDistInMap(walker,partypos::RangedRotationRange(bot,30.f))
            && bot->IsWithinLOSInMap(walker) && !CrossesElite(bot,*s,{bot->GetPositionX(),bot->GetPositionY(),Z});
        if (holdShot) botmove::Hold(bot,MovementOwner::Mechanic);
        if (bot->IsNonMeleeSpellCasted(false)) return false;
        uint32 const now=WorldTimer::getMSTime();
        if ((!s->stunAt || WorldTimer::getMSTimeDiff(s->stunAt,now)>800) && !bot->HasGCD(nullptr))
            for (ObjectGuid guid:s->nearby)
            {
                Creature* c=s->Get(bot,guid);
                if (!c || !c->IsAlive() || c->GetEntry()!=Strider || !s->OnDeck(c) || c->HasAuraType(SPELL_AURA_MOD_STUN)) continue;
                // Do not stop a kiter or the Blizzard channel to cast a net.
                if (!s->Kiting(id) && id!=s->slowMage && !healer && !tank && !bot->isRealPlayer()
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
        if (!healer && !ai->IsMelee(bot) && guard==s->guards.end() && !s->Kiting(id)
            && id!=s->slowMage && target && target->GetVictim()!=bot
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
        if (!s->kites.empty() && !s->Kiting(id) && id!=s->slowMage && !SafeRaidReturn(bot,*s,raid))
        {
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        if (target && target->GetEntry()==Strider)
        {
            float d=bot->GetDistance(target);
            if (!s->Kiting(id) && id!=s->slowMage && target->GetVictim()!=bot)
                return Move(bot,raid,1.f);
            if (d>30.f)
            {
                float a=std::atan2(target->GetPositionY()-Y,target->GetPositionX()-X);
                float r=target->GetDistance2d(X,Y);
                if (r>53.f)
                {
                    Move(bot,Ring(a,18.f),3.f);
                    return true;
                }
                Point p=Ring(a,std::min(24.f,std::max(12.f,r-23.f)));
                if (partypos::TerrainOK(bot->GetMap(),Z+2.f,p.x,p.y,p.z)) return Move(bot,p,3.f);
                return false;
            }
            return false;
        }
        if (target)
        {
            if (bot->IsWithinDistInMap(target,29.f) && bot->IsWithinLOSInMap(target)) return false;
            return Approach(bot,target,24.f);
        }
        return false;
    }
}
