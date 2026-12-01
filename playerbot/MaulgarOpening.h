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
    };
    struct Opening
    {
        ObjectGuid driver;
        std::map<unsigned,Step> steps;
        std::map<unsigned,unsigned> misdirection; // hunter -> physical tank
        std::map<unsigned,uint32> mdExpires,mdCharges;
        std::map<unsigned,uint32> entered;
        uint32 token=0,mage=0,mageImpact=0,mageEntered=0;
        bool scheduled=false,finished=false,failed=false,mageFirst=true,reported=false,emitting=false;
        unsigned emitter=0;
    };
    inline std::map<maulgarmovement::PreparationKey,Opening>& Openings()
    {static thread_local std::map<maulgarmovement::PreparationKey,Opening> states;return states;}
    inline Opening* Current(Player* bot)
    {
        if(!bot || !bot->IsInWorld() || bot->GetMapId()!=565 || !bot->GetGroup())return nullptr;
        auto const it=Openings().find({bot->GetInstanceId(),bot->GetGroup()->GetId()});
        if(it==Openings().end() || it->second.finished)return nullptr;
        return &it->second;
    }
    inline void NativeCombatStart(Unit* unit,Unit* enemy)
    {
        Player* bot=unit && unit->IsPlayer()?static_cast<Player*>(unit):nullptr;
        Opening* state=Current(bot);if(!state)return;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(step==state->steps.end() || !step->second.tank)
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
            bot->GetGUIDLow(),step->second.entry,enemy?enemy->GetEntry():0,now,state->mageEntered);
    }
    inline Player* Member(Player* driver,unsigned guid)
    {
        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
        return member && member->IsAlive() && member->IsInWorld() && member->IsInMap(driver)
            && member->GetGroup()==driver->GetGroup() && member->GetPlayerbotAI()
            && !member->isRealPlayer() && !member->IsBeingTeleported() && !member->HasCharmer()?member:nullptr;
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
            member->RemoveAurasDueToSpell(spell);
            sLog.outString("[MAULGAR-OPEN] phase=cancel-salvation bot=%u spell=%u",member->GetGUIDLow(),spell);
        }
        for(auto const& item:member->GetSpellAuraHolderMap())if(Salvation(item.second->GetSpellProto()))return false;
        return true;
    }
    inline bool Reserved(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target)
    {
        Opening* state=Current(bot);
        if(!state || caster!=bot || !target || !spell)return false;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(step==state->steps.end() || target!=maulgarmovement::Boss(bot,step->second.entry))return false;
        if(step->second.spell==spell->Id)
            return step->second.sent || (state->emitting && state->emitter==bot->GetGUIDLow());
        // The remaining native MD charges must go to the same physical tank.
        return state->misdirection.count(bot->GetGUIDLow()) && bot->HasAura(34477)
            && ((state->emitting && state->emitter==bot->GetGUIDLow())
                || step->second.followSpell==spell->Id);
    }
    inline bool AllowsAttack(Player* bot,Unit* caster,Unit* target)
    {
        Opening* state=Current(bot);
        if(!state || !target || bot->IsFriend(target))return true;
        // Ranged openers are spells; ordinary swings/pets cannot start early.
        return caster==bot && state->steps.count(bot->GetGUIDLow())
            && state->steps.at(bot->GetGUIDLow()).sent && state->mageEntered;
    }
    inline bool AllowsSpell(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target)
    {
        Opening* state=Current(bot);
        if(!state || bot->IsFriend(target))return true;
        // Native shield theft and emergency interrupts must remain available
        // while the hunters consume their three redirection charges.
        if(state->mageEntered && bot->GetGUIDLow()==state->mage && caster==bot
            && target->GetEntry()==18832 && target->HasAura(33054))
            for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
                if(spell->Effect[i]==SPELL_EFFECT_STEAL_BENEFICIAL_BUFF)return true;
        if(state->reported && state->steps.count(bot->GetGUIDLow())
            && state->steps.at(bot->GetGUIDLow()).tank && state->steps.at(bot->GetGUIDLow()).sent)return true;
        return Reserved(bot,caster,spell,target);
    }
    inline float PathLength(Movement::PointsArray const& path)
    {
        float length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();return length;
    }
    inline uint32 ContactTime(Player* bot,Movement::PointsArray const& path,uint32 impact)
    {
        float walked=0,best=std::numeric_limits<float>::max();
        auto hazards=maulgarmovement::IdleHazards(bot);
        for(auto& hazard:hazards)hazard.radius-=2.0f; // native boundary, without staging margin
        for(size_t i=1;i<path.size();++i)
        {
            Point const delta=path[i]-path[i-1];float const length=delta.length();
            for(auto const& hazard:hazards)
            {
                float t=0;
                if(!hazard.Inside(path[i-1]))
                {
                    float const x=path[i-1].x-hazard.center.x,y=path[i-1].y-hazard.center.y;
                    float const a=delta.x*delta.x+delta.y*delta.y,b=x*delta.x+y*delta.y;
                    float const disc=b*b-a*(x*x+y*y-hazard.radius*hazard.radius);
                    if(a<0.00001f || disc<0)continue;
                    t=(-b-std::sqrt(disc))/a;if(t<0 || t>1)continue;
                }
                best=std::min(best,walked+length*t);
            }
            walked+=length;
        }
        if(best==std::numeric_limits<float>::max())return impact;
        return std::min(impact,uint32(1000.0f*best/bot->GetSpeed(MOVE_RUN)));
    }
    inline bool PlanStep(Player* bot,uint32 entry,bool tank,Step& step)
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
        float const radius=maximum-CONTACT_DISTANCE-1.0f;
        if(radius<=minimum+CONTACT_DISTANCE)return false;
        Movement::PointsArray candidates{start};
        float const base=std::atan2(start.y-center.y,start.x-center.x);
        for(unsigned i=0;i<32;++i)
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
            PathFinder finder(bot,true);
            if(!finder.calculate(start,point,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())continue;
            Movement::PointsArray path=finder.getPath();if(path.empty())continue;
            // The timed approach may enter aggro range, but never the Maulgar
            // front or Krosh's Blast Wave. Mage precasting stays outside aggro.
            if(!maulgarmovement::Safe(maulgarmovement::Hazards(bot),path)
                || (entry==18832 && !maulgarmovement::Safe(maulgarmovement::IdleHazards(bot),path)))continue;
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
        step.contactMs=ContactTime(bot,step.path,step.moveMs+step.castMs+step.flightMs);
        return entry!=18832 || step.castMs>0;
    }
    inline void Finish(Player* driver,Opening& state,char const* reason)
    {
        state.finished=true;
        auto const prep=maulgarmovement::Preparations().find({driver->GetInstanceId(),driver->GetGroup()->GetId()});
        if(prep!=maulgarmovement::Preparations().end()){prep->second.opening=false;prep->second.refreshed=0;}
        for(auto const& item:state.steps)
            if(Player* member=Member(driver,item.first))
                member->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::TrackedCone);
        if(PullStrategy* pull=PullStrategy::Get(driver->GetPlayerbotAI()))pull->OnPullEnded();
        sLog.outString("[MAULGAR-OPEN] raid=%u phase=finished reason=%s failed=%u",
            driver->GetGroup()->GetId(),reason,uint32(state.failed));
    }
    inline void Pulse(Unit& owner,uint32 token);
    inline void Schedule(Player* driver,uint32 token)
    {
        driver->m_events.AddEvent(new UnitLambdaEvent(*driver,[token](Unit& owner){Pulse(owner,token);}),
            driver->m_events.CalculateTime(20));
    }
    inline bool Cast(Player* bot,Opening& state,uint32 spell,Unit* target)
    {
        state.emitting=true;state.emitter=bot->GetGUIDLow();
        PlayerbotAI* ai=bot->GetPlayerbotAI();
        sServerFacade.SetFacingTo(bot,target);
        bool const result=!ai->SkillIssuedThisTick() && ai->CanCastSpell(spell,target,EFFECT_MASK_ALL)
            && ai->CastSpell(spell,target,nullptr,false);
        state.emitting=false;state.emitter=0;
        return result;
    }
    inline void Pulse(Unit& owner,uint32 token)
    {
        Player* driver=owner.IsPlayer()?static_cast<Player*>(&owner):nullptr;
        Opening* state=Current(driver);if(!state || state->token!=token)return;
        uint32 const now=WorldTimer::getMSTime();
        if(!Member(driver,driver->GetGUIDLow())){Finish(driver,*state,"driver-unavailable");return;}
        if(WorldTimer::getMSTimeDiff(token,now)>25000){state->failed=true;Finish(driver,*state,"opening-timeout");return;}
        if(!state->scheduled)
        {
            bool ready=true;
            for(auto const& item:state->steps)
                if(Player* member=Member(driver,item.first))
                {
                    if(item.second.tank && !CancelSalvation(member))ready=false;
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
            for(auto& item:state->steps)
            {
                Player* member=Member(driver,item.first);
                if(!PlanStep(member,item.second.entry,item.second.tank,item.second))
                {state->failed=true;Finish(driver,*state,"no-timed-route-or-spell");return;}
                lead=std::max(lead,item.second.contactMs);
            }
            Step const& mage=state->steps.at(state->mage);
            uint32 const mageLead=mage.moveMs+mage.castMs+mage.flightMs;
            state->mageImpact=now+std::max(lead,mageLead)+250;
            for(auto const& md:state->mdExpires)
                if(int32(md.second-state->mageImpact)<5000)
                {state->failed=true;Finish(driver,*state,"misdirection-expires-before-opening");return;}
            for(auto& item:state->steps)
            {
                Step& step=item.second;
                step.begin=state->mageImpact+(item.first==state->mage?0:250)-step.contactMs;
                // Mage contact is its first spell impact; no proximity pull.
                if(item.first==state->mage)step.begin=state->mageImpact-mageLead;
                sLog.outString("[MAULGAR-OPEN] phase=scheduled bot=%u entry=%u tank=%u spell=%u move_ms=%u cast_ms=%u flight_ms=%u contact_ms=%u begin_ms=%u mage_impact_ms=%u",
                    item.first,step.entry,uint32(step.tank),step.spell,step.moveMs,step.castMs,step.flightMs,step.contactMs,step.begin,state->mageImpact);
            }
            state->scheduled=true;
        }
        bool all=true,mdDone=true;
        for(auto& item:state->steps)
        {
            Player* member=Member(driver,item.first);Step& step=item.second;
            if(!member){state->failed=true;Finish(driver,*state,"opener-unavailable");return;}
            if(int32(now-step.begin)<0){all=false;continue;}
            auto& motion=*member->GetMotionMaster();
            MotionMaster::MovementScope movement(motion,MovementOwner::TrackedCone);
            if(!step.moved)
            {
                motion.HoldBotPosition(MovementOwner::TrackedCone);
                if(step.path.size()>1 && step.moveMs>0)motion.MovePath(step.path,FORCED_MOVEMENT_RUN,false,false);
                step.moved=true;
            }
            if(!member->movespline->Finalized()){all=false;continue;}
            if(!step.sent)
            {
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
                if(step.sent && !member->IsNonMeleeSpellCasted(false,false,true))
                {
                    Creature* target=maulgarmovement::Boss(driver,step.entry);
                    uint32 const shot=member->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get();
                    step.followSpell=shot;
                    if(target && shot)Cast(member,*state,shot,target);
                }
            }
            else if(state->misdirection.count(item.first) && step.sent)
            {
                if(int32(now-state->mdExpires.at(item.first))>=0)
                {state->failed=true;Finish(driver,*state,"misdirection-expired");return;}
            }
        }
        if(state->mageEntered && !state->reported)
        {
            unsigned tanks=0;uint32 last=state->mageEntered;
            for(auto const& item:state->steps)if(item.second.tank)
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
        if(all && mdDone && state->reported){Finish(driver,*state,state->failed?"timing-failed":"opened");return;}
        Schedule(driver,token);
    }
    inline bool Start(Player* driver)
    {
        if(Current(driver))return true;
        maulgarmovement::Preparation* prep=maulgarmovement::CurrentPreparation(driver);
        if(!prep || !prep->solved || !prep->plan.valid)return false;
        Opening state;state.driver=driver->GetObjectGuid();state.token=WorldTimer::getMSTime();
        state.mage=prep->plan.owners.at(18832);
        for(auto const& owner:prep->plan.owners)state.steps[owner.second]={owner.first};
        for(auto const& shared:prep->plan.coOwners)
            for(unsigned guid:shared.second)state.steps[guid]={shared.first};
        for(auto& item:state.steps)item.second.tank=true;
        std::vector<unsigned> hunters;
        for(auto const& member:prep->plan.membership)
            if(Player* player=Member(driver,member.first);player && player->getClass()==CLASS_HUNTER)hunters.push_back(member.first);
        if(hunters.size()!=3)return false;
        unsigned i=0;
        for(uint32 entry:{18831u,18834u,18836u})
        {
            unsigned const hunter=hunters[i++];state.misdirection[hunter]=prep->plan.owners.at(entry);
            state.steps[hunter]={entry};
        }
        prep->opening=true; // movement now follows the timed paths, not idle-aggro detours
        auto& saved=Openings()[{driver->GetInstanceId(),driver->GetGroup()->GetId()}];saved=std::move(state);
        Schedule(driver,saved.token);
        return true;
    }
    inline bool OwnsAI(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();Opening* state=Current(bot);if(!state)return false;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(state->mageEntered && PlayerbotAI::IsHeal(bot))return false;
        if(step!=state->steps.end() && step->second.tank && step->second.sent
            && bot->IsInCombat() && state->mageEntered)return false;
        if(step!=state->steps.end() && !step->second.tank && step->second.sent && !bot->HasAura(34477))return false;
        bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::TrackedCone);
        return true;
    }
}
