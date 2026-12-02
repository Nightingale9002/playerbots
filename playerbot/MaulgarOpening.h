#pragma once
#include "playerbot/MaulgarMovement.h"
#include "Combat/HostileRefManager.h"
#include "Spells/Spell.h"

namespace ai::maulgaropening
{
    using maulgarmovement::Point;
    struct Step
    {
        uint32 entry=0,spell=0,followSpell=0,moveMs=0,castMs=0,flightMs=0,contactMs=0,begin=0;
        Movement::PointsArray path;
        bool tank=false,moved=false,sent=false;
        char const* wait="not-checked";
    };
    struct Opening
    {
        ObjectGuid driver;
        std::map<unsigned,Step> steps;
        std::map<unsigned,uint32> tanks; // receivers are not additional pull casters
        std::map<unsigned,unsigned> misdirection; // hunter -> physical tank
        std::map<unsigned,uint32> mdExpires,mdCharges;
        std::map<unsigned,uint32> entered;
        std::uint64_t token=0;
        uint32 started=0,mage=0,mageCombatAt=0,mageEntered=0,mageLaunched=0;
        uint32 pulseCount=0,lastPulse=0,traceAt=0;
        bool planned=false,positioned=false,scheduled=false,finished=false,failed=false,mageFirst=true,reported=false,emitting=false;
        unsigned emitter=0;
    };
    class OpeningAccess
    {
        maulgarmovement::PreparationAccess preparation;
        std::shared_ptr<Opening> opening;
    public:
        OpeningAccess()=default;
        explicit OpeningAccess(maulgarmovement::PreparationAccess value):
            preparation(std::move(value)),opening(preparation->coordinator) {}
        explicit operator bool() const {return bool(opening);}
        Opening* operator->() const {return opening.get();}
        Opening& operator*() const {return *opening;}
    };
    inline void Finish(Player* scope,Opening& state,char const* reason);
    inline OpeningAccess Current(Player* bot)
    {
        auto prep=maulgarmovement::FindPreparation(bot);
        if(!prep || !prep->coordinator || prep->coordinator->finished)return {};
        auto opening=prep->coordinator;
        encountergroup::Plan locked;
        std::uint64_t generation=0;
        if(!encountergroup::ReadyPlan(bot,locked,nullptr,nullptr,&generation)
            || generation!=prep->dutyGeneration)
        {
            opening->failed=true;
            Finish(bot,*opening,"ready-plan-changed");
            return {};
        }
        Player* driver=bot->GetMap()->GetPlayer(opening->driver);
        if(!driver || !driver->IsAlive() || driver->GetGroup()!=bot->GetGroup()
            || WorldTimer::getMSTimeDiff(opening->started,WorldTimer::getMSTime())>25000)
        {
            opening->failed=true;
            Finish(bot,*opening,driver?"opening-expired-or-driver-unavailable":"driver-unavailable");
            return {};
        }
        return OpeningAccess(std::move(prep));
    }
    inline void NativeSpellLaunched(Unit* caster,SpellEntry const* spell,Unit* target)
    {
        Player* bot=caster && caster->IsPlayer()?static_cast<Player*>(caster):nullptr;
        if(!bot || bot->isRealPlayer() || bot->GetMapId()!=565 || !spell || !target)return;
        auto state=Current(bot);
        if(!state || !state->scheduled || state->mageLaunched || bot->GetGUIDLow()!=state->mage)return;
        auto const mage=state->steps.find(state->mage);
        if(mage==state->steps.end() || mage->second.spell!=spell->Id
            || target!=maulgarmovement::Boss(bot,18832))return;
        uint32 const now=WorldTimer::getMSTime();state->mageLaunched=now;
        sLog.outString("[MAULGAR-OPEN] phase=mage-launched bot=%u spell=%u ms=%u",state->mage,spell->Id,now);
        for(auto const& md:state->misdirection)
        {
            state->steps.at(md.first).begin=now;
            sLog.outString("[MAULGAR-OPEN] phase=hunter-released hunter=%u tank=%u ms=%u mage_launch_ms=%u",
                md.first,md.second,now,state->mageLaunched);
        }
    }
    inline void NativeCombatStart(Unit* unit,Unit* enemy)
    {
        Player* bot=unit && unit->IsPlayer()?static_cast<Player*>(unit):nullptr;
        auto state=Current(bot);if(!state)return;
        auto const tank=state->tanks.find(bot->GetGUIDLow());
        if(tank==state->tanks.end())
        {
            if(!state->mageEntered){state->mageFirst=false;state->failed=true;}
            sLog.outString("[MAULGAR-OPEN] phase=participant-combat bot=%u enemy=%u ms=%u mage_ms=%u",
                bot->GetGUIDLow(),enemy?enemy->GetEntry():0,WorldTimer::getMSTime(),state->mageEntered);
            return;
        }
        if(state->entered.count(bot->GetGUIDLow()))return;
        uint32 const now=WorldTimer::getMSTime();state->entered[bot->GetGUIDLow()]=now;
        if(bot->GetGUIDLow()==state->mage)state->mageEntered=now;
        else if(!state->mageEntered){state->mageFirst=false;state->failed=true;}
        bool const council=enemy && enemy->GetMapId()==565
            && (enemy->GetEntry()==18831 || enemy->GetEntry()==18832 || enemy->GetEntry()==18834
                || enemy->GetEntry()==18835 || enemy->GetEntry()==18836);
        if(!council)state->failed=true;
        sLog.outString("[MAULGAR-OPEN] phase=native-combat bot=%u duty=%u enemy=%u ms=%u mage_ms=%u",
            bot->GetGUIDLow(),tank->second,enemy?enemy->GetEntry():0,now,state->mageEntered);
    }
    inline Player* Member(Player* driver,unsigned guid)
    {
        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
        return member && member->IsAlive() && member->IsInWorld() && member->IsInMap(driver)
            && member->GetGroup()==driver->GetGroup() && !member->IsBeingTeleported()
            && !member->HasCharmer()?member:nullptr;
    }
    inline bool Salvation(SpellEntry const* spell)
    {
        if(!spell || spell->SpellFamilyName!=SPELLFAMILY_PALADIN)return false;
        for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
            if(spell->EffectApplyAuraName[i]==SPELL_AURA_MOD_THREAT && spell->EffectBasePoints[i]<0)return true;
        return false;
    }
    inline bool CancelSalvation(Player* member)
    {
        std::vector<uint32> remove;
        for(auto const& item:member->GetSpellAuraHolderMap())
            if(Salvation(item.second->GetSpellProto()))remove.push_back(item.first);
        for(uint32 spell:remove)
        {
            if(member->isRealPlayer())return false;
            member->RemoveAurasDueToSpell(spell);
            sLog.outString("[MAULGAR-OPEN] phase=cancel-salvation bot=%u spell=%u",member->GetGUIDLow(),spell);
        }
        for(auto const& item:member->GetSpellAuraHolderMap())if(Salvation(item.second->GetSpellProto()))return false;
        return true;
    }
    inline bool Reserved(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target)
    {
        auto state=Current(bot);
        if(!state || caster!=bot || !target || !spell)return false;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(step==state->steps.end() || target!=maulgarmovement::Boss(bot,step->second.entry))return false;
        if(state->misdirection.count(bot->GetGUIDLow()) && !state->mageLaunched)return false;
        if(step->second.spell==spell->Id)
            return step->second.sent || (state->emitting && state->emitter==bot->GetGUIDLow());
        // The remaining native MD charges must go to the same physical tank.
        return state->misdirection.count(bot->GetGUIDLow()) && bot->HasAura(34477)
            && ((state->emitting && state->emitter==bot->GetGUIDLow())
                || step->second.followSpell==spell->Id);
    }
    inline bool AllowsAttack(Player* bot,Unit* caster,Unit* target)
    {
        auto state=Current(bot);
        if(!state || !target || bot->IsFriend(target))return true;
        // Ranged openers are spells; ordinary swings/pets cannot start early.
        if(caster==bot && state->mageEntered && state->tanks.count(bot->GetGUIDLow())
            && state->entered.count(bot->GetGUIDLow()))return true;
        return caster==bot && state->steps.count(bot->GetGUIDLow())
            && state->steps.at(bot->GetGUIDLow()).sent && state->mageEntered;
    }
    inline bool AllowsSpell(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target)
    {
        auto state=Current(bot);
        if(!state || bot->IsFriend(target))return true;
        // Native shield theft and emergency interrupts must remain available
        // while the hunters consume their three redirection charges.
        if(state->mageEntered && bot->GetGUIDLow()==state->mage && caster==bot
            && target->GetEntry()==18832 && target->HasAura(33054))
            for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
                if(spell->Effect[i]==SPELL_EFFECT_STEAL_BENEFICIAL_BUFF)return true;
        if(state->mageEntered && state->tanks.count(bot->GetGUIDLow())
            && state->entered.count(bot->GetGUIDLow()))return true;
        return Reserved(bot,caster,spell,target);
    }
    inline float PathLength(Movement::PointsArray const& path)
    {
        float length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();return length;
    }
    inline bool PlanStep(Player* bot,uint32 entry,bool tank,Step& step,bool stationary=false)
    {
        PlayerbotAI* ai=bot->GetPlayerbotAI();Creature* target=maulgarmovement::Boss(bot,entry);
        if(!target || bot->GetSpeed(MOVE_RUN)<=0)return false;
        char const* name=nullptr;
        switch(bot->getClass())
        {
            case CLASS_MAGE:name="frostbolt";break; // native range includes talents and combat reach
            case CLASS_WARRIOR:name="shoot";break;
            case CLASS_DRUID:name="faerie fire (feral)";break;
            case CLASS_PALADIN:name="exorcism";break;
            case CLASS_WARLOCK:name="searing pain";break;
            case CLASS_HUNTER:name="arcane shot";break;
            default:return false;
        }
        uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
        SpellEntry const* spell=sServerFacade.LookupSpellInfo(id);
        float maximum=0,minimum=0;
        if(!id || !bot->HasSpell(id) || !spell || !ai->GetSpellRange(name,&maximum,&minimum,target))return false;
        Point const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        Point const center(target->GetPositionX(),target->GetPositionY(),target->GetPositionZ());
        Player* receiver=nullptr;float mdMaximum=0,mdMinimum=0;
        if(bot->getClass()==CLASS_HUNTER)
        {
            auto opening=Current(bot);
            if(!opening || !opening->misdirection.count(bot->GetGUIDLow()))return false;
            receiver=Member(bot,opening->misdirection.at(bot->GetGUIDLow()));
            if(!receiver || !ai->GetSpellRange("misdirection",&mdMaximum,&mdMinimum,receiver))return false;
            step.followSpell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get();
            float followMaximum=0,followMinimum=0;
            if(!step.followSpell || !bot->HasSpell(step.followSpell)
                || !ai->GetSpellRange("steady shot",&followMaximum,&followMinimum,target))return false;
            maximum=std::min(maximum,followMaximum);
            minimum=std::max(minimum,followMinimum);
        }
        float const radius=maximum-CONTACT_DISTANCE-1.0f;
        if(radius<=minimum+CONTACT_DISTANCE)return false;
        Movement::PointsArray candidates{start};
        float const base=std::atan2(start.y-center.y,start.x-center.x);
        for(unsigned i=0;!stationary && i<32;++i)
        {
            float const angle=base+float(i)*2*M_PI_F/32;
            candidates.push_back(center+Point(radius*std::cos(angle),radius*std::sin(angle),0));
        }
        float best=std::numeric_limits<float>::max();
        for(Point point:candidates)
        {
            if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z))continue;
            float const distance=(point-center).length();
            if(distance>maximum-CONTACT_DISTANCE || distance<minimum+CONTACT_DISTANCE
                || !bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                    center.x,center.y,center.z+target->GetCollisionHeight(),true))continue;
            if(receiver)
            {
                Point const tankPoint(receiver->GetPositionX(),receiver->GetPositionY(),receiver->GetPositionZ());
                float const mdDistance=(point-tankPoint).length();
                if(mdDistance>mdMaximum-CONTACT_DISTANCE || mdDistance<mdMinimum
                    || !bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                        tankPoint.x,tankPoint.y,tankPoint.z+receiver->GetCollisionHeight(),true))continue;
                // MD moves the boss toward its receiver. A firing point must
                // cover that whole approach, not just the idle boss position:
                // the hunter remains still while spending the remaining shots.
                Point const approach=tankPoint-center;
                float const length2=approach.x*approach.x+approach.y*approach.y+approach.z*approach.z;
                Point const offset=point-center;
                float const along=length2>0?std::clamp((offset.x*approach.x+offset.y*approach.y+offset.z*approach.z)/length2,0.0f,1.0f):0;
                float const clearance=(point-(center+approach*along)).length();
                if(mdDistance>maximum-CONTACT_DISTANCE || clearance<minimum+CONTACT_DISTANCE+1.0f)continue;
                bool visible=true;
                for(unsigned sample=1;sample<=4 && visible;++sample)
                {
                    Point const contact=center+approach*(float(sample)/4);
                    visible=bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                        contact.x,contact.y,contact.z+target->GetCollisionHeight(),true);
                }
                if(!visible)continue;
            }
            Movement::PointsArray path{start};
            if(!stationary)
            {
                PathFinder finder(bot,true);
                if(!finder.calculate(start,point,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())continue;
                path=finder.getPath();if(path.empty())continue;
            }
            // Every ranged opener is staged before precasting. Its entire route
            // and firing point must avoid native aggro and combat hazards.
            if(!maulgarmovement::Safe(maulgarmovement::Hazards(bot),path)
                || !maulgarmovement::Safe(maulgarmovement::IdleHazards(bot),path))continue;
            float const length=PathLength(path);if(length>=best)continue;
            best=length;step.path=std::move(path);
        }
        if(best==std::numeric_limits<float>::max())return false;
        Spell probe(bot,spell,false);
        step.entry=entry;step.spell=id;step.tank=tank;
        step.moveMs=uint32(std::ceil(1000.0f*best/bot->GetSpeed(MOVE_RUN)));
        step.castMs=GetSpellCastTime(spell,bot,&probe);
        float const speed=probe.GetSpellSpeed();
        step.flightMs=speed>0?uint32(std::ceil(1000.0f*std::max(5.0f,(step.path.back()-center).length())/speed)):0;
        // Krosh enters combat when Frostbolt launches, before its missile hits.
        // MD receivers instead acquire threat at their hunter's missile impact.
        step.contactMs=step.castMs+(entry==18832?0:step.flightMs);
        return entry!=18832 || step.castMs>0;
    }
    inline void TraceState(Player* scope,Opening const& state,char const* phase)
    {
        uint32 const now=WorldTimer::getMSTime();
        sLog.outString("[MAULGAR-OPEN] phase=%s token=%llu elapsed_ms=%u pulses=%u last_pulse_ago_ms=%u planned=%u positioned=%u scheduled=%u",
            phase,static_cast<unsigned long long>(state.token),WorldTimer::getMSTimeDiff(state.started,now),state.pulseCount,
            state.pulseCount?WorldTimer::getMSTimeDiff(state.lastPulse,now):0,
            uint32(state.planned),uint32(state.positioned),uint32(state.scheduled));
        for(auto const& item:state.steps)
        {
            Step const& step=item.second;
            Player* member=Member(scope,item.first);
            if(!member || step.path.empty())
            {
                sLog.outString("[MAULGAR-OPEN] phase=staging-state token=%llu bot=%u entry=%u present=%u points=%zu gate=%s",
                    static_cast<unsigned long long>(state.token),item.first,step.entry,uint32(member!=nullptr),step.path.size(),step.wait);
                continue;
            }
            Point const here(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ());
            Point const goal=step.path.back();
            sLog.outString("[MAULGAR-OPEN] phase=staging-state token=%llu bot=%u entry=%u moved=%u gate=%s distance=%.3f final=%u spline=%u motion=%u stopped=%u pos=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f",
                static_cast<unsigned long long>(state.token),item.first,step.entry,uint32(step.moved),step.wait,(here-goal).length(),
                uint32(member->movespline->Finalized()),member->movespline->GetId(),
                uint32(member->GetMotionMaster()->GetCurrentMovementGeneratorType()),uint32(member->IsStopped()),
                here.x,here.y,here.z,goal.x,goal.y,goal.z);
        }
    }
    inline void Finish(Player* scope,Opening& state,char const* reason)
    {
        TraceState(scope,state,"final-state");
        state.finished=true;
        auto prep=maulgarmovement::FindPreparation(scope);
        auto retained=prep?prep->coordinator:nullptr;
        if(prep && retained.get()==&state)
        {prep->opening=false;prep->refreshed=0;prep->coordinator.reset();}
        for(auto const& item:state.steps)
            if(Player* member=Member(scope,item.first))
                member->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::TrackedCone);
        for(auto const& tank:state.tanks)
            if(Player* member=Member(scope,tank.first);member && !member->isRealPlayer())
                member->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::TrackedCone);
        if(Player* owner=scope->GetMap()->GetPlayer(state.driver);
            owner && owner->GetGroup()==scope->GetGroup() && owner->GetPlayerbotAI())
            if(PullStrategy* pull=PullStrategy::Get(owner->GetPlayerbotAI()))pull->OnPullEnded();
        sLog.outString("[MAULGAR-OPEN] raid=%u phase=finished reason=%s failed=%u",
            scope->GetGroup()->GetId(),reason,uint32(state.failed));
    }
    inline void Pulse(Unit& owner,std::uint64_t token);
    inline void Schedule(Player* driver,std::uint64_t token)
    {
        driver->m_events.AddEvent(new UnitLambdaEvent(*driver,[token](Unit& owner){Pulse(owner,token);}),
            driver->m_events.CalculateTime(20));
    }
    inline bool Cast(Player* bot,Opening& state,uint32 spell,Unit* target,SpellCastResult* checkResult=nullptr)
    {
        state.emitting=true;state.emitter=bot->GetGUIDLow();
        PlayerbotAI* ai=bot->GetPlayerbotAI();
        sServerFacade.SetFacingTo(bot,target);
        bool const result=!ai->SkillIssuedThisTick()
            && ai->CanCastSpell(spell,target,EFFECT_MASK_ALL,true,nullptr,false,false,false,checkResult)
            && ai->CastSpell(spell,target,nullptr,false);
        state.emitting=false;state.emitter=0;
        return result;
    }
    inline void Pulse(Unit& owner,std::uint64_t token)
    {
        Player* driver=owner.IsPlayer()?static_cast<Player*>(&owner):nullptr;
        auto state=Current(driver);if(!state || state->token!=token)return;
        uint32 const now=WorldTimer::getMSTime();
        ++state->pulseCount;state->lastPulse=now;
        bool const trace=state->pulseCount==1 || WorldTimer::getMSTimeDiff(state->traceAt,now)>=1000;
        if(trace)state->traceAt=now;
        if(!Member(driver,driver->GetGUIDLow())){Finish(driver,*state,"driver-unavailable");return;}
        if(WorldTimer::getMSTimeDiff(state->started,now)>25000){state->failed=true;Finish(driver,*state,"opening-timeout");return;}
        if(!state->scheduled)
        {
            bool ready=true;
            for(auto const& tank:state->tanks)
            {
                Player* member=Member(driver,tank.first);
                if(!member || member->IsInCombat())
                {state->failed=true;Finish(driver,*state,"tank-unavailable-or-premature-combat");return;}
                if(!CancelSalvation(member))ready=false;
                if(!member->isRealPlayer() && !state->steps.count(tank.first))
                {
                    auto& motion=*member->GetMotionMaster();
                    MotionMaster::MovementScope movement(motion,MovementOwner::TrackedCone);
                    motion.HoldBotPosition(MovementOwner::TrackedCone);
                }
            }
            if(!state->planned)
            {
                for(auto& item:state->steps)
                {
                    Player* member=Member(driver,item.first);
                    if(!member || !PlanStep(member,item.second.entry,item.second.tank,item.second))
                    {state->failed=true;Finish(driver,*state,"no-safe-ranged-staging-point");return;}
                }
                state->planned=true;
            }
            if(!state->positioned)
            {
                bool arrived=true;
                for(auto& item:state->steps)
                {
                    Player* member=Member(driver,item.first);Step& step=item.second;
                    if(!member || member->IsInCombat())
                    {state->failed=true;Finish(driver,*state,"premature-staging-combat");return;}
                    auto& motion=*member->GetMotionMaster();
                    MotionMaster::MovementScope movement(motion,MovementOwner::TrackedCone);
                    Point const here(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ());
                    if(!member->movespline->Finalized())
                    {
                        step.wait="active-spline";
                        arrived=false;
                        continue;
                    }
                    Point const goal=step.path.back();
                    if((here-goal).length()<=1.0f){step.wait="arrived";continue;}
                    arrived=false;
                    PlayerbotAI* ai=member->GetPlayerbotAI();
                    if(!ai->CanMove()){step.wait="cannot-move";continue;}
                    if(!ai->CanMoveDuringFsmCast()){step.wait="casting";continue;}
                    if(!motion.CanChangeMovement()){step.wait="movement-rejected";continue;}
                    Movement::PointsArray route=step.path;
                    if(step.moved)
                    {
                        // A native stop can end a spline before its destination.
                        // Resume toward the frozen firing point from here.
                        PathFinder finder(member,true);
                        if(!finder.calculate(here,goal,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())
                        {state->failed=true;Finish(driver,*state,"no-safe-ranged-resume-route");return;}
                        route=finder.getPath();
                    }
                    if(route.empty() || (route.back()-goal).length()>1.0f
                        || !maulgarmovement::Safe(maulgarmovement::Hazards(member),route)
                        || !maulgarmovement::Safe(maulgarmovement::IdleHazards(member),route))
                    {state->failed=true;Finish(driver,*state,"unsafe-ranged-staging-route");return;}
                    if(!motion.HoldBotPosition(MovementOwner::TrackedCone)){step.wait="hold-rejected";continue;}
                    step.wait="move-not-accepted";
                    if(maulgarmovement::LaunchStagingRoute(member,route))
                    {
                        sLog.outString("[MAULGAR-OPEN] phase=staging-%s bot=%u entry=%u spline=%u from=%.3f,%.3f,%.3f point=%.3f,%.3f,%.3f",
                            step.moved?"resume":"move",item.first,step.entry,member->movespline->GetId(),
                            here.x,here.y,here.z,goal.x,goal.y,goal.z);
                        step.moved=true;
                        step.wait="move-accepted";
                    }
                }
                if(!arrived)
                {
                    if(trace)TraceState(driver,*state,"staging-wait");
                    Schedule(driver,token);return;
                }
                // Re-measure native cast and flight times from the final positions.
                for(auto& item:state->steps)
                    if(!PlanStep(Member(driver,item.first),item.second.entry,item.second.tank,item.second,true))
                    {state->failed=true;Finish(driver,*state,"ranged-staging-not-in-range");return;}
                state->positioned=true;
                sLog.outString("[MAULGAR-OPEN] phase=ranged-staged casters=%zu tanks=%zu",state->steps.size(),state->tanks.size());
            }
            for(auto const& item:state->steps)
                if(Player* member=Member(driver,item.first))
                {
                    if(member->IsInCombat() || !member->movespline->Finalized())
                    {state->failed=true;Finish(driver,*state,"premature-combat-or-movement");return;}
                    if(member->HasGCD(nullptr) || member->IsNonMeleeSpellCasted(false,false,true))ready=false;
                }
                else {state->failed=true;Finish(driver,*state,"missing-opener");return;}
            for(auto const& md:state->misdirection)
            {
                Player* hunter=Member(driver,md.first);Player* tank=Member(driver,md.second);
                if(!hunter || !tank){state->failed=true;Finish(driver,*state,"missing-misdirection");return;}
                if(SpellAuraHolder* aura=hunter->GetSpellAuraHolder(34477);
                    aura && hunter->getHostileRefManager().GetThreatRedirectionTarget()==tank)
                {
                    if(!state->mdExpires.count(md.first))
                    {
                        state->mdExpires[md.first]=now+uint32(std::max(0,aura->GetAuraDuration()));
                        state->mdCharges[md.first]=aura->GetAuraCharges();
                    }
                    continue;
                }
                ready=false;
                uint32 const spell=hunter->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id","misdirection")->Get();
                if(spell && Cast(hunter,*state,spell,tank))
                    sLog.outString("[MAULGAR-OPEN] phase=misdirection hunter=%u tank=%u",md.first,md.second);
            }
            if(!ready){Schedule(driver,token);return;}
            uint32 lead=0;
            for(auto const& item:state->steps)lead=std::max(lead,item.second.contactMs);
            Step const& mage=state->steps.at(state->mage);
            uint32 const mageLead=mage.moveMs+mage.castMs;
            state->mageCombatAt=now+std::max(lead,mageLead)+250;
            for(auto const& md:state->mdExpires)
                if(int32(md.second-state->mageCombatAt)<5000)
                {state->failed=true;Finish(driver,*state,"misdirection-expires-before-opening");return;}
            for(auto& item:state->steps)
            {
                Step& step=item.second;
                step.begin=state->mageCombatAt+(item.first==state->mage?0:250)-step.contactMs;
                if(item.first==state->mage)step.begin=state->mageCombatAt-mageLead;
                // Hunters receive their release only from the mage's native SPELL_GO.
                bool const waitsForMage=state->misdirection.count(item.first)!=0;
                if(waitsForMage)step.begin=0;
                sLog.outString("[MAULGAR-OPEN] phase=scheduled bot=%u entry=%u tank=%u spell=%u move_ms=%u cast_ms=%u flight_ms=%u contact_ms=%u begin_ms=%u mage_combat_ms=%u wait_mage_launch=%u",
                    item.first,step.entry,uint32(step.tank),step.spell,step.moveMs,step.castMs,step.flightMs,step.contactMs,step.begin,state->mageCombatAt,uint32(waitsForMage));
            }
            state->scheduled=true;
        }
        bool all=true,mdDone=true;
        for(auto& item:state->steps)
        {
            Player* member=Member(driver,item.first);Step& step=item.second;
            if(!member){state->failed=true;Finish(driver,*state,"opener-unavailable");return;}
            if(state->misdirection.count(item.first) && !state->mageLaunched)
            {all=false;mdDone=false;continue;}
            if(int32(now-step.begin)<0){all=false;continue;}
            if(!step.sent)
            {
                if(!member->movespline->Finalized())
                {state->failed=true;Finish(driver,*state,"movement-after-staging");return;}
                Creature* target=maulgarmovement::Boss(driver,step.entry);
                if(!target){state->failed=true;Finish(driver,*state,"target-unavailable");return;}
                step.sent=Cast(member,*state,step.spell,target);
                if(step.sent)sLog.outString("[MAULGAR-OPEN] phase=cast bot=%u entry=%u spell=%u ms=%u",item.first,step.entry,step.spell,now);
            }
            all&=step.sent && (!step.tank || state->entered.count(item.first));
            if(state->misdirection.count(item.first) && member->HasAura(34477))
            {
                mdDone=false;
                if(SpellAuraHolder* aura=member->GetSpellAuraHolder(34477))
                    if(state->mdCharges[item.first]!=aura->GetAuraCharges())
                    {
                        state->mdCharges[item.first]=aura->GetAuraCharges();
                        sLog.outString("[MAULGAR-OPEN] phase=misdirection-charges hunter=%u remaining=%u",item.first,aura->GetAuraCharges());
                    }
                if(step.sent && !member->IsNonMeleeSpellCasted(false,false,true) && !member->HasGCD(nullptr))
                {
                    Creature* target=maulgarmovement::Boss(driver,step.entry);
                    SpellCastResult check=SPELL_CAST_OK;
                    bool const sent=target && step.followSpell && Cast(member,*state,step.followSpell,target,&check);
                    if(sent || trace)
                        sLog.outString("[MAULGAR-OPEN] phase=misdirection-follow hunter=%u entry=%u spell=%u sent=%u check=%u skill_issued=%u distance=%.3f remaining=%u",
                            item.first,step.entry,step.followSpell,uint32(sent),uint32(check),
                            uint32(member->GetPlayerbotAI()->SkillIssuedThisTick()),target?std::sqrt(member->GetDistance(target,true,DIST_CALC_NONE)):0,state->mdCharges[item.first]);
                }
            }
            else if(state->misdirection.count(item.first) && step.sent)
            {
                if(int32(now-state->mdExpires.at(item.first))>=0)
                {state->failed=true;Finish(driver,*state,"misdirection-expired");return;}
                if(state->mdCharges[item.first])
                {
                    state->mdCharges[item.first]=0;
                    sLog.outString("[MAULGAR-OPEN] phase=misdirection-ended hunter=%u before_expiry=1",item.first);
                }
            }
        }
        if(state->mageEntered && !state->reported)
        {
            unsigned tanks=0;uint32 last=state->mageEntered;
            for(auto const& item:state->tanks)
            {
                ++tanks;auto const entered=state->entered.find(item.first);
                if(entered!=state->entered.end() && int32(entered->second-last)>0)last=entered->second;
            }
            if(state->entered.size()==tanks || WorldTimer::getMSTimeDiff(state->mageEntered,now)>1000)
            {
                uint32 const elapsed=WorldTimer::getMSTimeDiff(state->mageEntered,last);
                state->failed|=state->entered.size()!=tanks || elapsed>1000;
                state->reported=true;
                sLog.outString("[MAULGAR-OPEN] phase=sync-result entered=%zu tanks=%u spread_ms=%u mage_first=%u pass=%u source=native-combat-edge",
                    state->entered.size(),tanks,elapsed,uint32(state->mageFirst),uint32(!state->failed));
            }
        }
        for(auto const& tank:state->tanks)all&=state->entered.count(tank.first)!=0;
        if(all && mdDone && state->reported){Finish(driver,*state,state->failed?"timing-failed":"opened");return;}
        Schedule(driver,token);
    }
    inline bool Start(Player* driver)
    {
        auto prep=maulgarmovement::CurrentPreparation(driver);
        if(!prep || !prep->solved || !prep->plan.valid)return false;
        if(prep->coordinator && !prep->coordinator->finished)return true;
        encountergroup::Plan locked;
        std::map<unsigned,unsigned> misdirection;
        bool automatic=false;
        std::uint64_t generation=0;
        if(!encountergroup::ReadyPlan(driver,locked,&misdirection,&automatic,&generation)
            || generation!=prep->dutyGeneration || !automatic)return false;
        Opening state;state.driver=driver->GetObjectGuid();state.token=maulgarmovement::Preparations().NextToken();
        state.started=WorldTimer::getMSTime();
        state.mage=prep->plan.owners.at(18832);
        for(auto const& owner:prep->plan.owners)state.tanks[owner.second]=owner.first;
        for(auto const& shared:prep->plan.coOwners)
            for(unsigned guid:shared.second)state.tanks[guid]=shared.first;
        for(auto const& tank:state.tanks)
            if(tank.second==18832 || tank.second==18835)state.steps[tank.first]={tank.second};
        for(auto& item:state.steps)item.second.tank=true;
        for(auto const& md:misdirection)
        {
            uint32 entry=0;
            for(auto const& owner:prep->plan.owners)if(owner.second==md.second)entry=owner.first;
            if(!entry)return false;
            state.misdirection[md.first]=md.second;state.steps[md.first]={entry};
        }
        prep->opening=true; // the coordinator stages only ranged casters, keeping receivers in place
        prep->coordinator=std::make_shared<Opening>(std::move(state));
        sLog.outString("[MAULGAR-OPEN] raid=%u phase=started instance=%u plan=%llu token=%llu",
            driver->GetGroup()->GetId(),driver->GetInstanceId(),static_cast<unsigned long long>(prep->generation),
            static_cast<unsigned long long>(prep->coordinator->token));
        Schedule(driver,prep->coordinator->token);
        return true;
    }
    inline bool OwnsAI(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();auto state=Current(bot);if(!state)return false;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(state->mageEntered && PlayerbotAI::IsHeal(bot))return false;
        if(state->tanks.count(bot->GetGUIDLow()) && state->entered.count(bot->GetGUIDLow())
            && state->mageEntered)return false;
        if(step!=state->steps.end() && !step->second.tank && step->second.sent && !bot->HasAura(34477))return false;
        bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::TrackedCone);
        return true;
    }
}
