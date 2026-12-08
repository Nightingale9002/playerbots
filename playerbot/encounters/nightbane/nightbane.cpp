#include "playerbot/playerbot.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterGroupPlan.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/strategy/DpsFsm.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Groups/Group.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <memory>
#include <limits>
#include <set>
#include <cstring>
#include <tuple>

namespace ai::nightbane
{
    namespace
    {
        constexpr uint32 Boss = 17225, Skeleton = 17261;
        // Native creature_movement_template path 1, point 6. Resolve floor Z
        // through the shared terrain query, including during the introduction.
        constexpr float GroundX = -11162.2f, GroundY = -1900.33f;
        enum class Phase : uint32 { Intro, Ground, Air, Takeoff, Landing };
        struct Fight
        {
            Creature* boss = nullptr;
            Player* main = nullptr;
            Player* adds = nullptr;
            Phase phase = Phase::Intro;
            float groundX=GroundX,groundY=GroundY;
            uint64 generation=0;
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
            if (!encountergroup::ReadyPlan(bot, plan,nullptr,nullptr,&out.generation) || !plan.owners.count(Boss)) return out;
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
            // The planned main tank recovers the boss after a landing threat
            // reset; temporary aggro must not turn the collector into main tank.
            if (!out.main) return {};
            for (Player* p:tanks) if (p!=out.main && (!out.adds || p->getClass()==CLASS_PALADIN)) out.adds=p;
            if (!out.adds) out.adds=out.main;
            out.boss=boss;
            uint32 const native=boss->AI()->GetScriptData();
            out.phase=Phase(native&0xff);
            if (!(native>>8)) {out.groundX=-11142.7f;out.groundY=-1891.19f;}
            return out;
        }
        bool NativeSkeleton(Fight const& f,Unit* target)
        {
            return f.boss && f.boss->IsInCombat() && target->GetEntry()==Skeleton
                && target->GetSpawnerGuid()==f.boss->GetObjectGuid();
        }
        // Every placement constant lives here.  They only work together: a
        // ranged seat may sit on the admission boundary because admission of
        // a standing bot tolerates the Tick() seat dead zone, and the ranged
        // grid lower bound must stay well inside the seat ring.  The asserts
        // stop a future edit from re-creating either trap (a seat 0.04 yards
        // outside the area blocks every boss target; a hold inside the melee
        // ring makes every ranged spell fail as TOO_CLOSE).
        struct Geometry
        {
            static constexpr float AdmissionRadius=36.0f; // ground work area, including range slack
            static constexpr float AirBarrageRange=60.0f; // native planar combat-reach distance
            static constexpr float SeatDeadZone=botmove::MoveOptions{}.tolerance;
            static constexpr float RangedSeatRadius=AdmissionRadius;
            // The only lower bound is the melee exclusion: standing inside the
            // boss's combined combat reach is what the mechanic forbids, not an
            // 18-yard band.  The 36-yard admission radius stays.
            static constexpr float MeleeMargin=1.0f;
            static constexpr float HealerSeatRadius=25.0f;
            static constexpr float MeleeSeatRadius=8.0f;
            static constexpr float TankSeatRadius=5.0f;
            static constexpr float LosRadius=38.0f;
            static_assert(RangedSeatRadius-AdmissionRadius<=SeatDeadZone,
                "a seat outside the admission radius needs matching placement slack");
        };
        constexpr float LocalRadius=Geometry::AdmissionRadius;
        bool Air(Fight const& f) { return f.phase==Phase::Air || f.phase==Phase::Takeoff; }
        bool RetreatingVictim(Player* bot,Fight const& f)
        {
            return bot && f.boss && bot!=f.main && f.boss->GetVictim()==bot
                && (f.phase==Phase::Landing || f.phase==Phase::Ground);
        }
        bool GroundMelee(Player* bot,Fight const& f)
        {
            return (f.phase==Phase::Intro || f.phase==Phase::Landing || f.phase==Phase::Ground)
                && bot!=f.main && bot!=f.adds
                && !RetreatingVictim(bot,f)
                && !PlayerbotAI::IsHeal(bot) && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot);
        }
        size_t SeatIndex(Player* member,Fight const& f)
        {
            return size_t(std::find(f.roster.begin(),f.roster.end(),member->GetGUIDLow())-f.roster.begin());
        }
        // Tick() uses the common move tolerance, so admission of the
        // standing position tolerates the same drift; a seat placed on the
        // exact local radius must not turn a few centimetres of carry drift
        // into "cannot attack".
        float SeatRadius(Player* member,Fight const& f)
        {
            // Tank points control the head from the live boss position;
            // the boss itself has no required destination.
            bool const melee=member->GetPlayerbotAI() && member->GetPlayerbotAI()->IsMelee(member)
                && !PlayerbotAI::IsHeal(member);
            return member==f.main?Geometry::TankSeatRadius:melee?Geometry::MeleeSeatRadius:PlayerbotAI::IsHeal(member)?Geometry::HealerSeatRadius:Geometry::RangedSeatRadius;
        }
        float SeatBearing(Player* member,Fight const& f,float head)
        {
            if (member==f.main) return head;
            size_t const index=SeatIndex(member,f);
            return head+((index%2)?M_PI_F/2:-M_PI_F/2)+float(int(index/2)%3-1)*0.22f;
        }
        // Terrace centre fitted from the native floor boundary (terrainprobe).
        // The tank's two seats lie on the inner/outer radial, never on the
        // dragon's live heading or another member's current position.
        constexpr float TerraceX=-11126.0f,TerraceY=-1923.7f;
        constexpr int FirstAngle=1,LastAngle=95; // The two locked doors: 3..285 degrees.
        constexpr float InnerRadius=20.0f,OuterRadius=50.0f,GridStep=M_PI_F/60.0f;
        struct TerraceGrid
        {
            ObjectGuid boss;
            uint64 generation=0;
            std::map<std::pair<unsigned,int>,G3D::Vector3> points;
        };
        std::shared_ptr<TerraceGrid const> FrozenGrid(Player* bot,Fight const& f)
        {
            static std::mutex mutex;
            static std::map<std::pair<uint32,uint32>,std::shared_ptr<TerraceGrid>> grids;
            std::lock_guard<std::mutex> lock(mutex);
            auto& grid=grids[{bot->GetInstanceId(),bot->GetGroup()->GetId()}];
            if (grid && grid->boss==f.boss->GetObjectGuid() && grid->generation==f.generation) return grid;
            grid=std::make_shared<TerraceGrid>();grid->boss=f.boss->GetObjectGuid();grid->generation=f.generation;
            // Static endpoints, not straight edges: core navigation may go around
            // the concave wall. Freeze one connected floor component per pull.
            float seedZ=91.47f;
            if (!partypos::TerrainOK(bot->GetMap(),seedZ,-11142.7f,-1891.19f,seedZ)) return grid;
            unsigned raw=0,terrain=0,navigation=0;
            for (float radius=InnerRadius;radius<=OuterRadius;radius+=2.0f)
                for (int angle=FirstAngle;angle<=LastAngle;++angle)
                {
                    G3D::Vector3 p(TerraceX+radius*std::cos(angle*GridStep),
                        TerraceY+radius*std::sin(angle*GridStep),seedZ);
                    // Both native landing endpoints belong to this same fixed pool.
                    if (std::hypot(p.x+11142.7f,p.y+1891.19f)>LocalRadius
                        || std::hypot(p.x-GroundX,p.y-GroundY)>LocalRadius) continue;
                    ++raw;
                    if (!partypos::TerrainOK(bot->GetMap(),seedZ,p.x,p.y,p.z) || std::fabs(p.z-seedZ)>1.5f)
                    {++terrain;continue;}
                    if (!partypos::PathLooksWalkable(bot->GetMap(),-11142.7f,-1891.19f,seedZ,p.x,p.y,p.z,true))
                    {++navigation;continue;}
                    grid->points.emplace(std::make_pair(unsigned(radius),angle),p);
                }
            // Keep the native landing coordinate itself in the shared pool so
            // gathering does not depend on a nearby role seat or grid rounding.
            G3D::Vector3 landing(GroundX,GroundY,seedZ);
            ++raw;
            if (!partypos::TerrainOK(bot->GetMap(),seedZ,landing.x,landing.y,landing.z) || std::fabs(landing.z-seedZ)>1.5f)
                ++terrain;
            else if (!partypos::PathLooksWalkable(bot->GetMap(),-11142.7f,-1891.19f,seedZ,landing.x,landing.y,landing.z,true))
                ++navigation;
            else grid->points.emplace(std::make_pair(0u,0),landing);
            sLog.outError("[NIGHTBANE-NAV-GRID] inst=%u group=%u generation=%llu raw=%u terrain=%u navigation=%u points=%u angle=3..285 radius=20..50 frozen=1",
                bot->GetInstanceId(),bot->GetGroup()->GetId(),static_cast<unsigned long long>(f.generation),
                raw,terrain,navigation,unsigned(grid->points.size()));
            return grid;
        }
        std::shared_ptr<std::vector<G3D::Vector3> const> MeleePoints(Player* bot,Fight const& f)
        {
            struct Grid {ObjectGuid boss;uint64 generation=0;float x=0,y=0,reach=0;
                std::shared_ptr<std::vector<G3D::Vector3>> points;};
            static std::mutex mutex;
            static std::map<std::pair<uint32,uint32>,Grid> grids;
            std::lock_guard<std::mutex> lock(mutex);
            auto& grid=grids[{bot->GetInstanceId(),bot->GetGroup()->GetId()}];
            bool const preparing=f.phase==Phase::Intro || f.phase==Phase::Landing;
            float const bx=preparing?f.groundX:f.boss->GetPositionX();
            float const by=preparing?f.groundY:f.boss->GetPositionY();
            float const reach=bot->GetCombinedCombatReach(f.boss,true);
            if (grid.points && grid.boss==f.boss->GetObjectGuid() && grid.generation==f.generation
                && grid.x==bx && grid.y==by && grid.reach==reach) return grid.points;
            grid.boss=f.boss->GetObjectGuid();grid.generation=f.generation;grid.x=bx;grid.y=by;grid.reach=reach;
            grid.points=std::make_shared<std::vector<G3D::Vector3>>();
            int const steps=int(std::ceil(reach/0.5f));
            for (int ix=-steps;ix<=steps;++ix) for (int iy=-steps;iy<=steps;++iy)
            {
                G3D::Vector3 p(bx+ix*0.5f,by+iy*0.5f,91.47f);
                float const distance=std::hypot(p.x-bx,p.y-by);
                if (distance<3.0f || distance>=reach) continue;
                float const radius=std::hypot(p.x-TerraceX,p.y-TerraceY);
                float angle=std::atan2(p.y-TerraceY,p.x-TerraceX);if (angle<0) angle+=2*M_PI_F;
                if (radius<InnerRadius || radius>OuterRadius || angle<FirstAngle*GridStep || angle>LastAngle*GridStep) continue;
                if (!partypos::TerrainOK(bot->GetMap(),91.47f,p.x,p.y,p.z) || std::fabs(p.z-91.47f)>1.5f
                    || !partypos::PathLooksWalkable(bot->GetMap(),-11142.7f,-1891.19f,91.47f,p.x,p.y,p.z,true)) continue;
                grid.points->push_back(p);
            }
            sLog.outError("[NIGHTBANE-MELEE-GRID] inst=%u group=%u points=%u step=0.5 x=%.3f y=%.3f reach=%.3f",
                bot->GetInstanceId(),bot->GetGroup()->GetId(),unsigned(grid.points->size()),bx,by,reach);
            return grid.points;
        }
        using RejectedPoints=std::set<std::pair<float,float>>;
        int PolarAngle(float x,float y)
        {
            float angle=std::atan2(y-TerraceY,x-TerraceX);
            if (angle<0.0f) angle+=2.0f*M_PI_F;
            return int(std::round(angle/GridStep));
        }
        int EscapeTurn(Player* bot,G3D::Vector3 const& point)
        {
            // Compare the terrace's unwrapped grid angles. The locked doors
            // are boundaries; 285 -> 3 degrees is not a shortcut across zero.
            int const start=PolarAngle(bot->GetPositionX(),bot->GetPositionY());
            return std::abs(PolarAngle(point.x,point.y)-start);
        }
        bool GridPointNear(Player* bot,Fight const& f,G3D::Vector3 requested,G3D::Vector3& point,bool safe=false,
            RejectedPoints const* rejected=nullptr)
        {
            auto const grid=FrozenGrid(bot,f);
            float best=std::numeric_limits<float>::max();bool found=false;
            for (auto const& cell:grid->points)
            {
                auto const& p=cell.second;
                if (rejected && rejected->count({p.x,p.y})) continue;
                if (safe && !partypos::SafeFromHazards(bot,p.x,p.y)) continue;
                float const score=(p-requested).squaredLength();
                if (score<best) {best=score;point=p;found=true;}
            }
            if (GroundMelee(bot,f)) for (auto const& p:*MeleePoints(bot,f))
            {
                if (rejected && rejected->count({p.x,p.y})) continue;
                if (safe && !partypos::SafeFromHazards(bot,p.x,p.y)) continue;
                float const score=(p-requested).squaredLength();
                if (score<best) {best=score;point=p;found=true;}
            }
            return found;
        }
        struct GroundLayout
        {
            ObjectGuid boss;
            uint64 generation=0;
            float baseX=0,baseY=0,head=0;
            float anchorX=0,anchorY=0;
            G3D::Vector3 center,seats[2];
            bool seatValid[2]={false,false};
            unsigned side=0;
            bool valid=false,soaking=false;
        };
        bool GroundPoints(Fight const& f,G3D::Vector3 center,GroundLayout& out)
        {
            Map* map=f.main->GetMap();
            // The grid centre describes this terrace section; tank destinations
            // are offsets from the live ground anchor, not from that centre.
            if (std::hypot(center.x-out.anchorX,center.y-out.anchorY)>18.0f) return false;
            float const radial=std::atan2(out.anchorY-TerraceY,out.anchorX-TerraceX);
            float const anchorRadius=std::hypot(out.anchorX-TerraceX,out.anchorY-TerraceY);
            // Both steady tank seats must lie on the boss/terrace-centre line.
            if (std::fabs(-(center.x-out.anchorX)*std::sin(radial)
                +(center.y-out.anchorY)*std::cos(radial))>0.1f) return false;
            if (!partypos::TerrainOK(map,center.z,center.x,center.y,center.z)) return false;
            G3D::Vector3 seats[2];
            bool valid[2]={false,false};
            for (unsigned side=0;side<2;++side)
            {
                float const radius=std::clamp(anchorRadius+(side?-Geometry::TankSeatRadius:Geometry::TankSeatRadius),
                    InnerRadius,OuterRadius);
                auto& point=seats[side];
                point={TerraceX+radius*std::cos(radial),TerraceY+radius*std::sin(radial),center.z+1.5f};
                // The offset is a preferred destination, not permission to
                // cross a wall. Core collision clips the same ray inside it.
                map->GetHitPosition(out.anchorX,out.anchorY,center.z+1.5f,
                    point.x,point.y,point.z,-Geometry::SeatDeadZone);
                point.z=center.z;
                // Arrival tolerance is not a minimum distance from the boss.
                // A short wall-bounded point remains usable on this side.
                if (f.phase==Phase::Ground && f.main->IsInCombat() && std::hypot(point.x-f.boss->GetPositionX(),
                    point.y-f.boss->GetPositionY())>LocalRadius) continue;
                // Keep the two exact radial points. Snapping these short offsets
                // to the coarse terrace grid turns the head away from its axis.
                if (!partypos::TerrainOK(map,center.z,point.x,point.y,point.z) || std::fabs(point.z-center.z)>1.5f
                    || !map->IsInLineOfSight(center.x,center.y,center.z+1.5f,point.x,point.y,point.z+1.5f,false)
                    || !partypos::PathLooksWalkable(map,center.x,center.y,center.z,point.x,point.y,point.z,true)) continue;
                valid[side]=true;
            }
            if (!valid[0] && !valid[1]) return false;
            out.center=center;out.head=radial;out.seats[0]=seats[0];out.seats[1]=seats[1];
            out.seatValid[0]=valid[0];out.seatValid[1]=valid[1];
            return true;
        }
        bool GroundPlan(Player* bot,Fight const& f,GroundLayout& out)
        {
            static std::mutex mutex;
            static std::map<std::pair<uint32,uint32>,GroundLayout> layouts;
            std::lock_guard<std::mutex> lock(mutex);
            auto& layout=layouts[{f.main->GetInstanceId(),f.main->GetGroup()->GetId()}];
            bool changed=false;
            char const* reason="hazard";
            // Gather on the last ground section while the dragon flies. The
            // native flight coordinates can project onto the floor below us.
            if (Air(f) && layout.valid && layout.boss==f.boss->GetObjectGuid()
                && layout.generation==f.generation)
            {layout.soaking=false;out=layout;return true;}
            if (layout.boss!=f.boss->GetObjectGuid() || layout.generation!=f.generation
                || layout.baseX!=f.groundX || layout.baseY!=f.groundY)
            {
                layout=GroundLayout{};layout.boss=f.boss->GetObjectGuid();layout.generation=f.generation;
                layout.baseX=f.groundX;layout.baseY=f.groundY;
                layout.anchorX=f.groundX;layout.anchorY=f.groundY;
                reason="initial";
            }
            // Every native landing returns to its path endpoint, even when a
            // previous fear/fire carry moved the last ground section elsewhere.
            // Reanchor before touch-down so all roles can already occupy it.
            if ((f.phase==Phase::Intro || f.phase==Phase::Landing)
                && (layout.anchorX!=f.groundX || layout.anchorY!=f.groundY))
            {
                layout.anchorX=f.groundX;layout.anchorY=f.groundY;
                layout.valid=false;reason="pre-landing";
            }
            if (f.phase==Phase::Ground && (f.boss->GetPositionX()!=layout.anchorX
                || f.boss->GetPositionY()!=layout.anchorY))
            {
                // Follow every actual ground displacement, including sub-yard
                // steps. A stationary boss reuses the checked points; player
                // movement and live heading do not move the destination.
                layout.anchorX=f.boss->GetPositionX();layout.anchorY=f.boss->GetPositionY();
                layout.valid=false;reason="boss-moved";
            }
            if (!layout.valid)
            {
                // Keep the ordinary grid centred on the current terrace
                // section. GroundPoints places the tank relative to the boss.
                float const radial=std::atan2(layout.anchorY-TerraceY,layout.anchorX-TerraceX);
                G3D::Vector3 center(TerraceX+38.0f*std::cos(radial),TerraceY+38.0f*std::sin(radial),f.main->GetPositionZ());
                layout.valid=GroundPoints(f,center,layout);changed=true;
            }
            if (!layout.valid) return false;
            if (!layout.seatValid[layout.side])
            {layout.side=1-layout.side;changed=true;reason="wall";}
            auto safe=[&](G3D::Vector3 const& point)
            { return hazard::SafeFromStoredHazards(f.main,point.x,point.y,false); };
            bool const currentSafe=layout.seatValid[layout.side] && safe(layout.seats[layout.side]);
            bool const otherSafe=layout.seatValid[1-layout.side] && safe(layout.seats[1-layout.side]);
            bool soaking=false;
            if (!currentSafe && !otherSafe && f.main->IsInCombat() && f.phase==Phase::Ground)
            {
                std::list<hazard::Hazard> hazards;
                hazard::BuildHazards(f.main,hazards,hazard::KindBit(hazard::HazardKind::GroundAoe));
                auto burning=[&](G3D::Vector3 const& point)
                {
                    return std::any_of(hazards.begin(),hazards.end(),[&](hazard::Hazard const& zone)
                        {return zone.spell==30129 && hazard::HazardBlocks(f.main,zone,point.x,point.y,point.z);});
                };
                soaking=(!layout.seatValid[0] || burning(layout.seats[0]))
                    && (!layout.seatValid[1] || burning(layout.seats[1]));
            }
            if (layout.soaking!=soaking)
            {layout.soaking=soaking;changed=true;reason=soaking?"soak":"soak-ended";}
            if (!currentSafe && otherSafe)
            {layout.side=1-layout.side;changed=true;reason="switch";}
            if (changed)
                sLog.outError("[NIGHTBANE-GROUND] inst=%u group=%u generation=%llu x=%.3f y=%.3f facing=%.4f side=%u tankX=%.3f tankY=%.3f valid=1 reason=%s anchorX=%.3f anchorY=%.3f soaking=%u",
                    f.main->GetInstanceId(),f.main->GetGroup()->GetId(),static_cast<unsigned long long>(f.generation),
                    layout.center.x,layout.center.y,layout.head+float(layout.side)*M_PI_F,layout.side,
                    layout.seats[layout.side].x,layout.seats[layout.side].y,reason,layout.anchorX,layout.anchorY,
                    uint32(layout.soaking));
            out=layout;return true;
        }
        bool MakeSlot(Player* bot,Fight const& f,partypos::Slot& out,RejectedPoints const* rejected=nullptr);
        using HealingSlots=std::vector<std::pair<Player*,partypos::Slot>>;
        bool Covered(Player* bot,Fight const& f,G3D::Vector3 const& point,bool planning=false,
            HealingSlots const* healingSlots=nullptr);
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
            {
                sLog.outError("[NIGHTBANE-MEMBER] tick=%u inst=%u guid=%u hp=%u mana=%u combat=%u threat=%.1f x=%.3f y=%.3f z=%.3f fear=%u tankLos=%u plannedCover=%u",
                    now,bot->GetInstanceId(),p->GetGUIDLow(),p->GetHealth(),p->GetPower(POWER_MANA),uint32(p->IsInCombat()),
                    f.boss->getThreatManager().getThreat(p),p->GetPositionX(),p->GetPositionY(),p->GetPositionZ(),
                    uint32(p->HasAuraType(SPELL_AURA_MOD_FEAR)),uint32(p->IsWithinLOSInMap(f.main,true)),
                    uint32(!PlayerbotAI::IsHeal(p) || Covered(p,f,{p->GetPositionX(),p->GetPositionY(),p->GetPositionZ()})));
                partypos::Slot slot;
                bool const valid=MakeSlot(p,f,slot);
                sLog.outError("[NIGHTBANE-SEAT] tick=%u inst=%u guid=%u valid=%u x=%.3f y=%.3f error=%.3f",
                    now,bot->GetInstanceId(),p->GetGUIDLow(),uint32(valid),valid?slot.x:0,valid?slot.y:0,
                    valid?std::hypot(p->GetPositionX()-slot.x,p->GetPositionY()-slot.y):-1.0f);
            }
        }
        CreatureList LivingSkeletons(Fight const& f)
        {
            Player* anchor=f.adds?f.adds:f.main;
            CreatureList skeletons;
            if (!anchor) return skeletons;
            auto check=[&](Creature* creature)
            {
                return creature->IsAlive() && NativeSkeleton(f,creature)
                    && anchor->IsWithinDistInMap(creature,120.0f);
            };
            MaNGOS::CreatureListSearcher<decltype(check)> searcher(skeletons,check);
            // Collection needs every living summon, including one hidden by
            // the concave wall. The attack-target query also filters LOS.
            Cell::VisitAllObjects(anchor->GetPositionX(),anchor->GetPositionY(),anchor->GetMap(),searcher,120.0f,true);
            return skeletons;
        }
        bool AddsPresent(Player*,Fight const& f) { return !LivingSkeletons(f).empty(); }
        bool BonesFinished(Fight const& f)
        {
            return f.phase==Phase::Air && !f.boss->GetChannelObject()
                && !f.boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL) && !f.boss->HasAura(37098);
        }
        bool SkeletonsCollected(Player* bot,Fight const& f)
        {
            // Stage A: everyone stays on the original melee spot while the
            // native bone rain spawns the wave; the collector (prot paladin)
            // holds the skeletons in place and they bunch up around him.
            // Stage B begins only when the rain has finished and every live
            // skeleton is in the collector's actual melee range and attacking
            // him. Once released, damage ignores threat; slows and tank rescue
            // handle later victim changes without closing the wave again.
            struct Wave {ObjectGuid boss;uint32 wave=0;bool ready=false;};
            static std::mutex mutex;
            static std::map<std::pair<uint32,uint32>,Wave> waves;
            std::lock_guard<std::mutex> lock(mutex);
            auto& state=waves[{bot->GetInstanceId(),bot->GetGroup()->GetId()}];
            uint32 const wave=f.boss->AI()->GetScriptData()>>8;
            // Layout generations and later OT cannot undo this wave's release.
            // The native wave resets to zero before the next pull.
            if (state.boss!=f.boss->GetObjectGuid() || state.wave!=wave)
            {state.boss=f.boss->GetObjectGuid();state.wave=wave;state.ready=false;}
            if (!wave) return false;
            if (state.ready) return true;
            if (!BonesFinished(f) && f.phase!=Phase::Landing && f.phase!=Phase::Ground) return false;
            Player* anchor=f.adds?f.adds:f.main;
            if (!anchor) return false;
            bool found=false;
            unsigned count=0;
            // The terrace is at most 100 yards across. Keep the encounter query
            // bounded, but include the whole wave even while the caller moves.
            auto const hostiles=LivingSkeletons(f);
            for (Unit* p:hostiles)
                if (p->GetEntry()==Skeleton && p->IsAlive())
                {
                    found=true;++count;
                    if (!anchor->CanReachWithMeleeAttack(p) || p->GetVictim()!=anchor) return false;
                }
            state.ready=found;
            if (found && std::getenv("BOT_KARA_AUDIT"))
            {
                uint32 const now=WorldTimer::getMSTime();
                sLog.outError("[NIGHTBANE-COLLECT-RELEASE] tick=%u inst=%u group=%u wave=%u generation=%llu phase=%u collector=%u alive=%u",
                    now,bot->GetInstanceId(),bot->GetGroup()->GetId(),wave,static_cast<unsigned long long>(f.generation),
                    uint32(f.phase),anchor->GetGUIDLow(),count);
                for (Unit* p:hostiles)
                    if (p->GetEntry()==Skeleton && p->IsAlive())
                        sLog.outError("[NIGHTBANE-COLLECT-MEMBER] tick=%u inst=%u wave=%u skeleton=%u victim=%u melee=1 distance=%.3f collectorX=%.3f collectorY=%.3f x=%.3f y=%.3f",
                            now,bot->GetInstanceId(),wave,p->GetGUIDLow(),p->GetVictim()->GetGUIDLow(),
                            std::hypot(anchor->GetPositionX()-p->GetPositionX(),anchor->GetPositionY()-p->GetPositionY()),
                            anchor->GetPositionX(),anchor->GetPositionY(),p->GetPositionX(),p->GetPositionY());
            }
            return found;
        }
        bool ReleasedAirTank(Player* bot, Fight const& f)
        {
            return (bot==f.main || bot==f.adds) && BonesFinished(f);
        }
        bool FreeToCollect(Player* bot, Fight const& f)
        {
            // Observe the native reset even when there are no skeleton targets
            // between pulls; a repeated first wave must not inherit readiness.
            if (!(f.boss->AI()->GetScriptData()>>8))
            {if (f.phase==Phase::Intro) SkeletonsCollected(bot,f);return false;}
            // Spawning has ended: do not reclaim either tank's gather seat,
            // including the air interval after the last skeleton dies.
            if (ReleasedAirTank(bot,f)) return true;
            // Stage A: only the two tanks are free to hold/collect; everyone
            // else stays on the melee gather.  Stage B releases the melee
            // after the wave has bunched on the collector, so they can leave
            // to their ranged positions for the ordinary AoE.
            if ((f.phase==Phase::Landing || f.phase==Phase::Ground) && bot!=f.main
                && !RetreatingVictim(bot,f) && (bot==f.adds || (!PlayerbotAI::IsHeal(bot)
                    && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot))) && AddsPresent(bot,f))
                return bot==f.adds || SkeletonsCollected(bot,f);
            return f.phase==Phase::Air && f.boss->GetChannelObject()!=bot && AddsPresent(bot,f) && (bot==f.adds || (Air(f)
                && (bot==f.main || (!PlayerbotAI::IsHeal(bot)
                    && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot)
                    && BonesFinished(f) && SkeletonsCollected(bot,f)))));
        }
        bool SpreadAfterBones(Player* bot, Fight const& f)
        {
            // Stage B: the rain is over and the whole wave is bunched on the
            // collector, so the non-tanks may move to the ranged ring.
            return BonesFinished(f)
                && bot!=f.main && bot!=f.adds && !PlayerbotAI::IsHeal(bot)
                && AddsPresent(bot,f) && SkeletonsCollected(bot,f);
        }
        struct SkeletonWork
        {
            CreatureList skeletons;
            dpsfsm::DamageRange range;
            float clearance=0.0f;
            bool Allows(G3D::Vector3 const& point,float* separation=nullptr,float margin=Geometry::SeatDeadZone) const
            {
                if (separation) *separation=0.0f;
                if (skeletons.empty() || range.maximum<=range.minimum) return true;
                // The FSM's preferred pullback distance is a preference, not
                // another admission wall. Keep clear of melee and inside the
                // real spell range even when the terrace cannot fit that ring.
                float const minimum=clearance+margin;
                float const maximum=range.maximum-margin;
                float nearest=std::numeric_limits<float>::max();
                bool reachable=false;
                for (Unit* add:skeletons)
                {
                    float const dx=point.x-add->GetPositionX(),dy=point.y-add->GetPositionY(),dz=point.z-add->GetPositionZ();
                    float const distance=dx*dx+dy*dy+dz*dz;
                    if (distance<minimum*minimum) return false;
                    nearest=std::min(nearest,distance);
                    reachable|=distance<=maximum*maximum;
                }
                if (separation) *separation=std::sqrt(nearest);
                return reachable;
            }
        };
        SkeletonWork SkeletonWorkingPosition(Player* bot,Fight const& f)
        {
            SkeletonWork work;
            if (f.phase==Phase::Intro || f.phase==Phase::Takeoff || bot==f.main || bot==f.adds
                || PlayerbotAI::IsHeal(bot) || !bot->GetPlayerbotAI() || bot->GetPlayerbotAI()->IsMelee(bot)
                || !SkeletonsCollected(bot,f)) return work;
            work.skeletons=LivingSkeletons(f);
            if (!work.skeletons.empty())
            {
                work.range=dpsfsm::RangedDamageRange(bot,work.skeletons.front(),work.skeletons.size()>=3);
                for (Unit* add:work.skeletons)
                    work.clearance=std::max(work.clearance,bot->GetCombinedCombatReach(add,true)+Geometry::MeleeMargin);
            }
            return work;
        }
        bool Los(Player* from, G3D::Vector3 const& to, Player* moving)
        {
            float const dx=from->GetPositionX()-to.x,dy=from->GetPositionY()-to.y,dz=from->GetPositionZ()-to.z;
            return dx*dx+dy*dy+dz*dz<=Geometry::LosRadius*Geometry::LosRadius
                && from->IsWithinLOS(to.x,to.y,to.z+moving->GetCollisionHeight(),true);
        }
        HealingSlots PlannedHealingSlots(Fight const& f)
        {
            HealingSlots slots;
            for (Player* p:f.members) if (PlayerbotAI::IsHeal(p))
            {
                partypos::Slot slot;
                if (MakeSlot(p,f,slot)) slots.emplace_back(p,slot);
                // The ranged grid's 18-yard lower bound never offers the close
                // healer cover, so a healer holding a safe point there has no
                // planned slot at all.  It still heals from that point, and
                // ordinary DPS seats must plan their coverage against it or
                // every candidate is rejected as uncovered.
                else if (!Air(f))
                {
                    G3D::Vector3 const point(p->GetPositionX(),p->GetPositionY(),p->GetPositionZ());
                    if (!partypos::SafeFromHazards(p,point.x,point.y) || !Los(f.main,point,p)) continue;
                    partypos::Slot live;
                    live.guid=p->GetGUIDLow();live.role=partypos::ROLE_HEALER;
                    live.x=point.x;live.y=point.y;live.z=point.z;
                    slots.emplace_back(p,live);
                }
            }
            return slots;
        }
        bool Covered(Player* bot, Fight const& f, G3D::Vector3 const& point, bool planning,
            HealingSlots const* healingSlots)
        {
            if (PlayerbotAI::IsHeal(bot))
            {
                if (Air(f)) return f.adds==bot || Los(f.adds,point,bot);
                GroundLayout layout;
                if (!GroundPlan(bot,f,layout)) return false;
                // The concave inner edge can hide the other tank seat even
                // when this position can see the current tank. Both seats
                // constrain ordinary healer destinations after any escape.
                for (unsigned side=0;side<2;++side) if (layout.seatValid[side])
                {
                    auto const& seat=layout.seats[side];
                    if ((point-seat).squaredLength()>Geometry::LosRadius*Geometry::LosRadius
                        || !bot->GetMap()->IsInLineOfSight(seat.x,seat.y,seat.z+f.main->GetCollisionHeight(),
                            point.x,point.y,point.z+bot->GetCollisionHeight(),true)) return false;
                }
                // Plan against both destinations, not the moving tank. The
                // trace still reports actual coverage during the return.
                return planning || Los(f.main,point,bot);
            }
            if (!planning)
            {
                for (Player* p:f.members) if (PlayerbotAI::IsHeal(p) && Los(p,point,bot)) return true;
                return false;
            }
            // One-way planning: tank seats -> healer slots -> DPS slots.
            // Moving healers cannot pull prepared DPS across the terrace.
            auto const planned=healingSlots?HealingSlots{}:PlannedHealingSlots(f);
            for (auto const& healing:healingSlots?*healingSlots:planned)
            {
                Player* p=healing.first;
                auto const& slot=healing.second;
                if ((point-G3D::Vector3(slot.x,slot.y,slot.z)).squaredLength()<=Geometry::LosRadius*Geometry::LosRadius
                    && bot->GetMap()->IsInLineOfSight(slot.x,slot.y,slot.z+p->GetCollisionHeight(),
                        point.x,point.y,point.z+bot->GetCollisionHeight(),true)) return true;
            }
            return false;
        }
        bool PointAllowed(Player* bot, Fight const& f, G3D::Vector3 const& point,char const** failure=nullptr,bool escaping=false,
            HealingSlots const* healingSlots=nullptr,float margin=0.0f)
        {
            auto reject=[failure](char const* reason){if(failure)*failure=reason;return false;};
            // Gather at the native landing endpoint while the dragon flies.
            // Takeoff disables native combat; its moving flight path must not
            // drag this endpoint around. Air below still uses live boss range.
            if (f.phase==Phase::Takeoff)
                return std::hypot(point.x-GroundX,point.y-GroundY)<=LocalRadius || reject("range");
            // One-way dependency: terrain/hazards constrain the main tank;
            // the tank constrains everyone else. Teammates and the current
            // head must never veto the tank's recovery or carry route.
            bool const preparing=f.phase==Phase::Intro || f.phase==Phase::Landing
                || (f.phase==Phase::Ground && !f.boss->IsInCombat());
            GroundLayout layout;
            if (preparing && !GroundPlan(bot,f,layout)) return reject("layout");
            float const bx=preparing?f.groundX:f.boss->GetPositionX();
            float const by=preparing?f.groundY:f.boss->GetPositionY();
            float const bz=preparing?layout.center.z:f.boss->GetPositionZ();
            float const dx=point.x-bx,dy=point.y-by;
            // Native far-target checks are planar; flying height must not make
            // the entire terrace invalid. Native landing suspends combat actions:
            // admit its floor slots against the endpoint, not the moving flight
            // path. Air combat still uses the live boss. Check only the endpoint.
            // `margin` relaxes only the self-position check of a bot already
            // standing in its seat: the common seat dead zone keeps it from
            // correcting a few centimetres of carry drift, so admission must
            // tolerate the same drift instead of refusing every boss target.
            float const limit=f.phase==Phase::Air
                ?Geometry::AirBarrageRange+bot->GetCombinedCombatReach(f.boss,false)-Geometry::SeatDeadZone
                :float(LocalRadius);
            if (bot->IsInCombat() && dx*dx+dy*dy>(limit+margin)*(limit+margin)) return reject("range");
            // Ordinary destinations need boss LOS across the concave terrace.
            // Emergency fire escape may temporarily lose LOS and coverage.
            // Check the future ground origin before every landing. Flying LOS
            // cannot prove the same destination remains valid on touch-down.
            if (!escaping && (f.phase==Phase::Ground || preparing) && !bot->GetMap()->IsInLineOfSight(
                bx,by,bz+f.boss->GetCollisionHeight(),
                point.x,point.y,point.z+bot->GetCollisionHeight(),true)) return reject("boss-los");
            bool const retreat=RetreatingVictim(bot,f);
            if (bot==f.main || (bot==f.adds && !retreat)) return true;
            // Ranged and healers must stay out of the boss's melee reach; there
            // is no other lower bound.  Checking it here (not only when a seat is
            // picked) keeps a remembered seat valid only while it is still true:
            // the boss can be tanked onto a seat that was legal a second ago.
            bool const meleeRole=!retreat && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot)
                && !PlayerbotAI::IsHeal(bot);
            if (!escaping && !Air(f) && !meleeRole)
            {
                float const reach=bot->GetCombinedCombatReach(f.boss,true)+Geometry::MeleeMargin;
                if (std::hypot(point.x-f.boss->GetPositionX(),point.y-f.boss->GetPositionY())<reach)
                    return reject("melee");
            }
            if ((!preparing && !GroundPlan(bot,f,layout)) || std::fabs(point.z-layout.center.z)>3.0f
                || std::hypot(point.x-layout.center.x,point.y-layout.center.y)>float(LocalRadius+margin)) return reject("layout");
            if (!escaping && !Covered(bot,f,point,f.phase==Phase::Ground || preparing,healingSlots)) return reject("coverage");
            if (!escaping && Air(f) && !PlayerbotAI::IsHeal(bot))
                if (Unit* target=bot->GetVictim(); target && target->GetEntry()==Skeleton
                    && !bot->GetMap()->IsInLineOfSight(target->GetPositionX(),target->GetPositionY(),
                        target->GetPositionZ()+target->GetCollisionHeight(),
                        point.x,point.y,point.z+bot->GetCollisionHeight(),true)) return reject("add-los");
            if (!preparing && f.phase!=Phase::Ground) return true;
            // Live measurement: without the side-sector filter the raid stood in
            // the Smoldering Breath cone and the pull ended in 60..80 seconds.
            // Until the tank carry reliably turns the head away, the sector stays
            // as the safety net: side sectors leave a margin around the breath
            // cone and the rear sweep.
            float const head=layout.head+float(layout.side)*M_PI_F;
            float const fx=point.x-bx,fy=point.y-by,d=std::hypot(fx,fy);
            return (d>1.0f && std::fabs((fx*std::cos(head)+fy*std::sin(head))/d)<0.5f) || reject("heading");
        }
        bool TakeoffSlot(Player* bot,Fight const& f,partypos::Slot& out,RejectedPoints const* rejected=nullptr)
        {
            // All waves gather at the same native landing endpoint. Only a
            // burning or rejected endpoint can require a nearby safe point.
            auto const grid=FrozenGrid(bot,f);
            G3D::Vector3 point;float best=std::numeric_limits<float>::max();bool found=false;
            for (auto const& cell:grid->points)
            {
                auto const& p=cell.second;
                float const dx=p.x-GroundX,dy=p.y-GroundY;
                float const score=dx*dx+dy*dy;
                if (score>=best) continue;
                if ((rejected && rejected->count({p.x,p.y}))
                    || !partypos::SafeFromHazards(bot,p.x,p.y) || !PointAllowed(bot,f,p)) continue;
                best=score;point=p;found=true;
            }
            if (!found) return false;
            out.guid=bot->GetGUIDLow();out.role=PlayerbotAI::IsHeal(bot)?partypos::ROLE_HEALER:partypos::ROLE_RANGED;
            out.x=point.x;out.y=point.y;out.z=point.z;return true;
        }
        bool GroundGridSlot(Player* bot,Fight const& f,GroundLayout const& layout,partypos::Slot& out,
            RejectedPoints const* rejected=nullptr)
        {
            bool const retreat=RetreatingVictim(bot,f);
            bool const melee=!retreat && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot)
                && !PlayerbotAI::IsHeal(bot);
            bool const preparing=f.phase==Phase::Intro || f.phase==Phase::Landing;
            float const bx=preparing?f.groundX:f.phase==Phase::Ground?f.boss->GetPositionX():layout.center.x;
            float const by=preparing?f.groundY:f.phase==Phase::Ground?f.boss->GetPositionY():layout.center.y;
            float const radius=retreat?float(LocalRadius):SeatRadius(bot,f),bearing=SeatBearing(bot,f,layout.head);
            float const preferredX=layout.center.x+radius*std::cos(bearing);
            float const preferredY=layout.center.y+radius*std::sin(bearing);
            bool const escaping=!preparing && !partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY());
            // The gather point expires for ranged damage once collection ends.
            // Resolve spell limits and the bounded add list once per search,
            // rather than scanning or querying the FSM for every grid point.
            auto const work=SkeletonWorkingPosition(bot,f);
            bool const clearing=f.phase==Phase::Air && !work.skeletons.empty();
            struct Candidate {G3D::Vector3 point;float score;int turn;};
            std::vector<Candidate> candidates;
            // Reuse the public controller's last accepted goal while its point
            // conditions remain valid, including an alternative chosen below.
            auto const& previous=combatmovement::StateOf(bot);
            bool const reuse=!retreat && previous.pointRouteSpline && previous.pointRouteMap==bot->GetMapId()
                && previous.pointRouteInstance==bot->GetInstanceId() && previous.pointRouteFace==f.boss->GetObjectGuid();
            unsigned raw=0,terrain=0,navigation=0;
            // Consume the frozen pool directly. atan2 wraps at the west side;
            // it must not clip away connected points on the other side of pi.
            auto const grid=FrozenGrid(bot,f);
            std::vector<G3D::Vector3> pool;
            for (auto const& cell:grid->points) pool.push_back(cell.second);
            if (melee) {auto const close=MeleePoints(bot,f);pool.insert(pool.end(),close->begin(),close->end());}
            float const meleeReach=bot->GetCombinedCombatReach(f.boss,true);
            for (auto const& p:pool)
            {
                if (rejected && rejected->count({p.x,p.y})) continue;
                float separation=0.0f;
                if (!work.Allows(p,&separation)) continue;
                int const turn=escaping?EscapeTurn(bot,p):0;
                float const distance=std::hypot(p.x-bx,p.y-by);
                if (distance>LocalRadius || (!Air(f) && (melee?distance<3.0f:distance<meleeReach+Geometry::MeleeMargin)) || (melee && distance>=meleeReach)
                    || std::hypot(p.x-layout.center.x,p.y-layout.center.y)>LocalRadius) continue;
                ++raw;
                float const score=reuse && std::hypot(p.x-previous.pointRouteX,p.y-previous.pointRouteY)<0.25f
                    ?-1.0f:clearing
                    ?4.0f*std::max(0.0f,work.range.minimum+Geometry::SeatDeadZone-separation)
                        +0.05f*std::hypot(p.x-bot->GetPositionX(),p.y-bot->GetPositionY())
                    :4.0f*std::fabs(distance-radius)+0.05f*std::hypot(p.x-preferredX,p.y-preferredY);
                candidates.push_back({p,score,turn});
            }
            std::stable_sort(candidates.begin(),candidates.end(),
                [](Candidate const& a,Candidate const& b)
                {return a.turn!=b.turn?a.turn<b.turn:a.score<b.score;});
            unsigned hazard=0,admission=0;
            std::map<std::string,unsigned> reasons;
            // Resolve each healer once per search, never once per polar point.
            auto const healingSlots=!PlayerbotAI::IsHeal(bot) && (preparing || f.phase==Phase::Ground)
                ?PlannedHealingSlots(f):HealingSlots{};
            for (auto candidate:candidates)
            {
                auto& p=candidate.point;
                if (!partypos::SafeFromHazards(bot,p.x,p.y)) {++hazard;continue;}
                char const* cause="";
                if (!PointAllowed(bot,f,p,&cause,false,&healingSlots)) {++admission;++reasons[cause];continue;}
                out.guid=bot->GetGUIDLow();out.role=PlayerbotAI::IsHeal(bot)?partypos::ROLE_HEALER:
                    melee?partypos::ROLE_MELEE:partypos::ROLE_RANGED;
                out.x=p.x;out.y=p.y;out.z=p.z;return true;
            }
            if (std::getenv("BOT_KARA_AUDIT"))
            {
                static thread_local std::map<uint32,uint32> at;
                uint32 const now=WorldTimer::getMSTime();
                if (!at[bot->GetGUIDLow()] || WorldTimer::getMSTimeDiff(at[bot->GetGUIDLow()],now)>=2000)
                {
                    at[bot->GetGUIDLow()]=now?now:1;
                    sLog.outError("[NIGHTBANE-GRID] tick=%u guid=%u raw=%u staticTerrain=%u staticNavigation=%u candidates=%u hazard=%u admission=%u bossLos=%u coverage=%u heading=%u range=%u layout=%u",
                        now,bot->GetGUIDLow(),raw,terrain,navigation,unsigned(candidates.size()),hazard,admission,
                        reasons["boss-los"],reasons["coverage"],reasons["heading"],reasons["range"],reasons["layout"]);
                }
            }
            return false;
        }
        bool MakeSlot(Player* bot, Fight const& f, partypos::Slot& out,RejectedPoints const* rejected)
        {
            if (!f.boss || FreeToCollect(bot,f)) return false;
            // Start on the native takeoff signal and keep the same landing
            // endpoint through the rain and initial collection.
            if (f.phase==Phase::Takeoff || (f.phase==Phase::Air && !SpreadAfterBones(bot,f)))
                return TakeoffSlot(bot,f,out,rejected);
            bool const air=Air(f);
            bool const tank=bot==f.main;
            auto const it=std::find(f.roster.begin(),f.roster.end(),bot->GetGUIDLow());
            if (it==f.roster.end()) return false;
            GroundLayout layout;
            if (!GroundPlan(bot,f,layout)) return false;
            if (!air && tank)
            {
                auto const& point=layout.seats[layout.side];
                if (rejected && rejected->count({point.x,point.y})) return false;
                if (!partypos::SafeFromHazards(bot,point.x,point.y)) return false;
                out.guid=bot->GetGUIDLow();out.role=partypos::ROLE_TANK;
                out.x=point.x;out.y=point.y;out.z=point.z;return true;
            }
            // Stage A keeps the non-tanks on the melee gather; once the wave
            // is bunched on the collector, stage B returns them to the normal
            // ranged grid so the ordinary AoE can start.
            return GroundGridSlot(bot,f,layout,out,rejected);
        }
    }
    bool Active(Player* bot)
    {
        auto const f=Find(bot);return f.boss && !FreeToCollect(bot,f);
    }
    bool Airborne(Player* bot) { auto const f=Find(bot);return f.boss && Air(f); }
    Player* MainTank(Player* bot) { return Find(bot).main; }
    Creature* GroundTankBoss(Player* bot)
    {
        auto const f=Find(bot);
        return f.boss && f.phase==Phase::Ground && f.boss->IsInCombat() && bot==f.main?f.boss:nullptr;
    }
    Creature* TankPickupBoss(Player* bot,bool& landing)
    {
        landing=false;
        if (!bot || !PlayerbotAI::IsTank(bot)) return nullptr;
        auto const f=Find(bot);
        if (!f.boss || !f.boss->IsInCombat()) return nullptr;
        landing=f.phase==Phase::Landing;
        // The collector still owns surviving skeletons during the descent.
        // Only the tank picking up Nightbane reserves its next action/CD here.
        if (landing && bot==f.main) return f.boss;
        return bot==f.main && f.phase==Phase::Ground && f.boss->GetVictim()!=bot?f.boss:nullptr;
    }
    healing::Strategy HealingStrategy(Player* bot)
    {
        if (!bot || !PlayerbotAI::IsHeal(bot)) return {};
        auto const f=Find(bot);
        if (!f.boss || !f.boss->IsInCombat()) return {};
        healing::Strategy strategy;
        strategy.active=true;
        if (f.phase==Phase::Ground) strategy.tank=f.main;
        if (Air(f) || f.phase==Phase::Landing)
        {
            // Keep the live Smoking Blast focus, but let every healer restore
            // the whole raid before the next ground breath.
            strategy.raidHealing=true;
            strategy.healthGoal=100.0f;
            strategy.focus=FullHealthPatient(bot);
        }
        return strategy;
    }
    bool Heal(Player* bot, healing::Execute const& execute, dpsfsm::TickResult& result)
    {
        auto const strategy=HealingStrategy(bot);
        if (!strategy.active) return false;
        result=execute(strategy);
        return true;
    }
    Player* FullHealthPatient(Player* bot)
    {
        if (!bot || !PlayerbotAI::IsHeal(bot)) return nullptr;
        auto const f=Find(bot);
        if (!f.boss || !f.boss->IsInCombat() || (!Air(f) && f.phase!=Phase::Landing)) return nullptr;
        // Match Smoking Blast's native live threat selection, after the takeoff
        // reset. Support threat may put a healer above both assigned tanks.
        Unit* target=f.boss->SelectAttackingTarget(ATTACKING_TARGET_TOPAGGRO,0,nullptr,SELECT_FLAG_PLAYER);
        if (!target || target->GetTypeId()!=TYPEID_PLAYER) return nullptr;
        Player* player=static_cast<Player*>(target);
        return std::find(f.members.begin(),f.members.end(),player)!=f.members.end()?player:nullptr;
    }
    bool SoaksCharredEarth(Player* bot)
    {
        auto const f=Find(bot);
        if (!f.boss || bot!=f.main || f.phase!=Phase::Ground || !f.boss->IsInCombat()) return false;
        GroundLayout layout;
        return GroundPlan(bot,f,layout) && layout.soaking;
    }
    bool MayCrossCharredEarth(Player* bot)
    {
        return Find(bot).boss!=nullptr;
    }
    Creature* CollectorRecoveryBoss(Player* bot)
    {
        auto const f=Find(bot);
        return f.boss && f.boss->IsInCombat() && f.phase==Phase::Ground
            && bot->getClass()==CLASS_PALADIN && bot==f.adds && bot!=f.main ? f.boss : nullptr;
    }
    bool AllowsSpell(Player* bot,SpellEntry const* spell)
    {
        if (!bot || !spell || bot->getClass()!=CLASS_PALADIN) return true;
        // Tank mana is reserved for skeleton control in every encounter phase.
        // Keep this before the ground-only recovery gate and free-spell bypass.
        if (spell->Id==4987)
        {
            auto const f=Find(bot);
            if (f.boss && (bot==f.adds || bot==f.main)) return false;
        }
        Creature* boss=CollectorRecoveryBoss(bot);
        if (!boss) return true;
        // Apply at native admission too: emergency heals, dispels and buff
        // upkeep run before the collector's recovery branch in the FSM.
        if (spell->powerType!=POWER_MANA) return true;
        if (!spell->HasAttribute(SPELL_ATTR_EX_USE_ALL_MANA) && !Spell::CalculatePowerCost(spell,bot)) return true;
        uint32 const first=sSpellMgr.GetFirstSpellInChain(spell->Id);
        bool const wisdom=boss->HasAura(20186) || boss->HasAura(20354)
            || boss->HasAura(20355) || boss->HasAura(27164);
        if (first==20166) return !wisdom; // Stage Wisdom only for a missing judgement.
        if (first==20154) return true; // Righteousness supplies the white-swing threat.
        if (first!=20271 || wisdom) return false;
        for (auto const& aura:bot->GetSpellAuraHolderMap())
            if (sSpellMgr.GetFirstSpellInChain(aura.first)==20166) return true;
        return false; // Never judge a damage seal during ground recovery.
    }
    bool Slot(Player* bot,partypos::Slot& out) { return MakeSlot(bot,Find(bot),out); }
    Movement::PointsArray NavigationPoints(Player* bot)
    {
        Movement::PointsArray points;auto const f=Find(bot);if (!f.boss) return points;
        for (auto const& cell:FrozenGrid(bot,f)->points) points.push_back(cell.second);
        if (bot==f.main && !Air(f))
        {
            GroundLayout layout;
            if (GroundPlan(bot,f,layout)) for (unsigned side=0;side<2;++side)
                if (layout.seatValid[side]) points.push_back(layout.seats[side]);
        }
        if (GroundMelee(bot,f))
        {
            auto const close=MeleePoints(bot,f);
            points.insert(points.end(),close->begin(),close->end());
        }
        return points;
    }
    bool OrderEscapePoints(Player* bot,Movement::PointsArray& points)
    {
        auto const f=Find(bot);if (!f.boss) return false;
        float const bx=f.phase==Phase::Landing?f.groundX:f.boss->GetPositionX();
        float const by=f.phase==Phase::Landing?f.groundY:f.boss->GetPositionY();
        bool const melee=GroundMelee(bot,f);
        float const reach=bot->GetCombinedCombatReach(f.boss,true);
        auto const healingSlots=melee?PlannedHealingSlots(f):HealingSlots{};
        auto canAttack=[&](G3D::Vector3 const& point)
            {return (point-G3D::Vector3(bx,by,f.boss->GetPositionZ())).squaredLength()<reach*reach
                && PointAllowed(bot,f,point,nullptr,false,&healingSlots);};
        // Each player selects independently. A ranged player's angular or
        // coverage constraint must never remove a melee player's escape point.
        points.erase(std::remove_if(points.begin(),points.end(),[&](G3D::Vector3 const& p)
            {
                return !partypos::SafeFromHazards(bot,p.x,p.y)
                    || !PointAllowed(bot,f,p,nullptr,true);
            }),points.end());
        bool const hasAttackPoint=melee && std::any_of(points.begin(),points.end(),canAttack);
        auto score=[&](G3D::Vector3 const& point)
        {
            int const turn=EscapeTurn(bot,point);
            G3D::Vector3 const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            // Keep retreat points after attack points: if native navigation
            // rejects every melee seat, escape and wait instead of standing in fire.
            return std::make_pair(melee && !canAttack(point),std::make_pair(turn,(point-start).squaredLength()));
        };
        std::stable_sort(points.begin(),points.end(),[&](G3D::Vector3 const& a,G3D::Vector3 const& b)
            {return score(a)<score(b);});
        if (std::getenv("BOT_KARA_AUDIT"))
            sLog.outError("[NIGHTBANE-ESCAPE-PLAN] tick=%u guid=%u melee=%u attack=%u candidates=%u",
                WorldTimer::getMSTime(),bot->GetGUIDLow(),uint32(melee),uint32(hasAttackPoint),unsigned(points.size()));
        return true;
    }
    bool SnapDestination(Player* bot,G3D::Vector3 const& requested,G3D::Vector3& destination)
    {
        auto const f=Find(bot);
        if (!f.boss) return false;
        // Public chase/rescue supplies its own endpoint after the bone rain.
        // Its route still goes through the common terrain/hazard admission.
        if (ReleasedAirTank(bot,f)) {destination=requested;return true;}
        GroundLayout layout;
        bool const tankPlan=bot==f.main && !Air(f) && GroundPlan(bot,f,layout);
        if (tankPlan && std::hypot(requested.x-layout.seats[layout.side].x,
            requested.y-layout.seats[layout.side].y)<=Geometry::SeatDeadZone)
        {
            // This native endpoint already reaches the selected tank point.
            // Re-snapping it at spline launch would plan again after admission
            // and can project the short final leg back onto its own origin.
            destination=requested;return true;
        }
        if (!GridPointNear(bot,f,requested,destination)) return false;
        if (tankPlan) for (unsigned side=0;side<2;++side) if (layout.seatValid[side])
        {
            auto const& point=layout.seats[side];
            if ((point-requested).squaredLength()<(destination-requested).squaredLength()) destination=point;
        }
        return true;
    }
    bool IsSummonedSkeleton(Player* bot,Unit* target)
    {
        if (!bot || !target || target->GetEntry()!=Skeleton || target->GetMapId()!=532
            || !target->IsInMap(bot)) return false;
        return NativeSkeleton(Find(bot),target);
    }
    bool IgnoresThreat(Player* bot,Unit* target)
    {
        if (!bot || !target || target->GetMapId()!=532 || target->GetEntry()!=Skeleton
            || !target->IsAlive() || !target->IsInMap(bot)) return false;
        auto const f=Find(bot);
        return NativeSkeleton(f,target) && SkeletonsCollected(bot,f);
    }
    bool Handles(Player* bot,Unit* target)
    {
        if (!bot || !target || target->GetMapId()!=532 || !target->IsInMap(bot)
            || (target->GetEntry()!=Boss && target->GetEntry()!=Skeleton)) return false;
        auto const f=Find(bot);
        return f.boss && (target==f.boss
            || NativeSkeleton(f,target)
            || (target->IsWithinDistInMap(f.boss,65.0f)
            && partypos::EngagedByParty(bot,target)));
    }
    Player* Owner(Player* bot,Unit* target)
    {
        auto const f=Find(bot);
        if (!f.boss || !target) return nullptr;
        if (target==f.boss) return f.main;
        // The collector (prot paladin) owns all airborne skeletons, including
        // leaks to healers/DPS.  The main tank is only the fallback when the
        // collector is dead; ordinary AoE and taunt/rescue rules still apply,
        // so either tank can pick a leak up without a per-skeleton gate.
        if (Air(f) && target->GetEntry()==Skeleton)
            return f.adds && f.adds->IsAlive() ? f.adds : f.main;
        return f.adds ? f.adds : f.main;
    }
    bool IsTank(Player* bot,Unit* patient)
    {
        auto const f=Find(bot);return f.boss && patient && (patient==f.main || patient==f.adds);
    }
    bool CanHoldPosition(Player* bot,Fight const& f,SkeletonWork const& work)
    {
        if (!f.boss || !f.boss->IsInCombat() || bot==f.main) return false;
        bool const airWork=f.phase==Phase::Air && SpreadAfterBones(bot,f) && !work.skeletons.empty();
        if (f.phase!=Phase::Ground && !airWork) return false;
        bool const melee=GroundMelee(bot,f);
        if (!airWork && !melee && std::hypot(bot->GetPositionX()-f.boss->GetPositionX(),
                bot->GetPositionY()-f.boss->GetPositionY())
                <bot->GetCombinedCombatReach(f.boss,true)+Geometry::MeleeMargin) return false;
        G3D::Vector3 const point{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()};
        // Candidate seats reserve arrival slack. A member already standing at a
        // safe working point uses the real range, not the next seat's buffer.
        if (!work.Allows(point,nullptr,0.0f)) return false;
        return partypos::SafeFromHazards(bot,point.x,point.y) && PointAllowed(bot,f,point)
            && (!melee || bot->CanReachWithMeleeAttack(f.boss));
    }
    bool AllowsTarget(Player* bot,Unit* target)
    {
        if (target && target->GetEntry()==Skeleton && target->GetMapId()==532)
        {
            auto const f=Find(bot);
            // Stage A: no skeleton damage while the bone rain is native or
            // the wave has not bunched yet.  Stage B reuses the common AoE
            // rules; the collector's tank/melee ownership is not re-inspected.
            if (f.boss && bot!=f.main && bot!=f.adds)
                if ((Air(f) && !BonesFinished(f)) || !SkeletonsCollected(bot,f))
                    return false;
            if (f.boss && SpreadAfterBones(bot,f) && !FreeToCollect(bot,f))
            {
                // Admission checks the current working point. Re-running the
                // seat optimizer here invalidated active AoE when a skeleton
                // moved only inside the candidate's one-yard arrival buffer.
                return CanHoldPosition(bot,f,SkeletonWorkingPosition(bot,f));
            }
        }
        if (!target || target->GetEntry()!=Boss || target->GetMapId()!=532) return true;
        auto const f=Find(bot);if (!f.boss || target!=f.boss) return true;
        if (f.phase!=Phase::Ground) return false;
        if (bot==f.main) return true;
        // The collector and damage dealers finish the surviving wave before
        // returning to Nightbane, even after his native phase becomes ground.
        if (!PlayerbotAI::IsHeal(bot) && AddsPresent(bot,f)) return false;
        if (PlayerbotAI::IsTank(bot)) return true;
        if (GroundMelee(bot,f) && (!bot->CanReachWithMeleeAttack(target)
            || !partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))) return false;
        // Position is the mechanic's business: the seat admission was already
        // enforced when the seat was chosen, so a target check must not repeat
        // it.  Repeating it turned a few centimetres of carry drift into
        // "cannot attack" for a whole phase.
        return f.boss->GetVictim()==f.main;
    }
    bool RouteAllowed(Player* bot,Movement::PointsArray const& path)
    {
        auto const f=Find(bot);if (!f.boss) return true;
        if (path.empty()) return false;
        // Emergency escape may temporarily lose LOS/coverage. The ordinary
        // positioning pass restores those after leaving the damaging floor.
        bool const escaping=bot->GetMotionMaster()->RequestedBotMovementOwner()==MovementOwner::Escape;
        return PointAllowed(bot,f,path.back(),nullptr,escaping);
    }
    bool Tick(PlayerbotAI* ai,bool& moving,bool* holdActions)
    {
        moving=false;
        if (holdActions) *holdActions=false;
        Player* bot=ai?ai->GetBot():nullptr;
        auto const f=Find(bot);
        if (!f.boss) return false;
        Trace(bot,f);
        if (FreeToCollect(bot,f))
        {
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
            return false;
        }
        auto trace=[&](char const* reason,char const* failure="")
        {
            if (!std::getenv("BOT_KARA_AUDIT")) return;
            static thread_local std::map<uint32,uint32> at;
            uint32 const now=WorldTimer::getMSTime();
            if (at[bot->GetGUIDLow()] && WorldTimer::getMSTimeDiff(at[bot->GetGUIDLow()],now)<2000) return;
            at[bot->GetGUIDLow()]=now?now:1;
            auto& motion=*bot->GetMotionMaster();
            sLog.outError("[NIGHTBANE-MOVE] tick=%u guid=%u phase=%u reason=%s failure=%s motion=%u moving=%u cast=%u escape=%u reaction=%u",
                now,bot->GetGUIDLow(),uint32(f.phase),reason,failure,uint32(motion.GetCurrentMovementGeneratorType()),
                uint32(bot->IsMoving()),uint32(bot->IsNonMeleeSpellCasted(false,false,true)),
                uint32(motion.OwnsBotMovement(MovementOwner::Escape)),uint32(motion.OwnsBotMovement(MovementOwner::Reaction)));
        };
        // The main tank controls the head by reaching its selected radial seat.
        // Audit that position, without requiring a particular boss position.
        if (bot==f.main && f.phase==Phase::Ground && f.boss->IsInCombat())
        {
            GroundLayout layout;
            bool const picked=f.boss->GetVictim()==f.main;
            float distance=-1.0f;
            bool atSeat=false;
            if (GroundPlan(bot,f,layout))
            {
                auto const& seat=layout.seats[layout.side];
                distance=std::hypot(bot->GetPositionX()-seat.x,bot->GetPositionY()-seat.y);
                atSeat=distance<=Geometry::SeatDeadZone;
            }
            static thread_local uint32 lastAt=0;
            static thread_local int lastCode=-1;
            uint32 const now=WorldTimer::getMSTime();
            int const code=(picked?1:0)|(atSeat?2:0);
            if (lastCode!=code || !lastAt || WorldTimer::getMSTimeDiff(lastAt,now)>=5000)
            {
                lastAt=now?now:1;lastCode=code;
                sLog.outError("[NIGHTBANE-TANK] tick=%u guid=%u picked=%u atSeat=%u seatError=%.2f victim=%u seat=%.1f,%.1f center=%.1f,%.1f",
                    now,bot->GetGUIDLow(),uint32(picked),uint32(atSeat),distance,
                    f.boss->GetVictim()?f.boss->GetVictim()->GetGUIDLow():0,
                    layout.seats[layout.side].x,layout.seats[layout.side].y,
                    layout.center.x,layout.center.y);
            }
        }
        // Leaving fire and returning to a role position are one request. The
        // endpoint must satisfy ordinary role admission and be free of hazards;
        // a separate escape must not send the member back across the tank.
        bool const unsafe=bot!=f.main && f.phase==Phase::Ground && f.boss->IsInCombat()
            && !partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY());
        // The retained airborne victim must finish its distant safe return.
        // Keep the same protection if the old target survives into ground.
        bool const landingReturn=RetreatingVictim(bot,f);
        movementplanning::Frame planning(movementplanning::Frame::Allowed() || unsafe);
        // The main tank controls the live head through its position. Ordinary
        // autonomous reactions stop movement before executing, so keep this
        // return exclusive until the radial seat is reached, including frames
        // where replanning is deferred. Native control and command priority stay
        // in the shared movement/dispatcher gates.
        if (holdActions) *holdActions=unsafe || landingReturn || Air(f)
            || (bot==f.main && f.boss->IsInCombat() && (f.phase==Phase::Ground
                || (f.phase==Phase::Landing && f.boss->GetVictim()==bot)));
        MotionMaster::MovementScope owner(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
        if (!bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::BossMechanic)) {trace("owner");return true;}
        auto const working=SkeletonWorkingPosition(bot,f);
        if (CanHoldPosition(bot,f,working))
        {
            if (holdActions) *holdActions=false;
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
            trace("safe-hold");return true;
        }
        // Stage the seat retry set across ticks.  Re-picking a seat the route
        // already rejected burns the planning frame every tick (one pull logged
        // 4782 navmesh retries). Recheck each failed point after five seconds;
        // transient obstacles must not exclude it for the entire phase.
        struct SeatRetry
        {
            ObjectGuid boss;uint64 generation=0;uint32 wave=0;float anchorX=0,anchorY=0;
            Phase phase=Phase::Intro;
            RejectedPoints rejected;bool blockedLogged=false;
            std::map<std::pair<float,float>,uint32> rejectedAt;
            uint32 refreshedAt=0;
            partypos::Slot goal;bool goalValid=false;
        };
        static std::mutex seatRetryMutex;
        static std::map<std::tuple<uint32,uint32,uint32>,SeatRetry> seatRetries;
        SeatRetry* retry=nullptr;
        if (bot->GetGroup())
        {
            std::lock_guard<std::mutex> lock(seatRetryMutex);
            auto& state=seatRetries[{bot->GetInstanceId(),bot->GetGroup()->GetId(),bot->GetGUIDLow()}];
            float const anchorX=f.phase==Phase::Ground?f.boss->GetPositionX():f.groundX;
            float const anchorY=f.phase==Phase::Ground?f.boss->GetPositionY():f.groundY;
            uint32 const wave=f.boss->AI()->GetScriptData()>>8;
            if (state.boss!=f.boss->GetObjectGuid() || state.generation!=f.generation
                || state.wave!=wave || state.phase!=f.phase
                || std::hypot(state.anchorX-anchorX,state.anchorY-anchorY)>0.5f)
            {
                state.boss=f.boss->GetObjectGuid();state.generation=f.generation;state.wave=wave;
                state.phase=f.phase;
                state.anchorX=anchorX;state.anchorY=anchorY;
                state.rejected.clear();state.rejectedAt.clear();state.blockedLogged=false;state.goalValid=false;
                state.refreshedAt=WorldTimer::getMSTime();
            }
            uint32 const now=WorldTimer::getMSTime();
            if (WorldTimer::getMSTimeDiff(state.refreshedAt,now)>=5000)
            {
                state.refreshedAt=now;
                for (auto it=state.rejectedAt.begin();it!=state.rejectedAt.end();)
                    if (WorldTimer::getMSTimeDiff(it->second,now)>=5000)
                    {
                        state.rejected.erase(it->first);
                        it=state.rejectedAt.erase(it);
                        state.blockedLogged=false;
                    }
                    else ++it;
            }
            retry=&state;
        }
        if (!retry) return false;
        RejectedPoints& rejected=retry->rejected;
        // Keep the chosen seat across ticks: the mechanic's point only changes
        // when the boss anchor, phase or wave changes, so the grid scan and its
        // placement checks are reused instead of recomputed every tick.
        // The seat cache is only safe while the boss is tanked in place: before
        // the pull and during the landing the layout still moves under the
        // raid, so a remembered point would strand a bot away from its seat.
        // The main tank always reads the currently selected radial seat. Its
        // old ordinary seat or the previous side must not survive a tank/side
        // handoff just because that point remains otherwise safe.
        // Reuse the gather goal in flight too. Once collection releases a DPS,
        // bypass that goal so the normal spread destination takes over now.
        bool const cacheable=bot!=f.main && ((f.phase==Phase::Ground && f.boss->IsInCombat())
            || (Air(f) && !SpreadAfterBones(bot,f)));
        for (;;)
        {
            partypos::Slot slot;
            bool const cached=cacheable && retry->goalValid && !rejected.count({retry->goal.x,retry->goal.y})
                && partypos::SafeFromHazards(bot,retry->goal.x,retry->goal.y)
                && working.Allows({retry->goal.x,retry->goal.y,retry->goal.z})
                && PointAllowed(bot,f,{retry->goal.x,retry->goal.y,retry->goal.z});
            if (cached) slot=retry->goal;
            else if (!MakeSlot(bot,f,slot,&rejected))
            {
                if (GroundMelee(bot,f) && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                {
                    bot->AttackStop();
                    bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
                    trace("melee-wait");
                }
                else
                {
                    trace(rejected.empty()?"no-slot":"routes-exhausted");
                    if (!retry->blockedLogged)
                    {
                        retry->blockedLogged=true;
                        sLog.outError("[NIGHTBANE-GRID] tick=%u guid=%u phase=%u phase-blocked rejected=%u",
                            WorldTimer::getMSTime(),bot->GetGUIDLow(),uint32(f.phase),unsigned(rejected.size()));
                    }
                }
                return true;
            }
            retry->blockedLogged=false;
            retry->goal=slot;retry->goalValid=true;
            spread::Point goal{slot.x,slot.y,slot.z};
            // The terrain has already selected the two radial tank seats. Move to
            // that seat directly; a boss-centering carry would first send the tank
            // beyond the chase radius and turn the breath through the raid.
            if (std::hypot(bot->GetPositionX()-slot.x,bot->GetPositionY()-slot.y)<=Geometry::SeatDeadZone)
            {
                if (holdActions) *holdActions=false;
                bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
                return true;
            }
            if (!ai->CanMove()) {trace("control");return true;}
            char const* failure="";
            moving=encounterposition::MoveToPoint(bot,goal,
                [bot](Movement::PointsArray const& path){return RouteAllowed(bot,path);},f.boss,Geometry::SeatDeadZone,false,&failure);
            // A required move still preempts casting, using the public seat
            // cancellation receipt after the native path actually launches.
            // Deferred planning or rejected routes must not destroy the cast.
            if (moving && !bot->movespline->Finalized() && (!failure || std::strcmp(failure,"continuing")))
                encounterposition::InterruptSlotCast(ai,bot);
            trace(moving?"route":"route-rejected",failure?failure:"");
            if (std::getenv("BOT_KARA_AUDIT") && (!rejected.empty() || !moving))
                sLog.outError("[NIGHTBANE-CANDIDATE] tick=%u guid=%u phase=%u attempt=%u x=%.3f y=%.3f accepted=%u failure=%s",
                    WorldTimer::getMSTime(),bot->GetGUIDLow(),uint32(f.phase),unsigned(rejected.size()+1),
                    slot.x,slot.y,uint32(moving),failure?failure:"");
            if (moving || (failure && (!std::strcmp(failure,"planning-deferred") || !std::strcmp(failure,"movement-owner"))))
                return true;
            // This candidate passed point admission but failed the complete route.
            // Try the next one now; do not restart the same request next tick.
            rejected.emplace(slot.x,slot.y);
            retry->rejectedAt[{slot.x,slot.y}]=WorldTimer::getMSTime();
            retry->goalValid=false;
        }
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
