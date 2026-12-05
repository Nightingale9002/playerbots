#include "playerbot/playerbot.h"
#include "playerbot/NightbaneTactics.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterGroupPlan.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Groups/Group.h"
#include <algorithm>
#include <cmath>

namespace ai::nightbane
{
    namespace
    {
        constexpr uint32 Boss = 17225, Skeleton = 17261;
        // Native creature_movement_template path 1, point 6. Resolve floor Z
        // through the shared terrain query, including during the introduction.
        constexpr float GroundX = -11162.2f, GroundY = -1900.33f;
        constexpr float StackX = -11160.13f, StackY = -1875.0f;
        enum class Phase : uint32 { Intro, Ground, Air, Takeoff, Landing };
        struct Fight
        {
            Creature* boss = nullptr;
            Player* main = nullptr;
            Player* adds = nullptr;
            Phase phase = Phase::Intro;
            float groundX=GroundX,groundY=GroundY;
            std::vector<Player*> members;
            std::vector<uint32> roster; // Frozen pull order, including fallen members.
        };

        bool Member(Player* p, Player* scope)
        {
            return p && p->IsInWorld() && p->IsAlive() && p->IsInMap(scope)
                && p->GetGroup() == scope->GetGroup();
        }
        Fight Find(Player* bot)
        {
            Fight out;
            if (!bot || !bot->IsInWorld() || !bot->GetGroup() || bot->GetMapId() != 532
                || std::hypot(bot->GetPositionX()-GroundX, bot->GetPositionY()-GroundY) > 90.0f) return out;
            auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss = instance ? instance->GetSingleCreatureFromStorage(Boss) : nullptr;
            if (!boss || !boss->IsAlive() || !boss->AI()) return out;
            encountergroup::Plan plan;
            if (!encountergroup::ReadyPlan(bot, plan) || !plan.owners.count(Boss)) return out;
            for (auto const& member:plan.membership) out.roster.push_back(member.first);
            std::vector<Player*> tanks;
            for (GroupReference* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
                if (Player* p=ref->getSource(); Member(p,bot) && plan.membership.count(p->GetGUIDLow()))
                {
                    out.members.push_back(p);
                    bool tank=false, healer=false; int spec=0;
                    if (encountergroup::ReadyRole(p,boss,tank,healer,spec) ? tank : PlayerbotAI::IsTank(p))
                        tanks.push_back(p);
                }
            std::sort(out.members.begin(),out.members.end(),[](Player* a,Player* b){return a->GetGUIDLow()<b->GetGUIDLow();});
            for (Player* p:tanks) if (p->GetGUIDLow()==plan.owners.at(Boss)) out.main=p;
            if (!out.main && !tanks.empty()) out.main=*std::min_element(tanks.begin(),tanks.end(),
                [](Player* a,Player* b){return a->GetGUIDLow()<b->GetGUIDLow();});
            if (!out.main) return {};
            for (Player* p:tanks) if (p!=out.main && (!out.adds || p->getClass()==CLASS_PALADIN)) out.adds=p;
            if (!out.adds) out.adds=out.main;
            out.boss=boss;
            uint32 const native=boss->AI()->GetScriptData();
            out.phase=Phase(native&0xff);
            if (!(native>>8)) {out.groundX=-11142.7f;out.groundY=-1891.19f;}
            return out;
        }
        bool Air(Fight const& f) { return f.phase==Phase::Air || f.phase==Phase::Takeoff; }
        void Trace(Player* bot,Fight const& f)
        {
            if (bot!=f.main || !std::getenv("BOT_KARA_AUDIT")) return;
            static thread_local std::map<uint32,uint32> at;
            uint32 const now=WorldTimer::getMSTime();
            if (at[bot->GetGUIDLow()] && WorldTimer::getMSTimeDiff(at[bot->GetGUIDLow()],now)<1000) return;
            at[bot->GetGUIDLow()]=now?now:1;
            Spell* cast=f.boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast) cast=f.boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            sLog.outError("[NIGHTBANE-STATE] tick=%u inst=%u phase=%u hp=%u maxhp=%u combat=%u victim=%u main=%u adds=%u x=%.3f y=%.3f z=%.3f orientation=%.4f cast=%u remaining=%u castTarget=%u boneTarget=%u",
                now,bot->GetInstanceId(),f.boss->AI()->GetScriptData(),f.boss->GetHealth(),f.boss->GetMaxHealth(),
                uint32(f.boss->IsInCombat()),f.boss->GetVictim()?f.boss->GetVictim()->GetGUIDLow():0,
                f.main->GetGUIDLow(),f.adds->GetGUIDLow(),f.boss->GetPositionX(),f.boss->GetPositionY(),f.boss->GetPositionZ(),f.boss->GetOrientation(),
                cast?cast->m_spellInfo->Id:0,cast?cast->GetCastedTime():0,
                cast?cast->m_targets.getUnitTargetGuid().GetCounter():0,
                f.boss->GetChannelObject()?f.boss->GetChannelObject()->GetGUIDLow():0);
            for (Player* p:f.members)
                sLog.outError("[NIGHTBANE-MEMBER] tick=%u inst=%u guid=%u hp=%u mana=%u combat=%u threat=%.1f x=%.3f y=%.3f z=%.3f fear=%u tankLos=%u",
                    now,bot->GetInstanceId(),p->GetGUIDLow(),p->GetHealth(),p->GetPower(POWER_MANA),uint32(p->IsInCombat()),
                    f.boss->getThreatManager().getThreat(p),p->GetPositionX(),p->GetPositionY(),p->GetPositionZ(),
                    uint32(p->HasAuraType(SPELL_AURA_MOD_FEAR)),uint32(p->IsWithinLOSInMap(f.main,true)));
        }
        bool AddsPresent(Player* bot)
        {
            for (Unit* p:partypos::ScanHostiles(bot,60.0f))
                if (p->GetEntry()==Skeleton && p->IsAlive() && partypos::EngagedByParty(bot,p)) return true;
            return false;
        }
        bool FreeToCollect(Player* bot, Fight const& f)
        {
            return f.boss->GetChannelObject()!=bot && AddsPresent(bot) && (bot==f.adds || (Air(f) && bot!=f.main && !PlayerbotAI::IsHeal(bot)
                && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot)));
        }
        bool Los(Player* from, G3D::Vector3 const& to, Player* moving)
        {
            float const dx=from->GetPositionX()-to.x,dy=from->GetPositionY()-to.y,dz=from->GetPositionZ()-to.z;
            return dx*dx+dy*dy+dz*dz<=38.0f*38.0f
                && from->IsWithinLOS(to.x,to.y,to.z+moving->GetCollisionHeight(),true);
        }
        bool Covered(Player* bot, Fight const& f, G3D::Vector3 const& point)
        {
            if (PlayerbotAI::IsHeal(bot))
            {
                Player* tank=Air(f)?f.adds:f.main;
                return tank==bot || Los(tank,point,bot);
            }
            for (Player* p:f.members) if (PlayerbotAI::IsHeal(p) && Los(p,point,bot)) return true;
            return false;
        }
        bool PointAllowed(Player* bot, Fight const& f, G3D::Vector3 const& point)
        {
            if (!Covered(bot,f,point)) return false;
            if (!bot->IsInCombat()) return true;
            float const dx=point.x-f.boss->GetPositionX(),dy=point.y-f.boss->GetPositionY();
            float const dz=point.z-f.boss->GetPositionZ();
            // Keep well inside the native 60-yard Fireball Barrage threshold.
            if (dx*dx+dy*dy+dz*dz>50.0f*50.0f) return false;
            if (f.phase!=Phase::Ground || f.boss->GetVictim()!=f.main) return true;
            if (bot==f.main)
            {
                // Evaluate the head direction produced by each tank waypoint.
                // A tank route cannot sweep the breath across the living raid.
                float const length=std::hypot(dx,dy);
                if (length<1.0f) return false;
                for (Player* p:f.members) if (p!=bot)
                {
                    float const px=p->GetPositionX()-f.boss->GetPositionX(),py=p->GetPositionY()-f.boss->GetPositionY();
                    float const d=std::hypot(px,py);
                    if (d>1.0f && d<30.0f && (px*dx+py*dy)/(d*length)>0.5f) return false;
                }
                return true;
            }
            // Side sectors leave a margin around both the 82-degree breath
            // cone and the rear sweep; the live facing, not a player's facing.
            float const d=std::hypot(dx,dy);
            return d>1.0f && std::fabs((dx*std::cos(f.boss->GetOrientation())
                +dy*std::sin(f.boss->GetOrientation()))/d)<0.5f;
        }
        bool MakeSlot(Player* bot, Fight const& f, partypos::Slot& out)
        {
            if (!f.boss || FreeToCollect(bot,f)) return false;
            bool const air=Air(f);
            bool const tank=bot==f.main;
            auto const it=std::find(f.roster.begin(),f.roster.end(),bot->GetGUIDLow());
            if (it==f.roster.end()) return false;
            size_t const index=size_t(it-f.roster.begin());
            float cx=f.groundX,cy=f.groundY;
            float bearing=tank?-M_PI_F/2:((index%2)?0.0f:M_PI_F);
            bool const melee=bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot) && !PlayerbotAI::IsHeal(bot);
            float radius=tank?5.0f:melee?8.0f:12.0f;
            if (bot->IsInCombat() && f.phase==Phase::Ground && f.boss->GetVictim()==f.main)
            {
                // Follow the live head after a fear or tank displacement. Fixed
                // world-axis slots can all fall inside the rejected head/tail
                // sectors once the dragon turns. Preserve the tank head angle.
                bearing=f.boss->GetOrientation();
                if (!tank)
                {
                    cx=f.boss->GetPositionX();cy=f.boss->GetPositionY();
                    bearing+=(index%2)?M_PI_F/2:-M_PI_F/2;
                }
            }
            if (air)
            {
                cx=StackX;cy=StackY;
                bearing=float(index)*2*M_PI_F/float(std::max(size_t(1),f.roster.size()));
                radius=f.boss->GetChannelObject()==bot?13.0f:2.0f;
            }
            else if (!tank)
                bearing+=float(int(index/2)%3-1)*0.22f;
            // This is destination selection only. Every issued route uses the
            // public navigation, hazard escape and movement ownership pipeline.
            for (float extra:{0.0f,3.0f,6.0f})
                for (float turn:{0.0f,0.15f,-0.15f,0.3f,-0.3f})
                {
                    G3D::Vector3 p(cx+(radius+extra)*std::cos(bearing+turn),
                        cy+(radius+extra)*std::sin(bearing+turn),bot->GetPositionZ());
                    if (!partypos::TerrainOK(bot->GetMap(),p.z,p.x,p.y,p.z)
                        || !partypos::SafeFromHazards(bot,p.x,p.y) || !PointAllowed(bot,f,p)) continue;
                    out.guid=bot->GetGUIDLow();out.role=PlayerbotAI::IsHeal(bot)?partypos::ROLE_HEALER:
                        tank?partypos::ROLE_TANK:melee?partypos::ROLE_MELEE:partypos::ROLE_RANGED;
                    out.x=p.x;out.y=p.y;out.z=p.z;return true;
                }
            return false;
        }
    }
    bool Active(Player* bot)
    {
        auto const f=Find(bot);return f.boss && !FreeToCollect(bot,f);
    }
    bool Airborne(Player* bot) { auto const f=Find(bot);return f.boss && Air(f); }
    Player* MainTank(Player* bot) { return Find(bot).main; }
    bool Slot(Player* bot,partypos::Slot& out) { return MakeSlot(bot,Find(bot),out); }
    bool Handles(Player* bot,Unit* target)
    {
        if (!bot || !target || target->GetMapId()!=532 || !target->IsInMap(bot)
            || (target->GetEntry()!=Boss && target->GetEntry()!=Skeleton)) return false;
        auto const f=Find(bot);
        return f.boss && (target==f.boss || (target->IsWithinDistInMap(f.boss,65.0f)
            && partypos::EngagedByParty(bot,target)));
    }
    Player* Owner(Player* bot,Unit* target)
    {
        auto const f=Find(bot);return !f.boss || !target?nullptr:target==f.boss?f.main:f.adds;
    }
    bool IsTank(Player* bot,Unit* patient)
    {
        auto const f=Find(bot);return f.boss && patient && (patient==f.main || patient==f.adds);
    }
    bool AllowsTarget(Player* bot,Unit* target)
    {
        if (!target || target->GetEntry()!=Boss || target->GetMapId()!=532) return true;
        auto const f=Find(bot);if (!f.boss || target!=f.boss) return true;
        if (f.phase!=Phase::Ground) return false;
        if (PlayerbotAI::IsTank(bot)) return true;
        return f.boss->GetVictim()==f.main && PointAllowed(bot,f,
            {bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()});
    }
    bool RouteAllowed(Player* bot,Movement::PointsArray const& path)
    {
        auto const f=Find(bot);if (!f.boss) return true;
        if (path.empty()) return false;
        bool admitted=PointAllowed(bot,f,path.front());
        for (size_t i=1;i<path.size();++i)
        {
            auto const delta=path[i]-path[i-1];
            unsigned const samples=std::max(1u,unsigned(std::ceil(delta.length()/1.0f)));
            for (unsigned step=1;step<=samples;++step)
            {
                bool const safe=PointAllowed(bot,f,path[i-1]+delta*(float(step)/samples));
                if (admitted && !safe) return false;
                admitted|=safe;
            }
        }
        return PointAllowed(bot,f,path.back());
    }
    bool Tick(PlayerbotAI* ai,bool& moving)
    {
        moving=false;Player* bot=ai?ai->GetBot():nullptr;
        auto const f=Find(bot);
        if (!f.boss || FreeToCollect(bot,f)) return false;
        Trace(bot,f);
        MotionMaster::MovementScope owner(*bot->GetMotionMaster(),MovementOwner::Mechanic);
        if (!bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::Mechanic)) return true;
        partypos::Slot slot;
        if (!MakeSlot(bot,f,slot)) return true;
        spread::Point goal{slot.x,slot.y,slot.z};
        if (bot==f.main && f.phase==Phase::Ground && f.boss->GetVictim()==bot)
        {
            encounterposition::FixedBossPoint drive;
            drive.boss=f.boss;drive.center={f.groundX,f.groundY,slot.z};drive.seat=goal;
            drive.steerHazards=true;
            encounterposition::DriveBossToPoint(ai,bot,drive,MovementOwner::Mechanic,
                encounterposition::SeatAdjustAt()[bot->GetGUIDLow()],encounterposition::SeatLogAt()[bot->GetGUIDLow()]);
            moving=bot->IsMoving();return true;
        }
        if (std::hypot(bot->GetPositionX()-slot.x,bot->GetPositionY()-slot.y)<=1.25f)
        {
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Mechanic);
            return true;
        }
        if (!ai->CanMove()) return true;
        if (Air(f) || f.phase==Phase::Landing) bot->InterruptNonMeleeSpells(false);
        if (bot->IsNonMeleeSpellCasted(false,false,true)) return true;
        moving=encounterposition::MoveToPoint(bot,goal,
            [bot](Movement::PointsArray const& path){return RouteAllowed(bot,path);},f.boss);
        return true;
    }
    bool FormationReady(Player* bot)
    {
        auto const f=Find(bot);if (!f.boss) return true;
        for (Player* p:f.members)
        {
            partypos::Slot slot;
            if (!MakeSlot(p,f,slot) || std::hypot(p->GetPositionX()-slot.x,p->GetPositionY()-slot.y)>2.0f) return false;
        }
        return true;
    }
}
