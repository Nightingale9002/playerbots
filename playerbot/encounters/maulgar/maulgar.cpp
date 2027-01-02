#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/MeleeTargetEscape.h"
#include "playerbot/FleeTargetPolicy.h"
#include "playerbot/strategy/DpsFsm.h"
// Migrated from playerbot/Maulgar*.h (file-architecture move only).
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/PartyControl.h"
#include "playerbot/MovementPlanningTick.h"
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"

namespace ai::maulgar
{
    // Index, gathering point, target order and healer slots are fixed.
    // The class mix is recorded from the actual roster after assigning duties.
    static std::vector<spread::EncounterGroupSpec> const& Groups()
    {
        static std::vector<spread::EncounterGroupSpec> const groups{
            {MapId, Leader, 0, "maintank", {95.331f, 144.816f, -10.724f}, {18831}, {}, 2},
            {MapId, Leader, 1, "magetank", {123.105f, 156.056f, -14.5589f}, {18832}, {}, 2},
            {MapId, Leader, 2, "kiggler", {115.574f, 223.624f, -5.39058f}, {18835}, {}, 1},
            {MapId, Leader, 3, "raid", {98.874f, 194.98f, -10.811f}, {18836,18834}, {}, 2},
        };
        return groups;
    }

    std::set<uint32> const& CouncilEntries()
    {
        static std::set<uint32> const entries=[] {
            std::set<uint32> result{Leader};
            for(auto const& group:Groups())
                result.insert(group.targets.begin(),group.targets.end());
            return result;
        }();
        return entries;
    }

    encountergroup::ReadyDuties BuildReadyDuties(std::vector<encountergroup::ReadyMember> roster)
    {
        using namespace ai::encountergroup;
        auto specs=Groups();
        ReadyDuties out;
        auto fail=[&](char const* error) {out.error=error;return out;};
        if(roster.size()!=25)return fail("莫加尔职责需要全团共25人。请先补齐或调整人数。");
        std::set<unsigned> identities;
        for(auto const& m:roster)
            if(!m.member.guid || !spread::IsPlayerClassId(m.member.classId)
                || !identities.insert(m.member.guid).second)return fail("团员身份无效或重复。");
        std::sort(roster.begin(),roster.end(),[](auto const& a,auto const& b) {
            return a.human!=b.human ? !a.human : a.member.guid<b.member.guid;
        });
        auto groupOf=[&](uint32 target) {
            for(unsigned g=0;g<specs.size();++g)
                if(specs[g].map==MapId && specs[g].encounterEntry==Leader
                    && std::find(specs[g].targets.begin(),specs[g].targets.end(),target)!=specs[g].targets.end())return g;
            return unsigned(specs.size());
        };
        unsigned const main=groupOf(Leader),mage=groupOf(18832),kiggler=groupOf(18835),raid=groupOf(18836);
        if(specs.size()!=4 || main==specs.size() || mage==specs.size() || kiggler==specs.size()
            || raid==specs.size() || groupOf(18834)!=raid || main==mage || main==kiggler
            || main==raid || mage==kiggler || mage==raid || kiggler==raid)
            return fail("缺少有效的莫加尔分组策略。");
        spread::GroupAssignment assignment;
        assignment.membersPerGroup.resize(specs.size());
        std::set<unsigned> used;
        auto take=[&](unsigned group,auto predicate) -> ReadyMember const* {
            for(auto const& m:roster)
                if(!used.count(m.member.guid) && predicate(m))
                {used.insert(m.member.guid);assignment.membersPerGroup[group].push_back(m.member.guid);return &m;}
            return nullptr;
        };
        auto tank=[](auto const& m){return m.member.tank && !m.member.healer;};
        auto const* mainTank=take(main,[&](auto const& m){return m.mainTank && tank(m);});
        auto const* bear=take(raid,[](auto const& m){return m.member.tank && m.member.classId==11;});
        if(!bear)return fail("缺少负责盲眼的熊坦。");
        if((!mainTank && !take(main,tank)) || !take(raid,tank))return fail("缺少莫加尔或奥尔姆的坦克。");
        auto const* mageTank=take(mage,[](auto const& m){return !m.member.healer && !m.member.tank
            && m.member.classId==8 && (m.abilities&ReadySpellsteal);});
        if(!mageTank)return fail("缺少会法术偷取的法师坦。");
        out.automatic=!mageTank->human;
        for(unsigned i=0;i<2;++i)
        {
            auto const* warlock=take(kiggler,[](auto const& m){return m.member.classId==9 && !m.member.healer;});
            if(!warlock)return fail("缺少萨满Boss的两名术士远程坦。");
            out.automatic=out.automatic && !warlock->human;
        }
        // [2026-12-10 站长口径] 每组"主刷本组坦克"的第一个治疗优先奶骑/戒律，
        //   其余治疗名额再给团刷职业；没有合适职业时才回退。
        auto tankHealer=[](auto const& m)
        {
            return m.member.healer && (m.specialization=="hpal" || m.specialization=="discipline"
                || (m.specialization.empty() && m.member.classId==2));
        };
        for(unsigned g=0;g<specs.size();++g)
            for(unsigned i=0;i<specs[g].healers;++i)
            {
                ReadyMember const* picked=i==0?take(g,tankHealer):nullptr;
                if(!picked && !take(g,[](auto const& m){return m.member.healer;}))
                    return fail("缺少各坦克组所需的治疗。");
            }
        for(auto const& m:roster)
            if(used.insert(m.member.guid).second)assignment.membersPerGroup[raid].push_back(m.member.guid);
        // The tactical groups describe actual duties, independently of the five
        // social subgroups and the recruitment template's optional DPS classes.
        for(unsigned g=0;g<specs.size();++g)
        {
            std::map<unsigned,unsigned> classes;
            specs[g].healers=0;
            for(unsigned guid:assignment.membersPerGroup[g])
                for(auto const& m:roster)if(m.member.guid==guid)
                {++classes[m.member.classId];specs[g].healers+=m.member.healer;break;}
            specs[g].composition.assign(classes.begin(),classes.end());
        }
        std::vector<spread::GroupMember> members;
        for(auto const& m:roster)members.push_back(m.member);
        out.plan=BuildAssigned(specs,members,assignment);
        if(!out.plan.valid)return fail("实际阵容无法生成完整的Boss职责。");
        std::vector<ReadyMember const*> hunters;
        for(auto const& m:roster)
            if(m.member.classId==3 && !m.member.healer && (m.abilities&ReadyMisdirection))hunters.push_back(&m);
        if(hunters.size()<3){out.plan.valid=false;return fail("缺少三名会误导的猎人。");}
        // [2026-12-12 站长口径] 玩家是猎人时：误导岗位优先给 bot 猎人，bot 不够才轮到真人。
        //   机器人按原目标顺序 18831→18834→18836 占前三个名额，真人排在最后；
        //   真人确实被排进误导岗时 automatic 才转手动起手公告。
        std::stable_partition(hunters.begin(),hunters.end(),
            [](ReadyMember const* m){return !m->human;});
        unsigned i=0;
        for(uint32 target:{18831u,18834u,18836u})
        {
            auto const* hunter=hunters[i++];
            out.misdirection[hunter->member.guid]=out.plan.owners.at(target);
            out.automatic=out.automatic && !hunter->human;
        }
        return out;
    }
}

namespace ai::maulgarmovement {

Creature* Boss(Player* bot, uint32 entry)
{
    return bot && bot->GetMapId() == 565
        ? encountertactics::FindCreature(bot, entry, 120.0f, false) : nullptr;
}

float SpellRadius(uint32 spell) {
        SpellEntry const* entry=sServerFacade.LookupSpellInfo(spell);
        if(!entry)return 0.0f;
        float radius=0.0f;
        for(uint8 effect=0;effect<MAX_EFFECT_INDEX;++effect)
            if(SpellRadiusEntry const* value=sSpellRadiusStore.LookupEntry(entry->EffectRadiusIndex[effect]))
                radius=std::max(radius,GetSpellRadius(value));
        return radius;
    }

float Radius(Player* bot, uint32 spell) {
        float const radius=SpellRadius(spell);
        return radius>0.0f?radius+bot->GetCombatReach()+2.0f:0.0f;
    }

Hazard SpellHazard(WorldObject* source, hazard::HazardKind kind, uint32 spell, float radius) {
        Hazard value;
        value.kind=kind;
        value.source=source?source->GetObjectGuid():ObjectGuid();
        value.spell=spell;
        if(source)
        {
            value.x=source->GetPositionX();
            value.y=source->GetPositionY();
            value.z=source->GetPositionZ();
        }
        value.radius=radius;
        return value;
    }

std::vector<Hazard> IdleHazards(Player* bot) {
        std::vector<Hazard> hazards;
        std::list<Unit*> nearby;
        MaNGOS::AnyUnitInObjectRangeCheck check(bot,120.0f);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(nearby,check);
        Cell::VisitAllObjects(bot,searcher,120.0f);
        for(Unit* unit:nearby)
        {
            if(!unit->IsCreature() || !unit->IsInWorld())continue;
            Creature* actor=static_cast<Creature*>(unit);
            if(!bot->CanAttack(actor) || !actor->CanInitiateAttack() || actor->IsNoAggroOnSight())continue;
            // 半径/参战过滤统一由 hazard::IdleMobHazard() 决定（combat reach + 8 码），
            // 不再用 attack distance + 两身位 + 2 的私有口径。
            Hazard value;
            if(hazard::IdleMobHazard(bot,actor,value))
                hazards.push_back(value);
        }
        return hazards;
    }

std::vector<Hazard> CombatHazards(Player* bot) {
        std::vector<Hazard> hazards;
        if(!bot || !bot->IsAlive() || !bot->GetPlayerbotAI() || bot->isRealPlayer()
            || bot->GetMapId()!=565 || !bot->GetGroup())return hazards;
        Player* tank=encountergroup::PlannedOwner(bot,18831);
        if(!tank && !encountergroup::Active(bot))return hazards;
        // Arcing Smash：按 boss 当前朝向的正面半平面判定，统一用 HazardKind::FrontCone。
        if(Creature* boss=Boss(bot,18831); boss && tank!=bot)
            hazards.push_back(SpellHazard(boss,hazard::HazardKind::FrontCone,39144,Radius(bot,39144)));
        // Whirlwind：boss 身上的自光环触发伤害，半径取触发伤害法术 33239。
        if(Creature* boss=Boss(bot,18831); boss && boss->HasAura(33238))
            hazards.push_back(SpellHazard(boss,hazard::HazardKind::SelfAuraAoe,33238,
                std::max(0.0f,Radius(bot,33239)-hazard::HAZARD_MARGIN)));
        // Blast Wave follows Krosh between updates; this position is a live snapshot.
        if(Creature* boss=Boss(bot,18832))
            hazards.push_back(SpellHazard(boss,hazard::HazardKind::ScriptPoint,33061,
                std::max(0.0f,Radius(bot,33061)-hazard::HAZARD_MARGIN)));
        return hazards;
    }

std::vector<Hazard> Hazards(Player* bot) {
        if(bot && Preparing(bot) && !Opening(bot))return IdleHazards(bot);
        return CombatHazards(bot);
    }

bool Safe(Player* bot, std::vector<Hazard> const& hazards, Movement::PointsArray const& path) {return botmove::HazardPathSafe(bot,hazards,path);}

Movement::PointsArray Remaining(Player* bot) {
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        Movement::PointsArray remaining{current};
        if(bot->movespline->Finalized())return remaining;
        auto const& spline=bot->movespline->_Spline();
        auto const& path=spline.getPoints();
        int32 const next=bot->movespline->_currentSplineIdx()+1;
        for(int32 i=next;i<=spline.last();++i)remaining.push_back(path[i]);
        return remaining;
    }

void TraceRoute(Player* bot, char const* phase) {
        static thread_local std::map<uint32,uint32> last;
        uint32 const now=WorldTimer::getMSTime();
        uint32& at=last[bot->GetGUIDLow()];
        if(at && WorldTimer::getMSTimeDiff(at,now)<1000)return;
        at=now?now:1;
        sLog.outError("[MAULGAR-ROUTE] bot=%u phase=%s",bot->GetGUIDLow(),phase);
    }

bool RouteAroundHazards(Player* bot, std::vector<Hazard> const& hazards, Movement::PointsArray& path) {return botmove::RouteAroundHazards(bot,hazards,path);}

bool PreparationRoute(Player* bot, Point const& goal, std::vector<Hazard> const& hazards, Movement::PointsArray& route) {
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if(partypos::ReachedPoint2d(bot,goal.x,goal.y,1.0f))
        {route={current};return Safe(bot,hazards,route);}
        if(botmove::UsesGroundObstacles(bot,hazards))
            return botmove::FindGroundRoute(bot,hazards,current,goal,route);
        PathFinder finder(bot,true);
        if(!finder.calculate(current,goal,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())return false;
        route=finder.getPath();
        // A complete native path can still finish at a snapped endpoint. It
        // must satisfy the same arrival tolerance as the preparation mover.
        return RouteAroundHazards(bot,hazards,route) && (route.back()-goal).length()<=1.0f;
    }

bool MisdirectionRanges(Player* hunter, Creature* target, Player* receiver, RangedStaging& ranges) {
        PlayerbotAI* ai=hunter?hunter->GetPlayerbotAI():nullptr;
        if(!ai || !target || !receiver)return false;
        ranges.spell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","arcane shot")->Get();
        ranges.followSpell=ai->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get();
        float followMaximum=0,followMinimum=0;
        if(!ranges.spell || !ranges.followSpell || !hunter->HasSpell(ranges.spell) || !hunter->HasSpell(ranges.followSpell)
            || !ai->GetSpellRange("arcane shot",&ranges.maximum,&ranges.minimum,target)
            || !ai->GetSpellRange("steady shot",&followMaximum,&followMinimum,target)
            || !ai->GetSpellRange("misdirection",&ranges.mdMaximum,&ranges.mdMinimum,receiver))return false;
        ranges.maximum=std::min(ranges.maximum,followMaximum);
        ranges.minimum=std::max(ranges.minimum,followMinimum);
        return true;
    }

bool RangedStagingRoute(Player* bot, Creature* target, RangedStaging const& ranges, Player* receiver, Point const& tankPoint, Movement::PointsArray& bestPath, bool stationary) {
        Point const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        Point const center(target->GetPositionX(),target->GetPositionY(),target->GetPositionZ());
        float const maximum=ranges.maximum,minimum=ranges.minimum;
        float const radius=maximum-CONTACT_DISTANCE-1.0f;
        if(radius<=minimum+CONTACT_DISTANCE)return false;
        if(receiver && (tankPoint-center).length()>2.0f*(maximum-CONTACT_DISTANCE))return false;
        Movement::PointsArray candidates{start};
        float const base=std::atan2(start.y-center.y,start.x-center.x);
        for(unsigned i=0;!stationary && i<32;++i)
        {
            float const angle=base+float(i)*2*M_PI_F/32;
            candidates.push_back(center+Point(radius*std::cos(angle),radius*std::sin(angle),0));
        }
        auto hazards=IdleHazards(bot);
        auto const combat=CombatHazards(bot);
        hazards.insert(hazards.end(),combat.begin(),combat.end());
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
                float const mdDistance=(point-tankPoint).length();
                if(mdDistance>ranges.mdMaximum-CONTACT_DISTANCE || mdDistance<ranges.mdMinimum
                    || mdDistance>maximum-CONTACT_DISTANCE
                    || !bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                        tankPoint.x,tankPoint.y,tankPoint.z+receiver->GetCollisionHeight(),true))continue;
                Point const approach=tankPoint-center,offset=point-center;
                float const length2=approach.squaredLength();
                float const along=length2>0?std::clamp((offset.x*approach.x+offset.y*approach.y+offset.z*approach.z)/length2,0.0f,1.0f):0;
                if((point-(center+approach*along)).length()<minimum+CONTACT_DISTANCE+1.0f)continue;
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
            if(stationary)
            {if(!Safe(bot,hazards,path))continue;}
            else if(!PreparationRoute(bot,point,hazards,path))continue;
            float length=0;
            for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(length>=best)continue;
            best=length;bestPath=std::move(path);
        }
        return best!=std::numeric_limits<float>::max();
    }

bool LaunchStagingRoute(Player* bot, Movement::PointsArray const& route) {
        if(route.size()<2)return false;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        if(!motion.CanChangeMovement())return false;
        ai::botmove::PathOptions options;
        options.admits=[bot](Movement::PointsArray const& path)
        {
            return Safe(bot,Hazards(bot),path) && Safe(bot,IdleHazards(bot),path);
        };
        return ai::botmove::MoveAlongPath(bot,route,options);
    }

maulgarstate::Store<Preparation>& Preparations() {
        return maulgarstate::SharedStore<Preparation>();
    }

maulgarstate::Key PreparationScope(Player* bot) {return {reinterpret_cast<std::uintptr_t>(bot->GetMap()),bot->GetInstanceId(),bot->GetGroup()->GetId()};}

PreparationAccess FindPreparation(Player* bot) {
        if(!bot || bot->GetMapId()!=565 || !bot->IsInWorld() || !bot->GetGroup())return {};
        return Preparations().Find(PreparationScope(bot),WorldTimer::getMSTime());
    }

// Only the combat copy changes. The next pull keeps its assigned receivers.
void UpdateOffTanks(Player* scope, encountergroup::Plan& plan, Creature* olm)
{
    if (!olm || !olm->IsAlive() || !olm->IsInCombat() || !plan.owners.count(18834)
        || !plan.owners.count(18836)) return;
    unsigned& current=plan.owners.at(18834);
    unsigned& relief=plan.owners.at(18836);
    Player* holder=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,current));
    Player* next=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,relief));
    if (!next || next==holder || !next->IsAlive() || next->GetGroup()!=scope->GetGroup()
        || next->IsBeingTeleported() || next->HasAura(33130)
        || next->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)) return;
    auto decay=[](Player* tank) -> unsigned {
        auto* aura=tank->GetSpellAuraHolder(33129);
        return aura ? aura->GetStackAmount() : 0u;
    };
    if (holder && holder->IsAlive() && holder->GetGroup()==scope->GetGroup())
    {
        // Do not reverse an outstanding handoff while the taunt is in flight.
        if (!holder->HasAura(33130)
            && (olm->GetVictim()!=holder || decay(holder)<3 || decay(next)>=decay(holder))) return;
    }
    std::swap(current,relief);
    sLog.outString("[MAULGAR-SWAP] olm=%u blindeye=%u stacks=%u coil=%u",current,relief,
        holder ? decay(holder) : 0u,unsigned(holder && holder->HasAura(33130)));
}

bool PreparationTarget(Unit* target) {
        return target && target->GetMapId()==565 && target->GetEntry()==18831;
    }

PreparationAccess CurrentPreparation(Player* bot) {
        auto access=FindPreparation(bot);if(!access)return {};
        Preparation& state=*access;
        if(!state.refreshed || WorldTimer::getMSTimeDiff(state.refreshed,WorldTimer::getMSTime())>=30000)return {};
        Creature* boss=bot->GetMap()->GetCreature(state.target);
        Player* driver=bot->GetMap()->GetPlayer(state.driver);
        encountergroup::Plan locked;
        std::uint64_t dutyGeneration=0;
        if(!encountergroup::ReadyPlan(bot,locked,nullptr,nullptr,&dutyGeneration)
            || dutyGeneration!=state.dutyGeneration)
        {state.refreshed=0;return {};}
        if(!boss || !boss->IsAlive() || !driver || !driver->IsInWorld()
            || driver->GetGroup()!=bot->GetGroup()
            || (!state.opening && (boss->IsInCombat() || driver->IsInCombat())))
        {state.refreshed=0;return {};}
        if(state.opening)return access;
        PullStrategy* pull=PullStrategy::Get(driver->GetPlayerbotAI());
        bool const pending=pull && pull->IsPullPendingToStart() && pull->GetTarget()==boss;
        if(pending)state.pendingObserved=true;
        else if(state.pendingObserved){state.refreshed=0;return {};}
        return access;
    }

bool Preparing(Player* bot) { return bool(CurrentPreparation(bot)); }

bool Opening(Player* bot) { auto state=CurrentPreparation(bot);return state && state->opening; }

bool Prepare(Player* driver, Unit* target) {
        if(!PreparationTarget(target))return true;
        if(!driver->GetGroup() || target->IsInCombat() || driver->IsInCombat())return false;
        encountergroup::Plan plan;
        std::map<unsigned,unsigned> misdirection;
        std::uint64_t dutyGeneration=0;
        if(!encountergroup::ReadyPlan(driver,plan,&misdirection,nullptr,&dutyGeneration,true))return false;
        auto access=Preparations().Get(PreparationScope(driver),WorldTimer::getMSTime());
        Preparation& state=*access;
        auto const specs=plan.specs;
        std::vector<spread::GroupMember> roster;
        for(auto const& member:plan.membership)
        {
            Player* player=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,member.first));
            if(!player || !player->IsInWorld() || !player->IsInMap(driver) || player->IsBeingTeleported())return false;
            roster.push_back({member.first,player->getClass(),bool(plan.healers.count(member.first)),false});
        }
        bool const changed=!state.refreshed || state.target!=target->GetObjectGuid()
            || state.driver!=driver->GetObjectGuid() || state.dutyGeneration!=dutyGeneration
            || state.plan.membership!=plan.membership
            || state.plan.healers!=plan.healers || state.plan.owners!=plan.owners
            || state.plan.coOwners!=plan.coOwners || state.plan.specs!=plan.specs;
        state.refreshed=WorldTimer::getMSTime(); if(!state.refreshed)state.refreshed=1;
        if(changed)
        {
            state.plan=std::move(plan);state.goals.clear();state.firingGoals.clear();state.coordinator.reset();
            state.solved=state.pendingObserved=state.opening=false;
        }
        state.target=target->GetObjectGuid();state.driver=driver->GetObjectGuid();
        state.dutyGeneration=dutyGeneration;
        if(!state.plan.valid)return false;
        if(!state.solved)
        {
            state.generation=Preparations().NextToken();
            state.goals.clear();
            state.firingGoals.clear();
            std::map<unsigned,std::vector<Hazard>> obstacles;
            std::vector<Point> groupPoints(specs.size());
            for(auto const& member:roster)
                if(Player* player=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,member.guid)))
                    obstacles.emplace(member.guid,IdleHazards(player));
            // Keep the configured group points as the desired locations. If a
            // point is unsafe or unreachable for any member, choose the nearest
            // safe staging point with a complete safe native route for everyone.
            for(unsigned g=0;g<specs.size();++g)
            {
                struct Redirect
                {Player* hunter;Player* receiver;Creature* target;RangedStaging ranges;};
                std::vector<Redirect> redirects;
                // [2026-12-12] bot 猎人的射击位必须同时满足对 Boss 和对误导接收者的双端几何。
                //   方案里有真人起手时（automatic=false，公告为手动起手）也照样为 bot 猎人预站位，
                //   所以按"猎人是否为 bot"逐条过滤，而不是整体跳过；真人猎人由玩家自己完成。
                for(auto const& md:misdirection)
                {
                    if(state.plan.membership.at(md.second)!=g)continue;
                    Player* hunter=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,md.first));
                    if(!hunter || hunter->isRealPlayer() || !hunter->GetPlayerbotAI())continue;
                    Player* receiver=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,md.second));
                    uint32 entry=0;
                    for(auto const& owner:state.plan.owners)if(owner.second==md.second)entry=owner.first;
                    Creature* actor=Boss(driver,entry);RangedStaging ranges;
                    if(!MisdirectionRanges(hunter,actor,receiver,ranges))return false;
                    redirects.push_back({hunter,receiver,actor,ranges});
                }
                Point const desired(specs[g].point.x,specs[g].point.y,specs[g].point.z);
                Movement::PointsArray candidates{desired};
                for(float radius:{4.0f,8.0f,12.0f,18.0f,24.0f,30.0f})
                    for(unsigned i=0;i<16;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/16.0f;
                        candidates.push_back(desired+Point(radius*std::cos(angle),radius*std::sin(angle),0));
                    }
                bool const mageGroup=std::find(specs[g].targets.begin(),specs[g].targets.end(),18832u)!=specs[g].targets.end();
                Creature* krosh=mageGroup?Boss(driver,18832):nullptr;
                if(mageGroup && !krosh)return false;
                if(krosh)
                {
                    float stagingRadius=0.0f;
                    for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    {
                        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                        if(!member)return false;
                        stagingRadius=std::max(stagingRadius,krosh->GetAttackDistance(member)
                            +krosh->GetObjectBoundingRadius()+member->GetObjectBoundingRadius()+3.0f);
                    }
                    for(unsigned i=0;i<32;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/32.0f;
                        candidates.emplace_back(krosh->GetPositionX()+stagingRadius*std::cos(angle),
                            krosh->GetPositionY()+stagingRadius*std::sin(angle),krosh->GetPositionZ());
                    }
                }
                float bestCost=std::numeric_limits<float>::max();Point best;
                for(Point point:candidates)
                {
                    if(!partypos::TerrainOK(driver->GetMap(),point.z,point.x,point.y,point.z))continue;
                    float const cost=(point-desired).squaredLength(); if(cost>=bestCost)continue;
                    bool valid=true;
                    std::map<unsigned,Point> candidateFiring;
                    for(auto const& redirect:redirects)
                    {
                        Movement::PointsArray firingRoute;
                        if(!RangedStagingRoute(redirect.hunter,redirect.target,redirect.ranges,redirect.receiver,point,firingRoute))
                        {valid=false;break;}
                        candidateFiring[redirect.hunter->GetGUIDLow()]=firingRoute.back();
                    }
                    if(!valid)continue;
                    // Keep the original whole-group checks for receiving anchors;
                    // healers get their separate raid-side goals below.
                    for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    {
                        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                        // 真人玩家不参与预站位：既不要求走到准备点，也不让 ta 的
                        // 当前位置/路线否决 bot 的选点。
                        if(member && member->isRealPlayer())continue;
                        if(!member || !member->IsAlive() || !Safe(member,obstacles.at(guid),{point})){valid=false;break;}
                        if(krosh)
                        {
                            float const distance=std::hypot(point.x-krosh->GetPositionX(),point.y-krosh->GetPositionY());
                            // The combat hold range is inside native aggro range;
                            // preparation only needs a safe point with line of sight.
                            if(distance<Radius(member,33061)+1.5f
                                || !driver->GetMap()->IsInLineOfSight(point.x,point.y,point.z+member->GetCollisionHeight(),
                                    krosh->GetPositionX(),krosh->GetPositionY(),krosh->GetPositionZ()+krosh->GetCollisionHeight(),true))
                            {valid=false;break;}
                        }
                        Movement::PointsArray route;
                        if(!PreparationRoute(member,point,obstacles.at(guid),route)){valid=false;break;}
                    }
                    if(valid)
                    {
                        best=point;bestCost=cost;
                        for(auto const& goal:candidateFiring)state.firingGoals[goal.first]=goal.second;
                    }
                }
                if(bestCost==std::numeric_limits<float>::max())return false;
                groupPoints[g]=best;
                for(unsigned guid:state.plan.assignment.membersPerGroup[g])
                    if(!state.plan.healers.count(guid))state.goals[guid]=best;
                DEBUG_LOG("[MAULGAR-PREP] raid=%u group=%u point=%.3f,%.3f,%.3f instance=%u plan=%llu",
                    driver->GetGroup()->GetId(),specs[g].index,best.x,best.y,best.z,driver->GetInstanceId(),
                    static_cast<unsigned long long>(state.generation));
            }
            // Keep the jointly admitted firing points through preparation. The
            // opening can revalidate them in place instead of choosing new seats.
            for(auto const& goal:state.firingGoals)state.goals[goal.first]=goal.second;
            // Healers keep their patients, but stage on the main raid's side
            // instead of sharing the tank's receiving point.
            unsigned raidGroup=0;
            for(unsigned g=1;g<specs.size();++g)
                if(state.plan.assignment.membersPerGroup[g].size()
                    >state.plan.assignment.membersPerGroup[raidGroup].size())raidGroup=g;
            state.raidAnchor=groupPoints[raidGroup];
            unsigned const maulgarTank=state.plan.owners.at(18831);
            for(unsigned guid:state.plan.healers)
            {
                Player* healer=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                if(!healer || !healer->IsAlive())return false;
                // 真人治疗不预站位；给一个阵营侧参考点即可，不参与选点校验。
                if(healer->isRealPlayer()){state.goals[guid]=state.raidAnchor;continue;}
                std::set<unsigned> patients;
                for(uint32 entry:state.plan.specs[state.plan.membership.at(guid)].targets)
                {
                    patients.insert(state.plan.owners.at(entry));
                    auto const shared=state.plan.coOwners.find(entry);
                    if(shared!=state.plan.coOwners.end())patients.insert(shared->second.begin(),shared->second.end());
                }
                Movement::PointsArray candidates{state.raidAnchor};
                for(float radius:{4.0f,8.0f,12.0f,16.0f,20.0f,24.0f})
                    for(unsigned i=0;i<32;++i)
                    {
                        float const angle=float(i)*2.0f*M_PI_F/32.0f;
                        candidates.push_back(state.raidAnchor+Point(radius*std::cos(angle),radius*std::sin(angle),0));
                    }
                Point best;float bestCost=std::numeric_limits<float>::max();
                for(Point point:candidates)
                {
                    if(!partypos::TerrainOK(driver->GetMap(),point.z,point.x,point.y,point.z)
                        || !Safe(healer,obstacles.at(guid),{point})
                        || (point-state.goals.at(maulgarTank)).length()<20.0f)continue;
                    float const cost=(point-state.raidAnchor).squaredLength();
                    if(cost>=bestCost)continue;
                    bool covered=!patients.empty();
                    for(unsigned patient:patients)
                    {
                        Player* tank=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,patient));
                        // 真人患者不预站位，不能拿 ta 的实时位置否决 bot 治疗点。
                        if(tank && tank->isRealPlayer())continue;
                        auto const goal=state.goals.find(patient);
                        if(!tank || goal==state.goals.end()){covered=false;break;}
                        float const range=std::min(32.0f,partypos::UsableCombatRange(healer,tank,partypos::ROLE_HEALER)-3.0f);
                        if((point-goal->second).length()>range
                            || !driver->GetMap()->IsInLineOfSight(point.x,point.y,point.z+healer->GetCollisionHeight(),
                                goal->second.x,goal->second.y,goal->second.z+tank->GetCollisionHeight(),true))
                        {covered=false;break;}
                    }
                    Movement::PointsArray route;
                    if(!covered || !PreparationRoute(healer,point,obstacles.at(guid),route))continue;
                    best=point;bestCost=cost;
                }
                if(bestCost==std::numeric_limits<float>::max())return false;
                state.goals[guid]=best;
                DEBUG_LOG("[MAULGAR-PREP] raid=%u phase=healer-point bot=%u group=%u point=%.3f,%.3f,%.3f raid_distance=%.3f patients=%zu plan=%llu",
                    driver->GetGroup()->GetId(),guid,state.plan.membership.at(guid),best.x,best.y,best.z,
                    (best-state.raidAnchor).length(),patients.size(),static_cast<unsigned long long>(state.generation));
            }
            state.solved=true;
            for(auto const& goal:state.goals)
                if(Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,goal.first));
                    member)
                    encountergroup::AnnouncePreparationPoint(driver,member,goal.second.x,goal.second.y,goal.second.z);
            sLog.outString("[MAULGAR-PREP] raid=%u phase=planned members=%zu instance=%u plan=%llu",
                driver->GetGroup()->GetId(),state.goals.size(),driver->GetInstanceId(),
                static_cast<unsigned long long>(state.generation));
        }
        auto blocked=[&](unsigned guid,char const* reason) {
            uint32 const now=WorldTimer::getMSTime();
            if(!state.lastWaitReport || WorldTimer::getMSTimeDiff(state.lastWaitReport,now)>=5000)
            {
                state.lastWaitReport=now;
                sLog.outString("[MAULGAR-PREP] phase=waiting bot=%u reason=%s",guid,reason);
            }
            return false;
        };
        for(auto const& goal:state.goals)
        {
            Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,goal.first));
            // 真人玩家不预站位：不因 ta 未到点/未停稳而阻止开怪。
            if(member && member->isRealPlayer())continue;
            if(!member || !member->IsAlive() || member->IsInCombat() || member->IsBeingTeleported()
                || !member->IsInMap(driver) || !member->movespline->Finalized()
                || !partypos::ReachedPoint2d(member,goal.second.x,goal.second.y,1.0f)
                || !Safe(member,IdleHazards(member),{Point(member->GetPositionX(),member->GetPositionY(),member->GetPositionZ())}))
                return blocked(goal.first,"staging");
            if(state.plan.healers.count(goal.first))
                for(uint32 entry:state.plan.specs[state.plan.membership.at(goal.first)].targets)
                {
                    Player* tank=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,state.plan.owners.at(entry)));
                    if(tank && tank->isRealPlayer())continue;
                    if(!tank || member->GetDistance(tank)>std::min(32.0f,partypos::UsableCombatRange(member,tank,partypos::ROLE_HEALER)-3.0f)
                        || !member->IsWithinLOSInMap(tank,true))return blocked(goal.first,"heal-coverage");
                }
        }
        return true;
    }

bool TickPreparation(PlayerbotAI* ai, bool& moving) {
        Player* bot=ai->GetBot();
        if(bot->isRealPlayer())return false;
        auto state=CurrentPreparation(bot);
        if(!state || state->opening || bot->IsInCombat() || !bot->IsAlive())return false;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        auto const goal=state->goals.find(bot->GetGUIDLow());
        auto obstacles=IdleHazards(bot);
        if(state->firingGoals.count(bot->GetGUIDLow()))
        {
            auto const combat=CombatHazards(bot);
            obstacles.insert(obstacles.end(),combat.begin(),combat.end());
        }
        auto const escaping=botmove::EscapeFromHazards(bot,obstacles);
        if(escaping!=botmove::HazardEscape::NotNeeded)
        {moving=escaping==botmove::HazardEscape::Moving;return true;}
        if(!state->solved || goal==state->goals.end())
        {ai::botmove::Hold(bot,MovementOwner::TrackedCone);return true;}
        Point const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if(partypos::ReachedPoint2d(bot,goal->second.x,goal->second.y,1.0f) && Safe(bot,obstacles,{current}))
        {ai::botmove::Hold(bot,MovementOwner::TrackedCone);return true;}
        moving=true;
        if(!bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone)
            && (bot->movespline->FinalDestination()-goal->second).length()<=1.0f
            && Safe(bot,obstacles,Remaining(bot)))return true;
        ai::botmove::Hold(bot,MovementOwner::TrackedCone);
        if(!ai->CanMove() || !motion.CanChangeMovement())
        {TraceRoute(bot,"prepare-cannot-move");return true;}
        if(bot->IsNonMeleeSpellCasted(false))
        {TraceRoute(bot,"prepare-casting");return true;}
        Movement::PointsArray route;
        if(PreparationRoute(bot,goal->second,obstacles,route))
        {
            TraceRoute(bot,LaunchStagingRoute(bot,route)?"prepare-position":"prepare-move-rejected");
        }
        else
        {
            // Do not keep an endpoint whose route became unavailable after
            // selection; the next preparation pass must choose reachable goals.
            state->solved=false;
            TraceRoute(bot,"prepare-no-route");
        }
        return true;
    }

} // ai::maulgarmovement

namespace ai::maulgaropening {

OpeningAccess Current(Player* bot) {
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

bool WaitingForMage(Opening const& state, unsigned guid) {
        return !state.mageLaunched && (state.mageExternal || state.misdirection.count(guid));
    }

void ReleaseMage(Opening& state, uint32 now) {
        if(!state.scheduled || state.mageLaunched)return;
        state.mageLaunched=now;
        for(auto& item:state.steps)
            if(state.mageExternal || state.misdirection.count(item.first))
            {
                item.second.begin=now;
                sLog.outString("[MAULGAR-OPEN] phase=opener-released bot=%u ms=%u mage_launch_ms=%u external=%u",
                    item.first,now,state.mageLaunched,uint32(state.mageExternal));
            }
    }

void NativeSpellLaunched(Unit* caster, SpellEntry const* spell, Unit* target) {
        Player* bot=caster && caster->IsPlayer()?static_cast<Player*>(caster):nullptr;
        if(!bot || bot->GetMapId()!=565 || !spell || !target)return;
        auto state=Current(bot);
        if(!state || !state->scheduled || state->mageLaunched || bot->GetGUIDLow()!=state->mage)return;
        if(target!=maulgarmovement::Boss(bot,18832))return;
        if(state->mageExternal)
        {
            if(!bot->isRealPlayer() || IsPositiveSpell(spell,bot,target))return;
        }
        else
        {
            auto const mage=state->steps.find(state->mage);
            if(mage==state->steps.end() || mage->second.spell!=spell->Id)return;
        }
        uint32 const now=WorldTimer::getMSTime();
        ReleaseMage(*state,now);
        sLog.outString("[MAULGAR-OPEN] phase=mage-launched bot=%u spell=%u ms=%u",state->mage,spell->Id,now);
    }

void NativeCombatStart(Unit* unit, Unit* enemy) {
        Player* bot=unit && unit->IsPlayer()?static_cast<Player*>(unit):nullptr;
        auto state=Current(bot);if(!state)return;
        auto const tank=state->tanks.find(bot->GetGUIDLow());
        if(tank==state->tanks.end())
        {
            // 普通真人玩家提前进战只记录，不据此判定开怪失败。
            if(!bot->isRealPlayer() && !state->mageEntered){state->mageFirst=false;state->failed=true;}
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
        else if(state->mageExternal && bot->GetGUIDLow()==state->mage)ReleaseMage(*state,now);
        sLog.outString("[MAULGAR-OPEN] phase=native-combat bot=%u duty=%u enemy=%u ms=%u mage_ms=%u",
            bot->GetGUIDLow(),tank->second,enemy?enemy->GetEntry():0,now,state->mageEntered);
    }

Player* Member(Player* driver, unsigned guid) {
        Player* member=driver->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
        return member && member->IsAlive() && member->IsInWorld() && member->IsInMap(driver)
            && member->GetGroup()==driver->GetGroup() && !member->IsBeingTeleported()
            && !member->HasCharmer()?member:nullptr;
    }

bool Salvation(SpellEntry const* spell) {
        if(!spell || spell->SpellFamilyName!=SPELLFAMILY_PALADIN)return false;
        for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
            if(spell->EffectApplyAuraName[i]==SPELL_AURA_MOD_THREAT && spell->EffectBasePoints[i]<0)return true;
        return false;
    }

bool CancelSalvation(Player* member) {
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

bool Reserved(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target) {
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

bool AllowsAttack(Player* bot, Unit* caster, Unit* target) {
        auto state=Current(bot);
        if(!state || !target || bot->IsFriend(target))return true;
        // Ranged openers are spells; ordinary swings/pets cannot start early.
        if(caster==bot && state->mageEntered && state->tanks.count(bot->GetGUIDLow())
            && state->entered.count(bot->GetGUIDLow()))return true;
        return caster==bot && state->steps.count(bot->GetGUIDLow())
            && state->steps.at(bot->GetGUIDLow()).sent && state->mageEntered;
    }

bool AllowsSpell(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target) {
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

float PathLength(Movement::PointsArray const& path) {
        float length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();return length;
    }

bool PlanStep(Player* bot, uint32 entry, bool tank, Step& step, bool stationary) {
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
        Point const center(target->GetPositionX(),target->GetPositionY(),target->GetPositionZ());
        maulgarmovement::RangedStaging ranges;
        ranges.maximum=maximum;ranges.minimum=minimum;
        Player* receiver=nullptr;Point tankPoint;
        if(bot->getClass()==CLASS_HUNTER)
        {
            auto opening=Current(bot);
            if(!opening || !opening->misdirection.count(bot->GetGUIDLow()))return false;
            receiver=Member(bot,opening->misdirection.at(bot->GetGUIDLow()));
            if(!maulgarmovement::MisdirectionRanges(bot,target,receiver,ranges))return false;
            step.followSpell=ranges.followSpell;
            tankPoint=Point(receiver->GetPositionX(),receiver->GetPositionY(),receiver->GetPositionZ());
        }
        if(!maulgarmovement::RangedStagingRoute(bot,target,ranges,receiver,tankPoint,step.path,stationary))return false;
        float const best=PathLength(step.path);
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

void TraceState(Player* scope, Opening const& state, char const* phase) {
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

void Finish(Player* scope, Opening& state, char const* reason) {
        encounterpull::Cancel(scope);
        TraceState(scope,state,"final-state");
        state.finished=true;
        auto prep=maulgarmovement::FindPreparation(scope);
        auto retained=prep?prep->coordinator:nullptr;
        if(prep && retained.get()==&state)
        {prep->opening=false;prep->refreshed=0;prep->coordinator.reset();}
        for(auto const& item:state.steps)
            if(Player* member=Member(scope,item.first))
                botmove::StopOwned(member,MovementOwner::TrackedCone);
        for(auto const& tank:state.tanks)
            if(Player* member=Member(scope,tank.first);member && !member->isRealPlayer())
                botmove::StopOwned(member,MovementOwner::TrackedCone);
        if(Player* owner=scope->GetMap()->GetPlayer(state.driver);
            owner && owner->GetGroup()==scope->GetGroup() && owner->GetPlayerbotAI())
            if(PullStrategy* pull=PullStrategy::Get(owner->GetPlayerbotAI()))pull->OnPullEnded();
        sLog.outString("[MAULGAR-OPEN] raid=%u phase=finished reason=%s failed=%u",
            scope->GetGroup()->GetId(),reason,uint32(state.failed));
    }

void Schedule(Player* driver, std::uint64_t token) {
        driver->m_events.AddEvent(new UnitLambdaEvent(*driver,[token](Unit& owner){Pulse(owner,token);}),
            driver->m_events.CalculateTime(20));
    }

bool Cast(Player* bot, Opening& state, uint32 spell, Unit* target, SpellCastResult* checkResult) {
        state.emitting=true;state.emitter=bot->GetGUIDLow();
        PlayerbotAI* ai=bot->GetPlayerbotAI();
        botmove::Face(bot,target);
        bool const result=!ai->SkillIssuedThisTick()
            && ai->CanCastSpell(spell,target,EFFECT_MASK_ALL,true,nullptr,false,false,false,checkResult)
            && ai->CastSpell(spell,target,nullptr,false);
        state.emitting=false;state.emitter=0;
        return result;
    }

void Pulse(Unit& owner, std::uint64_t token) {
        Player* driver=owner.IsPlayer()?static_cast<Player*>(&owner):nullptr;
        auto state=Current(driver);if(!state || state->token!=token)return;
        uint32 const now=WorldTimer::getMSTime();
        ++state->pulseCount;state->lastPulse=now;
        bool const trace=state->pulseCount==1 || WorldTimer::getMSTimeDiff(state->traceAt,now)>=1000;
        if(trace)state->traceAt=now;
        if(!Member(driver,driver->GetGUIDLow())){Finish(driver,*state,"driver-unavailable");return;}
        if(WorldTimer::getMSTimeDiff(state->started,now)>25000){state->failed=true;Finish(driver,*state,"opening-timeout");return;}
        // 通用倒数：逐秒播报与时钟由 encounterpull 统一维护。
        encounterpull::Tick(driver);
        if(!state->scheduled)
        {
            bool ready=true;
            for(auto const& tank:state->tanks)
            {
                Player* member=Member(driver,tank.first);
                if(!member || member->IsInCombat())
                {state->failed=true;Finish(driver,*state,"tank-unavailable-or-premature-combat");return;}
                if(!member->isRealPlayer() && !CancelSalvation(member))ready=false;
                if(!member->isRealPlayer() && !state->steps.count(tank.first))
                {
                    auto& motion=*member->GetMotionMaster();
                    MotionMaster::MovementScope movement(motion,MovementOwner::TrackedCone);
                    botmove::Hold(member,MovementOwner::TrackedCone);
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
                    if(partypos::ReachedPoint2d(member,goal.x,goal.y,1.0f)){step.wait="arrived";continue;}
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
                        || !maulgarmovement::Safe(member,maulgarmovement::Hazards(member),route)
                        || !maulgarmovement::Safe(member,maulgarmovement::IdleHazards(member),route))
                    {state->failed=true;Finish(driver,*state,"unsafe-ranged-staging-route");return;}
                    if(!botmove::Hold(member,MovementOwner::TrackedCone)){step.wait="hold-rejected";continue;}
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
            // 预站位、原生 GCD 与误导全部就绪后才建立倒数，播报与计划共用终点。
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
                if(hunter->isRealPlayer())continue;
                if(SpellAuraHolder* aura=hunter->GetSpellAuraHolder(34477);
                    aura && hunter->getHostileRefManager().GetThreatRedirectionTarget()==tank)
                {
                    // A resource wait can outlast the useful part of the aura.
                    if(aura->GetAuraDuration()<15000 && encounterpull::WaitingForResources(driver))
                        ready=false;
                    state->mdExpires[md.first]=now+uint32(std::max(0,aura->GetAuraDuration()));
                    state->mdCharges[md.first]=aura->GetAuraCharges();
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
            uint32 const mageLead=state->mageExternal?0u
                :state->steps.at(state->mage).moveMs+state->steps.at(state->mage).castMs;
            if (std::max(lead, mageLead) > 9750)
            {state->failed=true;Finish(driver,*state,"opening-lead-exceeds-countdown");return;}
            if(!encounterpull::Begin(driver))
            {
                state->started=now;
                Schedule(driver,token);
                return;
            }
            state->countdownUntil=encounterpull::EndsAt(driver);
            state->mageCombatAt=state->countdownUntil;
            for(auto const& md:state->mdExpires)
                if(int32(md.second-state->mageCombatAt)<5000)
                {state->failed=true;Finish(driver,*state,"misdirection-expires-before-opening");return;}
            for(auto& item:state->steps)
            {
                Step& step=item.second;
                step.begin=state->mageCombatAt+(item.first==state->mage?0:250)-step.contactMs;
                if(item.first==state->mage)step.begin=state->mageCombatAt-mageLead;
                // Hunters receive their release only from the mage's native SPELL_GO.
                bool const waitsForMage=WaitingForMage(*state,item.first);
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
            if(WaitingForMage(*state,item.first))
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

bool Start(Player* driver) {
        auto prep=maulgarmovement::CurrentPreparation(driver);
        if(!prep || !prep->solved || !prep->plan.valid)return false;
        if(prep->coordinator && !prep->coordinator->finished)return true;
        encountergroup::Plan locked;
        std::map<unsigned,unsigned> misdirection;
        std::uint64_t generation=0;
        // 真人被分配任何职责也照样进入 10 秒倒数；自动/手动只影响谁施法，
        // 不再作为“能否开始开怪”的闸门。
        if(!encountergroup::ReadyPlan(driver,locked,&misdirection,nullptr,&generation)
            || generation!=prep->dutyGeneration)return false;
        Opening state;state.driver=driver->GetObjectGuid();state.token=maulgarmovement::Preparations().NextToken();
        state.started=WorldTimer::getMSTime();
        state.mage=prep->plan.owners.at(18832);
        for(auto const& owner:prep->plan.owners)state.tanks[owner.second]=owner.first;
        for(auto const& shared:prep->plan.coOwners)
            for(unsigned guid:shared.second)state.tanks[guid]=shared.first;
        for(auto const& tank:state.tanks)
            if(tank.second==18832 || tank.second==18835)
                if(Player* member=Member(driver,tank.first); member && !member->isRealPlayer())
                    state.steps[tank.first]={tank.second};
        for(auto& item:state.steps)item.second.tank=true;
        for(auto const& md:misdirection)
        {
            uint32 entry=0;
            for(auto const& owner:prep->plan.owners)if(owner.second==md.second)entry=owner.first;
            if(!entry)return false;
            // 真人猎人不进入 bot 调度；其误导由玩家自己处理。
            if(Player* hunter=Member(driver,md.first); hunter && !hunter->isRealPlayer())
            {state.misdirection[md.first]=md.second;state.steps[md.first]={entry};}
        }
        state.mageExternal=state.steps.find(state.mage)==state.steps.end();
        prep->opening=true; // the coordinator stages only ranged casters, keeping receivers in place
        prep->coordinator=std::make_shared<Opening>(std::move(state));
        sLog.outString("[MAULGAR-OPEN] raid=%u phase=started instance=%u plan=%llu token=%llu",
            driver->GetGroup()->GetId(),driver->GetInstanceId(),static_cast<unsigned long long>(prep->generation),
            static_cast<unsigned long long>(prep->coordinator->token));
        Schedule(driver,prep->coordinator->token);
        return true;
    }

bool OwnsAI(PlayerbotAI* ai) {
        Player* bot=ai->GetBot();auto state=Current(bot);if(!state)return false;
        auto const step=state->steps.find(bot->GetGUIDLow());
        if(state->mageEntered && PlayerbotAI::IsHeal(bot))return false;
        if(state->tanks.count(bot->GetGUIDLow()) && state->entered.count(bot->GetGUIDLow())
            && state->mageEntered)return false;
        if(step!=state->steps.end() && !step->second.tank && step->second.sent && !bot->HasAura(34477))return false;
        botmove::Reserve(bot,MovementOwner::TrackedCone);
        return true;
    }

} // ai::maulgaropening

namespace ai::maulgartarget {

bool Allows(unsigned map, unsigned entry, bool melee, bool hunterPet) {
        return map != 565 || (entry != 18835 && entry != 18832) || (!melee && !hunterPet);
    }

} // ai::maulgartarget

namespace ai::maulgarcontrol {

namespace {
    constexpr uint32 WildFelStalker = 18847;
    constexpr uint32 Banish = 710;
}

// Olm the Summoner summons Wild Fel Stalkers for the whole encounter. They are
// demons, so the encounter's control duty for them is a warlock Banish. This is
// the same "assigned control" contract Delrissa and Malacrass use: the encounter
// names the duty, the ordinary cast path still performs the native cast.
bool Banishable(Unit* target) {
    return target && target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == WildFelStalker
        && target->IsAlive() && target->IsInWorld() && !target->GetCombatManager().IsInEvadeMode();
}

bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target) {
    if (!bot || caster != bot || !spell || !Banishable(target) || bot->GetMapId() != 565
        || bot->getClass() != CLASS_WARLOCK || !bot->IsAlive() || !bot->IsInWorld()
        || !target->IsInMap(bot) || !encountergroup::Active(bot)) return false;
    if (sSpellMgr.GetFirstSpellInChain(spell->Id) != Banish) return false;
    return partypos::EngagedByParty(bot, target);
}

Unit* FelStalkerToBanish(Player* bot) {
    if (!bot || !bot->IsAlive() || !bot->IsInWorld() || bot->GetMapId() != 565
        || bot->getClass() != CLASS_WARLOCK || !encountergroup::Active(bot)
        || !bot->GetGroup() || bot->IsBeingTeleported()) return nullptr;
    Unit* best = nullptr;
    float bestDistance = 0.0f;
    // Banish is single-target per caster. Replacing it repeatedly frees
    // the previous stalker and prevents another warlock from taking the new one.
    for (auto const& tracked : bot->GetTrackedAuraTargets(TRACK_AURA_TYPE_SINGLE_TARGET))
        if (sSpellMgr.GetFirstSpellInChain(tracked.first->Id)==Banish)
            if (Unit* held=bot->GetMap()->GetUnit(tracked.second); Banishable(held) && partycontrol::HasBanish(held))
                return nullptr;
    // Only the party's own attackers are inspected; the encounter's summons are
    // never found with a whole-map object scan.
    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next()) {
        Player* member = ref->getSource();
        if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
        for (Unit* enemy : member->getAttackers()) {
            if (!Banishable(enemy) || !enemy->IsInMap(bot) || !partypos::EngagedByParty(bot, enemy)) continue;
            // A live or pending banish already owns this dog; do not chain-cast.
            if (partycontrol::HasBanish(enemy) || partycontrol::PendingLongControl(bot, bot, enemy)) continue;
            float const distance = bot->GetDistance(enemy);
            if (distance > 35.0f || !bot->IsWithinLOSInMap(enemy,true)) continue;
            if (!best || distance < bestDistance) { best = enemy; bestDistance = distance; }
        }
    }
    return best;
}

} // ai::maulgarcontrol

namespace ai::maulgarmovement
{
    bool Blindeye(Unit const* target)
    { return target && target->GetMapId() == 565 && target->GetEntry() == 18836; }
    bool CurseDuty(Player* bot, Unit* target)
    { return Blindeye(target) && encountergroup::Active(bot); }
    Unit* ShieldBurstTarget(Player* bot)
    {
        Unit* target = encountergroup::Focus(bot);
        return Blindeye(target) && target->HasAura(33147) ? target : nullptr;
    }
    bool PrioritizeFullHealth(Player* bot, Unit* target)
    {
        return bot && bot->GetMapId() == 565 && target && target->getClass() == CLASS_MAGE
            && encountergroup::Active(bot);
    }
    namespace
    {
        struct PositionState
        {
            uint32 maulgarFrontSpline = 0, maulgarFrontAt = 0;
            ObjectGuid maulgarWhirlBoss;
            G3D::Vector3 maulgarWhirlHome;
            uint32 maulgarWhirlSpline = 0, maulgarWhirlAt = 0;
            bool maulgarWhirlTank = false;
            uint32 maulgarHealerSpline = 0, maulgarHealerAt = 0, maulgarHealerLogAt = 0;
        };
        encounterstate::Store<PositionState>::Access PositionMemory(Player* bot)
        {
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), bot->GetGUIDLow()};
            return encounterstate::SharedStore<PositionState>().Get(key, WorldTimer::getMSTime());
        }
    }
    bool TickMagePosition(PlayerbotAI* ai, ai::encounterposition::Result& result)
    {
        Player* bot=ai->GetBot();
        if(bot->GetMapId()!=565 || !encountergroup::Active(bot))return false;
        auto m = PositionMemory(bot);
        Creature* boss=maulgarmovement::Boss(bot,18832);
        Player* mage=encountergroup::FullHealthPatient(bot);
        if(boss && bot->getClass()==CLASS_MAGE && encountergroup::Owner(bot,boss)==bot)mage=bot;
        if(!boss || !mage)return false;
        result.ownsPosition=result.allowsSupport=true;
        auto const hazards=maulgarmovement::Hazards(bot);
        float const minimum=maulgarmovement::Radius(bot,33061);
        float const healRange=std::max(1.0f,ai::dpsfsm::HealingTargetRange(bot)-3.0f);
        auto usable=[&](G3D::Vector3 const& point)
        {
            for(auto const& zone:hazards)if(hazard::HazardBlocks(bot,zone,point.x,point.y,point.z))return false;
            float const distance=std::hypot(point.x-boss->GetPositionX(),point.y-boss->GetPositionY());
            if(distance<minimum || (mage==bot && distance>28.0f))return false;
            Unit* patient=mage==bot?static_cast<Unit*>(boss):static_cast<Unit*>(mage);
            if(mage!=bot && (point-G3D::Vector3(mage->GetPositionX(),mage->GetPositionY(),mage->GetPositionZ())).length()>healRange)return false;
            return bot->GetMap()->IsInLineOfSight(point.x,point.y,point.z+bot->GetCollisionHeight(),
                patient->GetPositionX(),patient->GetPositionY(),patient->GetPositionZ()+patient->GetCollisionHeight(),true);
        };
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        bool const ownPath=m->maulgarFrontSpline && m->maulgarFrontSpline==bot->movespline->GetId()
            && !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone);
        auto const end=bot->movespline->FinalDestination();
        if(ownPath && usable(end) && maulgarmovement::Safe(bot,hazards,maulgarmovement::Remaining(bot)))
        {result.consumesTick=true;return true;}
        G3D::Vector3 const current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if(usable(current))
        {
            motion.HoldBotPosition(MovementOwner::TrackedCone);
            m->maulgarFrontSpline=0;
            return true;
        }
        result.consumesTick=true;
        if(!ai->CanMove() || !motion.CanChangeMovement())return true;
        uint32 const now=WorldTimer::getMSTime();
        if(m->maulgarFrontAt && WorldTimer::getMSTimeDiff(m->maulgarFrontAt,now)<500)return true;
        m->maulgarFrontAt=now?now:1;
        float bestCost=std::numeric_limits<float>::max(); Movement::PointsArray best;
        float const bearing=std::atan2(mage->GetPositionY()-boss->GetPositionY(),mage->GetPositionX()-boss->GetPositionX());
        for(float radius:{minimum+3.0f,minimum+6.0f,28.0f})
            for(unsigned i=0;i<16;++i)
            {
                float const angle=bearing+float(i)*2.0f*M_PI_F/16.0f;
                G3D::Vector3 point(boss->GetPositionX()+radius*std::cos(angle),boss->GetPositionY()+radius*std::sin(angle),boss->GetPositionZ());
                if((point-current).length()>=bestCost || !partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z) || !usable(point))continue;
                PathFinder finder(bot,true);
                if(!finder.calculate(current,point,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())continue;
                float cost=0.0f; auto const& path=finder.getPath();
                for(size_t j=1;j<path.size();++j)cost+=(path[j]-path[j-1]).length();
                if(cost<bestCost){bestCost=cost;best=path;}
            }
        if(best.empty())
        {motion.HoldBotPosition(MovementOwner::TrackedCone);maulgarmovement::TraceRoute(bot,"mage-band-no-route");return true;}
        bot->InterruptNonMeleeSpells(false);
        ai::botmove::MovePathTo(bot, best);
        m->maulgarFrontSpline=bot->movespline->GetId();
        maulgarmovement::TraceRoute(bot,mage==bot?"mage-band":"mage-healer-band");
        return true;
    }
    bool TickTankHealerPosition(PlayerbotAI* ai, ai::encounterposition::Result& result)
    {
        Player* bot=ai->GetBot();
        if(bot->GetMapId()!=565 || !PlayerbotAI::IsHeal(bot) || !encountergroup::Active(bot))return false;
        auto m = PositionMemory(bot);
        Creature* boss=maulgarmovement::Boss(bot,18831);
        if(!boss || !boss->IsInCombat())return false;
        Player* maulgarTank=encountergroup::Owner(bot,boss);
        auto prep=maulgarmovement::FindPreparation(bot);
        std::vector<Player*> patients;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            if(Player* member=ref->getSource();member && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && encountergroup::IsAssignedTank(bot,member)
                && encountergroup::AllowsHealing(bot,member))
            {
                if(prep && prep->solved)
                {
                    auto const own=prep->plan.membership.find(bot->GetGUIDLow());
                    auto const other=prep->plan.membership.find(member->GetGUIDLow());
                    if(own==prep->plan.membership.end() || other==prep->plan.membership.end()
                        || own->second!=other->second)continue;
                }
                patients.push_back(member);
            }
        if(patients.empty())return false;
        Player* tank=encountergroup::FullHealthPatient(bot);
        if(!tank)tank=patients.front();
        result.ownsPosition=result.allowsSupport=true;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        auto const hazards=maulgarmovement::Hazards(bot);
        G3D::Vector3 const here(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        G3D::Vector3 const patient(tank->GetPositionX(),tank->GetPositionY(),tank->GetPositionZ());
        G3D::Vector3 anchor=patient;
        if(tank==maulgarTank && boss->HasAura(33238) && !tank->movespline->Finalized()
            && tank->GetMotionMaster()->OwnsBotMovement(MovementOwner::TrackedCone))
            anchor=tank->movespline->FinalDestination();
        float const range=std::max(1.0f,dpsfsm::HealingTargetRange(bot)-3.0f);
        float const working=range;
        G3D::Vector3 raidAnchor=here;
        if(prep && prep->solved && prep->target==boss->GetObjectGuid())raidAnchor=prep->raidAnchor;
        std::vector<Unit*> threats;
        for(Unit* enemy:partypos::ScanHostiles(bot,60.0f))
            if(meleeescape::ThreatensHealer(bot,enemy) && !fleerules::Ignored(bot,enemy))threats.push_back(enemy);
        auto usable=[&](G3D::Vector3 const& point,float limit)
        {
            if((point-anchor).length()>limit || !meleeescape::ClearAt(bot,threats,point))return false;
            if(maulgarTank && (point-G3D::Vector3(maulgarTank->GetPositionX(),
                maulgarTank->GetPositionY(),maulgarTank->GetPositionZ())).length()<20.0f)return false;
            if(tank==maulgarTank && (point-anchor).length()<20.0f)return false;
            for(auto const& zone:hazards)if(hazard::HazardBlocks(bot,zone,point.x,point.y,point.z))return false;
            if(std::hypot(point.x-boss->GetPositionX(),point.y-boss->GetPositionY())
                <maulgarmovement::Radius(bot,33239)+3.0f)return false;
            for(Player* target:patients)
            {
                G3D::Vector3 const at(target->GetPositionX(),target->GetPositionY(),target->GetPositionZ());
                if((point-at).length()>range || !bot->GetMap()->IsInLineOfSight(
                    point.x,point.y,point.z+bot->GetCollisionHeight(),at.x,at.y,at.z+target->GetCollisionHeight(),true))return false;
            }
            return true;
        };
        // Finish the selected safe route; becoming barely clear of melee is
        // not arrival at the raid-side healing point.
        if(m->maulgarHealerSpline && m->maulgarHealerSpline==bot->movespline->GetId()
            && !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone)
            && usable(bot->movespline->FinalDestination(),working))
        {
            auto const remaining=maulgarmovement::Remaining(bot);
            if(maulgarmovement::Safe(bot,hazards,remaining) && meleeescape::RouteClear(bot,threats,remaining))
            {result.consumesTick=true;return true;}
        }
        if(usable(here,working))
        {
            motion.HoldBotPosition(MovementOwner::TrackedCone);
            m->maulgarHealerSpline=0;
            return true;
        }
        // Finish an in-range heal before an ordinary coverage adjustment.
        if(dpsfsm::OwnsCurrentHealCast(bot) && usable(here,range))return true;
        if(!ai->CanMove() || !motion.CanChangeMovement())return true;
        uint32 const now=WorldTimer::getMSTime();
        motion.HoldBotPosition(MovementOwner::TrackedCone);
        if(m->maulgarHealerAt && WorldTimer::getMSTimeDiff(m->maulgarHealerAt,now)<500)return true;
        m->maulgarHealerAt=now?now:1;
        Movement::PointsArray best;float bestCost=std::numeric_limits<float>::max();
        float const bearing=std::atan2(here.y-anchor.y,here.x-anchor.x);
        for(float radius:{20.0f,24.0f,28.0f,working})
            for(unsigned i=0;i<32;++i)
            {
                float const angle=bearing+float(i)*2*M_PI_F/32;
                G3D::Vector3 point=anchor+G3D::Vector3(radius*std::cos(angle),radius*std::sin(angle),0);
                if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z)
                    || !usable(point,working))continue;
                Movement::PointsArray path;
                if(!maulgarmovement::PreparationRoute(bot,point,hazards,path)
                    || !meleeescape::RouteClear(bot,threats,path))continue;
                float cost=(point-raidAnchor).squaredLength()+0.01f*maulgaropening::PathLength(path);
                if(cost<bestCost){best=std::move(path);bestCost=cost;}
            }
        if(!m->maulgarHealerLogAt || WorldTimer::getMSTimeDiff(m->maulgarHealerLogAt,now)>=1000)
        {
            m->maulgarHealerLogAt=now?now:1;
            G3D::Vector3 const goal=best.empty()?here:best.back();
            sLog.outString("[MAULGAR-HEALER] bot=%u tank=%u phase=%s distance=%.3f range=%.3f path=%.3f goal=%.3f,%.3f,%.3f",
                bot->GetGUIDLow(),tank->GetGUIDLow(),best.empty()?"no-safe-route":"follow",
                (here-patient).length(),range,best.empty()?0.0f:maulgaropening::PathLength(best),goal.x,goal.y,goal.z);
        }
        if(best.empty())return true;
        bot->InterruptNonMeleeSpells(false);
        ai::botmove::MovePathTo(bot, best);
        if(!bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone))
        {m->maulgarHealerSpline=bot->movespline->GetId();result.consumesTick=true;}
        return true;
    }
    bool TickWhirlwind(PlayerbotAI* ai, std::function<void()> const& survival)
    {
        Player* bot=ai->GetBot();
        if (bot->GetMapId() != 565) return false;
        auto m = PositionMemory(bot);
        Creature* boss=maulgarmovement::Boss(bot,18831);
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,MovementOwner::TrackedCone);
        auto clear=[&]()
        {
            if(m->maulgarWhirlSpline==bot->movespline->GetId())
                motion.StopOwnedBotMovement(MovementOwner::TrackedCone);
            m->maulgarWhirlBoss.Clear();m->maulgarWhirlSpline=m->maulgarWhirlAt=0;
            m->maulgarWhirlTank=false;
        };
        if(bot->GetMapId()!=565 || !encountergroup::Active(bot))
        {if(m->maulgarWhirlBoss)clear();return false;}
        if(!boss || !boss->IsInCombat() || !partypos::EngagedByParty(bot,boss))
        {if(m->maulgarWhirlBoss)clear();return false;}
        bool const spinning=boss->HasAura(33238);
        bool const assigned=encountergroup::Owner(bot,boss)==bot;
        bool const tank=assigned || boss->GetVictim()==bot;
        float const radius=maulgarmovement::Radius(bot,33239);
        G3D::Vector3 const here(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        G3D::Vector3 const center(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
        float const distance=std::hypot(here.x-center.x,here.y-center.y);
        bool const needsUrgentTick=tank || !PlayerbotAI::IsHeal(bot) || distance<radius;
        if(m->maulgarWhirlBoss && m->maulgarWhirlBoss!=boss->GetObjectGuid())clear();
        // Hold the wall-side receiver while the hunters deliver the boss.
        // After a knockback or whirlwind, return to that same admitted point.
        if (assigned && !bot->isRealPlayer())
        {
            Point home(0,0,0);
            bool known=false;
            {
                auto prep=FindPreparation(bot);
                if (prep && prep->solved && prep->target==boss->GetObjectGuid())
                {
                    auto goal=prep->goals.find(bot->GetGUIDLow());
                    if (goal!=prep->goals.end()) { home=goal->second; known=true; }
                }
            }
            if (known && !spinning)
            {
                if (m->maulgarWhirlBoss) clear();
                if (partypos::ReachedPoint2d(bot,home.x,home.y,1.0f))
                {
                    botmove::Hold(bot,MovementOwner::TrackedCone);
                    if (!bot->HasCharmer() && !bot->IsNonMeleeSpellCasted(false) && !bot->HasInArc(boss,0.2f))
                        botmove::Face(bot,boss);
                    return false; // keep the tank rotation and ranged pickup available
                }
                if (!bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone)
                    && (bot->movespline->FinalDestination()-home).length()<=1.0f) return true;
                if (ai->CanMove() && motion.CanChangeMovement() && !ai->IsJumping()
                    && !bot->IsNonMeleeSpellCasted(false) && movementplanning::Frame::Allowed()
                    && encounterposition::MoveToPoint(bot,{home.x,home.y,home.z,0},{},boss,1.0f,true))
                    return true;
                botmove::Reserve(bot,MovementOwner::TrackedCone);
                return false;
            }
        }
        if(!spinning && (!m->maulgarWhirlBoss || !m->maulgarWhirlTank || !tank))
        {if(m->maulgarWhirlBoss)clear();return false;}
        if(spinning && !tank && distance>=radius+3.0f)
        {if(m->maulgarWhirlBoss)clear();return false;}
        if(!m->maulgarWhirlBoss)
        {
            m->maulgarWhirlBoss=boss->GetObjectGuid();m->maulgarWhirlHome=here;m->maulgarWhirlTank=tank;
            sLog.outString("[MAULGAR-WHIRL] bot=%u phase=start tank=%u distance=%.3f radius=%.3f home=%.3f,%.3f,%.3f",
                bot->GetGUIDLow(),uint32(tank),distance,radius,here.x,here.y,here.z);
        }
        // Urgent movement consumes the ordinary rotation tick, but native
        // instant protection and emergency healing must still get a chance.
        survival();
        auto const hazards=maulgarmovement::Hazards(bot);
        std::vector<Player*> healers;
        std::vector<maulgarmovement::Hazard> raid;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            if(Player* member=ref->getSource();member && member!=bot && member->IsAlive()
                && member->IsInWorld() && member->IsInMap(bot) && member->GetPlayerbotAI() && !member->isRealPlayer())
            {
                if(PlayerbotAI::IsHeal(member) && encountergroup::AllowsHealing(member,bot))healers.push_back(member);
                if(tank)raid.push_back(maulgarmovement::SpellHazard(member,hazard::HazardKind::GroundAoe,0,
                    std::max(maulgarmovement::Radius(member,33239),maulgarmovement::Radius(member,39144))+2.0f));
            }
        auto covered=[&](G3D::Vector3 const& point)
        {
            if(!tank)return true;
            for(Player* healer:healers)
            {
                float const range=std::max(1.0f,dpsfsm::HealingTargetRange(healer)-3.0f);
                G3D::Vector3 const from(healer->GetPositionX(),healer->GetPositionY(),healer->GetPositionZ());
                if((point-from).length()<=range && bot->GetMap()->IsInLineOfSight(
                    from.x,from.y,from.z+healer->GetCollisionHeight(),point.x,point.y,point.z+bot->GetCollisionHeight(),true))return true;
            }
            return false;
        };
        struct {uint32 terrain=0,endpoint=0,nav=0,hazard=0,raid=0,coverage=0,pursuit=0;} rejected;
        auto routeSafe=[&](Movement::PointsArray const& path)
        {
            if(path.empty())return false;
            if(!maulgarmovement::Safe(bot,hazards,path)){++rejected.hazard;return false;}
            if(!maulgarmovement::Safe(bot,raid,path)){++rejected.raid;return false;}
            if(!covered(path.back())){++rejected.coverage;return false;}
            if(tank)
            {
                // Validate where the chasing Boss would travel as well as the
                // tank's route; its slowed pursuit must not sweep the raid.
                PathFinder pursuit(boss,true);
                if(!pursuit.calculate(center,path.back(),false) || !pursuit.IsPathExecutable()
                    || !pursuit.IsPathComplete() || !maulgarmovement::Safe(bot,hazards,pursuit.getPath())
                    || !maulgarmovement::Safe(bot,raid,pursuit.getPath())){++rejected.pursuit;return false;}
            }
            return true;
        };
        if(!spinning && partypos::ReachedPoint2d(bot,m->maulgarWhirlHome.x,m->maulgarWhirlHome.y,1.0f))
        {
            sLog.outString("[MAULGAR-WHIRL] bot=%u phase=returned distance=%.3f",bot->GetGUIDLow(),distance);
            clear();return false;
        }
        bool const ownPath=m->maulgarWhirlSpline && m->maulgarWhirlSpline==bot->movespline->GetId()
            && !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone);
        if(ownPath && (spinning || (bot->movespline->FinalDestination()-m->maulgarWhirlHome).length()<=1.0f)
            && routeSafe(maulgarmovement::Remaining(bot)))return true;
        if(!ai->CanMove() || !motion.CanChangeMovement())return needsUrgentTick;
        motion.HoldBotPosition(MovementOwner::TrackedCone);
        // Stop only with enough distance to restart before the next damage tick.
        if(spinning && tank && distance>=radius+8.0f)return true;
        uint32 const now=WorldTimer::getMSTime();
        if(m->maulgarWhirlAt && WorldTimer::getMSTimeDiff(m->maulgarWhirlAt,now)<250)return needsUrgentTick;
        m->maulgarWhirlAt=now?now:1;
        Movement::PointsArray best;float bestCost=std::numeric_limits<float>::max();
        float const bearing=std::atan2(here.y-center.y,here.x-center.x);
        for(unsigned i=0;i<(spinning?16u:1u);++i)
        {
            float const angle=bearing+float(i)*2.0f*M_PI_F/16.0f;
            G3D::Vector3 point=spinning?center+G3D::Vector3((radius+10.0f)*std::cos(angle),
                (radius+10.0f)*std::sin(angle),0):m->maulgarWhirlHome;
            if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z)){++rejected.terrain;continue;}
            if(!covered(point)){++rejected.endpoint;continue;}
            PathFinder finder(bot,true);
            if(!finder.calculate(here,point,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())
            {++rejected.nav;continue;}
            auto const& path=finder.getPath();
            if(!routeSafe(path))continue;
            float cost=0;for(size_t j=1;j<path.size();++j)cost+=(path[j]-path[j-1]).length();
            if(cost<bestCost){best=path;bestCost=cost;}
        }
        sLog.outString("[MAULGAR-WHIRL] bot=%u phase=%s spinning=%u tank=%u distance=%.3f path=%.3f healers=%zu rejected=terrain:%u,endpoint:%u,nav:%u,hazard:%u,raid:%u,coverage:%u,pursuit:%u",
            bot->GetGUIDLow(),best.empty()?"no-safe-route":spinning?"retreat":"return",uint32(spinning),uint32(tank),
            distance,best.empty()?0.0f:bestCost,healers.size(),rejected.terrain,rejected.endpoint,rejected.nav,
            rejected.hazard,rejected.raid,rejected.coverage,rejected.pursuit);
        // A failed precautionary move outside the danger circle must not
        // suppress a healer's normal casts for the entire whirlwind.
        if(best.empty())return needsUrgentTick;
        bot->InterruptNonMeleeSpells(false);
        ai::botmove::MovePathTo(bot, best);
        if(!bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone))
            m->maulgarWhirlSpline=bot->movespline->GetId();
        return true;
    }
    bool TickFront(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (bot->GetMapId() != 565 || !encountergroup::Active(bot)) return false;
        auto m = PositionMemory(bot);
        Creature* boss = encountertactics::FindCreature(bot, 18831, 120.0f);
        if (!boss || encountergroup::Owner(bot, boss) == bot || boss->GetVictim() == bot) return false;
        SpellEntry const* smash = sServerFacade.LookupSpellInfo(39144);
        if (!smash) return false;
        float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(smash->EffectRadiusIndex[EFFECT_INDEX_0]))
            + bot->GetCombatReach() + 2.0f;
        float const facing = boss->GetOrientation();
        auto unsafe = [&](float x, float y)
        {
            float const dx = x - boss->GetPositionX(), dy = y - boss->GetPositionY();
            return dx * dx + dy * dy < radius * radius
                && dx * cosf(facing) + dy * sinf(facing) > 0.0f;
        };
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::TrackedCone);
        if (!bot->movespline->Finalized())
        {
            auto remaining=maulgarmovement::Remaining(bot);
            auto const hazards=maulgarmovement::Hazards(bot);
            if (!maulgarmovement::Safe(bot,hazards,remaining)
                && !unsafe(bot->GetPositionX(),bot->GetPositionY()) && motion.CanChangeMovement())
            {
                motion.HoldBotPosition(MovementOwner::TrackedCone);
                ai::botmove::MovePathTo(bot, remaining);
                m->maulgarFrontSpline=bot->movespline->GetId();
                maulgarmovement::TraceRoute(bot,"recheck-remaining-route");
                return true;
            }
        }
        bool const ownPath = m->maulgarFrontSpline && m->maulgarFrontSpline == bot->movespline->GetId()
            && !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::TrackedCone);
        auto const end = bot->movespline->FinalDestination();
        if (ownPath && !unsafe(end.x, end.y)) return true;
        if (!unsafe(bot->GetPositionX(), bot->GetPositionY()))
        {
            if (ownPath) motion.StopOwnedBotMovement(MovementOwner::TrackedCone);
            m->maulgarFrontSpline = 0;
            return false;
        }
        if (!ai->CanMove() || !motion.CanChangeMovement()) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (m->maulgarFrontAt && WorldTimer::getMSTimeDiff(m->maulgarFrontAt, now) < 500) return true;
        m->maulgarFrontAt = now ? now : 1;
        Movement::PointsArray best;
        float bestCost = std::numeric_limits<float>::max();
        for (float side : {-1.0f, 1.0f})
            for (float offset : {0.0f, 0.4f})
            {
                float const angle = facing + side * (M_PI_F * 0.5f + 0.25f + offset);
                float const distance = std::min(radius, std::max(5.0f, std::hypot(
                    bot->GetPositionX() - boss->GetPositionX(), bot->GetPositionY() - boss->GetPositionY())));
                spread::Point goal{boss->GetPositionX() + distance * cosf(angle),
                    boss->GetPositionY() + distance * sinf(angle), bot->GetPositionZ()};
                if (!partypos::TerrainOK(bot->GetMap(), goal.z, goal.x, goal.y, goal.z)) continue;
                Movement::PointsArray path; float cost = 0.0f;
                if (!spread::Route(bot, goal, path, cost, 0.5f) || path.size() < 2
                    || unsafe(path.back().x, path.back().y)) continue;
                if (partypos::SafeFromHazards(bot, path.back().x, path.back().y) && cost < bestCost)
                { best = std::move(path); bestCost = cost; }
            }
        sLog.outError("[MAULGAR-FRONT] bot=%u boss=%u phase=%s path=%.1f",
            bot->GetGUIDLow(), boss->GetGUIDLow(), best.empty() ? "no-route" : "escape", best.empty() ? 0.0f : bestCost);
        if (best.empty()) return true;
        bot->InterruptNonMeleeSpells(false);
        ai::botmove::MovePathTo(bot, best);
        m->maulgarFrontSpline = bot->movespline->GetId();
        return motion.OwnsBotMovement(MovementOwner::TrackedCone);
    }
}

namespace ai::maulgarmovement {
    bool ShieldAction(PlayerbotAI* ai, ShieldRequest& request, ShieldSpell const& spell, ShieldReady const& ready, ShieldAura const& remains)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsAlive() || !bot->IsInWorld() || bot->getClass() != CLASS_MAGE || bot->GetMapId() != 565
            || !bot->HasSpell(30449) || !encountergroup::Active(bot)) return false;
        Unit* target = encountergroup::Focus(bot);
        if (!target || target->GetEntry() != 18832
            || encountergroup::Owner(bot, target) != bot) return false;
        for (auto const& application : bot->GetSpellAuraHolderMap())
            if (application.first == 33054 && !application.second->IsDeleted()
                && application.second->GetAuraDuration() > 5000) return false;
        if (bot->HasGCD(nullptr) || ai->SkillIssuedThisTick()) return false;
        char const* name = "spellsteal";
        uint32 id = 30449;
        Unit* recipient = target;
        if (!target->HasAura(33054))
        {
            // Native shields bridge the gap before Krosh reapplies his stealable
            // shield. Talent shields must be learned; never fabricate an aura.
            name = nullptr;
            for (char const* defense : {"fire ward", "ice barrier", "mana shield"})
            {
                uint32 const candidate = spell(defense);
                SpellEntry const* entry = candidate ? sServerFacade.LookupSpellInfo(candidate) : nullptr;
                if (!entry || !bot->HasSpell(candidate) || !ready(candidate)
                    || remains(defense) > 0) continue;
                bool protectsFire = false;
                float manaPerDamage = 0.0f;
                int32 absorb = 0;
                for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    if ((entry->EffectApplyAuraName[i] == SPELL_AURA_SCHOOL_ABSORB
                            || entry->EffectApplyAuraName[i] == SPELL_AURA_MANA_SHIELD)
                        && (entry->EffectMiscValue[i] & SPELL_SCHOOL_MASK_FIRE))
                    {
                        protectsFire = true;
                        if (entry->EffectApplyAuraName[i] == SPELL_AURA_MANA_SHIELD)
                        {
                            manaPerDamage = entry->EffectMultipleValue[i];
                            absorb = bot->CalculateSpellEffectValue(bot, entry, SpellEffectIndex(i));
                        }
                    }
                if (!protectsFire) continue;
                if (manaPerDamage > 0.0f)
                {
                    SpellEntry const* steal = sServerFacade.LookupSpellInfo(30449);
                    uint32 const reserve = Spell::CalculatePowerCost(entry, bot)
                        + Spell::CalculatePowerCost(steal, bot) + uint32(std::max(0, absorb) * manaPerDamage);
                    if (bot->GetPower(POWER_MANA) < reserve) continue;
                }
                name = defense; id = candidate; recipient = bot; break;
            }
            if (!name) return false;
        }
        // Renew the actual stolen shield before another damage cast. Do not
        // cancel utility casts or cancel damage while Spellsteal is out of range.
        if (recipient == target && (bot->GetDistance(target) > 30.0f || !bot->IsWithinLOSInMap(target))) return false;
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* cast = bot->GetCurrentSpell(type))
            {
                bool damage = false;
                for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    damage |= IsSpellEffectDamage(*cast->m_spellInfo, SpellEffectIndex(i));
                if (!damage) return false;
                bot->InterruptSpell(type, false);
            }
        request = {name, recipient, target, id};
        return true;
    }
}

namespace ai::maulgarmovement {
    void NoteShield(Player* bot, ShieldRequest const& request)
    {
        sLog.outString("[MAULGAR-SHIELD] instance=%u raid=%u mage=%u target=%u spell=%u phase=%s",
            bot->GetInstanceId(), bot->GetGroup()->GetId(), bot->GetGUIDLow(), request.target->GetGUIDLow(), request.spell,
            request.recipient == bot ? "bridge" : "steal");
    }
}

namespace ai::maulgarmovement
{
    bool TryShieldBurst(PlayerbotAI* ai, bossburst::Actions const& actions)
    {
        Player* bot = ai->GetBot();
        if (PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot)
            || ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        Unit* target = maulgarmovement::ShieldBurstTarget(bot);
        if (!target
            || AttackAction::WaitingForTankThreat(ai, bot, target)) return false;
        for (std::string const& name : actions())
            if (ai->DoSpecificAction(name, Event("blindeye shield"), true))
            {
                sLog.outError("[MAULGAR-BLINDEYE] bot=%u phase=break-shield action=%s",
                    bot->GetGUIDLow(), name.c_str());
                return true;
            }
        return false;
    }
}

namespace ai::maulgarmovement
{
    void NoteHealRejected(Player* bot, Unit* target, uint32 spell, uint32 result)
    {
        if (bot->GetMapId() != 565 || !encountergroup::IsAssignedTank(bot, target)) return;
        static thread_local std::map<uint32, uint32> last;
        uint32 const now = WorldTimer::getMSTime();
        uint32& previous = last[bot->GetGUIDLow()];
        if (previous && WorldTimer::getMSTimeDiff(previous, now) < 1000) return;
        previous = now ? now : 1;
        sLog.outString("[MAULGAR-HEAL-REJECT] bot=%u patient=%u spell=%u gate=admission result=%u hp=%.2f distance=%.3f moving=%u",
            bot->GetGUIDLow(), target->GetGUIDLow(), spell, result, target->GetHealthPercent(),
            bot->GetDistance(target), uint32(!bot->movespline->Finalized()));
    }
}

namespace ai::encountercombat::council
{
    bool Shield(PlayerbotAI* ai, ResolveSpell const& resolve, SpellReady const& ready,
        AuraTime const& aura, CastShield const& cast)
    {
        maulgarmovement::ShieldRequest request;
        if (!maulgarmovement::ShieldAction(ai, request, resolve, ready, aura)
            || !cast(request.target, request.name, request.recipient, request.spell)) return false;
        maulgarmovement::NoteShield(ai->GetBot(), request);
        return true;
    }

    void TryOpening(Player* bot, Unit* target, std::function<bool()> const& prepare)
    {
        if (!maulgaropening::Current(bot) && bot->IsAlive() && target->IsAlive()
            && target->IsInWorld() && target->IsInMap(bot) && prepare())
            maulgaropening::Start(bot);
    }

    bool UrgentPosition(PlayerbotAI* ai, encounterposition::Result& result,
        std::function<void()> const& survival)
    {
        if (!maulgarmovement::TickWhirlwind(ai, survival))
        {
            if (RolePosition(ai, result)) return true;
            if (!maulgarmovement::TickFront(ai)) return false;
        }
        result.ownsPosition = result.consumesTick = true;
        return true;
    }

    bool Reserved(Player* bot, SpellEntry const* spell, Unit* target)
    {
        return maulgaropening::Reserved(bot, bot, spell, target);
    }

    bool CurseDuty(Player* bot, Unit* target)
    {
        return maulgarmovement::CurseDuty(bot, target);
    }

    bool TraceCurse(Unit const* target)
    {
        return maulgarmovement::Blindeye(target);
    }

    void NoteHealRejected(Player* bot, Unit* target, unsigned spell, unsigned result)
    {
        maulgarmovement::NoteHealRejected(bot, target, spell, result);
    }

    bool PrioritizeFullHealth(Player* bot, Unit* target)
    {
        return maulgarmovement::PrioritizeFullHealth(bot, target);
    }

    bool TimedOpening(Unit* target)
    {
        return maulgarmovement::PreparationTarget(target);
    }

    bool Prepare(Player* bot, Unit* target)
    {
        return maulgarmovement::Prepare(bot, target);
    }

    bool OwnsRedirect(Player* bot)
    {
        return maulgarmovement::Preparing(bot) || maulgaropening::Current(bot);
    }

    Unit* BanishTarget(Player* bot)
    {
        return maulgarcontrol::FelStalkerToBanish(bot);
    }

    bool TickPreparation(PlayerbotAI* ai, bool& consumed)
    {
        return maulgarmovement::TickPreparation(ai, consumed);
    }

    bool RolePosition(PlayerbotAI* ai, encounterposition::Result& result)
    {
        return maulgarmovement::TickTankHealerPosition(ai, result) || maulgarmovement::TickMagePosition(ai, result);
    }
}
