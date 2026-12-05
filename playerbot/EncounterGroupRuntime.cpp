#include "playerbot/playerbot.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterPullCountdown.h"
#include "playerbot/EncounterGroupPlan.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/GruulStrategy.h"
#include "playerbot/JanalaiTactics.h"
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/AiFactory.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "Chat/Chat.h"
#include <iomanip>
#include <sstream>
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Combat/ThreatManager.h"
#include "Util/Timer.h"
#include <tuple>

namespace ai::encountergroup
{
    namespace
    {
        using Key=std::tuple<uint32,uint32,uint32>; // map, instance, raid
        struct Runtime
        {
            Plan plan;
            std::map<uint32,ObjectGuid> actors;
            ObjectGuid leader;
            uint32 checked=0;
            std::string rejected;
        };
        std::mutex mutex;
        std::map<Key,Runtime> states;
        struct ReadyState
        {
            ReadyDuties duties;
            std::vector<ReadyMember> roster;
            std::map<uint32,ObjectGuid> actors;
            std::uint64_t generation=0;
            uint32 checked=0;
            bool started=false,stale=false,notified=false;
            bool ten=false,gruul=false;
        };
        std::map<Key,ReadyState> readyStates;
        std::uint64_t readyGeneration=0;

        Key Scope(Player* bot) { return {bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId()}; }
        bool Eligible(Player* bot)
        {
            return bot && bot->IsInWorld() && bot->GetMap() && bot->GetGroup()
                && !bot->IsBeingTeleported();
        }
        bool Human(Player* player)
        { return !player->GetPlayerbotAI() || player->GetPlayerbotAI()->IsRealPlayer(); }
        spread::GroupMember DescribeGroupMember(Player* player)
        {
            bool const human=Human(player);
            unsigned const roles=human?unsigned(AiFactory::GetPlayerRoles(player)):0u;
            return {player->GetGUIDLow(),player->getClass(),
                human?bool(roles&BOT_ROLE_HEALER):PlayerbotAI::IsHeal(player),
                human?bool(roles&BOT_ROLE_TANK):PlayerbotAI::IsTank(player)};
        }
        ReadyMember DescribeReadyMember(Player* player)
        {
            ReadyMember out;
            out.human=Human(player);
            out.member=DescribeGroupMember(player);
            out.subgroup=player->GetGroup()->GetMemberGroup(player->GetObjectGuid());
            auto const tabs=AiFactory::GetPlayerSpecTabs(player);
            for(unsigned i=0;i<3;++i)out.talents[i]=tabs.at(i);
            if(player->HasSpell(34477))out.abilities|=ReadyMisdirection;
            if(player->HasSpell(30449))out.abilities|=ReadySpellsteal;
            auto spec=out.human?playerbot::PlayerSpecialization(player):playerbot::GearSpecialization(player);
            if(spec)out.specialization=spec->key;
            return out;
        }
        std::vector<ReadyMember> ReadyRoster(Player* scope)
        {
            std::vector<ReadyMember> result;
            for(auto const& slot:scope->GetGroup()->GetMemberSlots())
            {
                Player* player=scope->GetMap()->GetPlayer(slot.guid);
                if(!Eligible(player) || player->GetGroup()!=scope->GetGroup() || !player->GetSession()
                    || !player->IsInMap(scope))return {};
                if(!player->IsGameMaster())result.push_back(DescribeReadyMember(player));
            }
            std::sort(result.begin(),result.end(),[](auto const& a,auto const& b){return a.member.guid<b.member.guid;});
            return result;
        }
        void RaidSay(Player* scope,std::string const& text)
        {
            Player* speaker=scope;
            for(GroupReference* ref=scope->GetGroup()->GetFirstMember();ref;ref=ref->next())
                if(Player* p=ref->getSource();Eligible(p) && p->IsInMap(scope) && !Human(p)
                    && (speaker==scope || p->GetGUIDLow()<speaker->GetGUIDLow()))speaker=p;
            WorldPacket packet;
            ChatHandler::BuildChatPacket(packet,CHAT_MSG_RAID,text.c_str(),LANG_UNIVERSAL,CHAT_TAG_NONE,
                speaker->GetObjectGuid(),speaker->GetName());
            scope->GetGroup()->BroadcastPacket(packet,true);
        }
        std::string MemberName(Player* scope,unsigned guid)
        {
            Player* p=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            return p?std::string(p->GetName())+(Human(p)?"（真人）":"（bot）"):std::to_string(guid);
        }
        std::string ActorName(Player* scope,std::map<uint32,ObjectGuid> const& actors,uint32 entry)
        {
            auto const it=actors.find(entry);
            Creature* actor=it==actors.end()?nullptr:scope->GetMap()->GetCreature(it->second);
            return actor?actor->GetName():std::to_string(entry);
        }
        void PublishReady(Player* scope,ReadyState const& state)
        {
            auto const& plan=state.duties.plan;
            std::string const encounter=(state.ten || state.gruul)?ActorName(scope,state.actors,plan.specs.front().encounterEntry):"莫加尔议会";
            RaidSay(scope,"就位确认："+encounter+"职责已锁定，第"+std::to_string(state.generation)
                +"版。真人和bot共"+std::to_string(plan.membership.size())+"人；换人、切天赋或调整小队后请重新就位确认。");
            if(state.gruul)
            {
                for(unsigned sector=0;sector<5;++sector)
                {
                    std::string line="站位战斗小队"+std::to_string(sector+1)+"（中心角"
                        +std::to_string(18+72*sector)+"度）：";
                    for(auto const& seat:state.duties.gruulFormationSector)
                        if(seat.second==sector)line+=MemberName(scope,seat.first)+" ";
                    RaidSay(scope,line);
                }
                unsigned occupied=0;for(unsigned guid:state.duties.gruulInnerSlots)occupied+=guid!=0;
                RaidSay(scope,"近战圈五个槽位，本团占用"+std::to_string(occupied)
                    +"个；远程按各自有效输出距离分配中外层。全团完整规划后再跑位，规划预留到位误差，实际至少8码；落石优先按通用规则逃离。");
                char const* names[]={"主坦","痛苦打击副坦","后备坦"};
                for(unsigned i=0;i<3;++i)if(state.duties.gruulTanks[i])
                    RaidSay(scope,MemberName(scope,state.duties.gruulTanks[i])+"："+names[i]+"，取消拯救祝福。");
                for(auto const& heal:state.duties.gruulHealers)
                    RaidSay(scope,MemberName(scope,heal.first)+"：治疗，"+(heal.second?"主刷"+MemberName(scope,heal.second)+"并支援另一坦，双坦尽量满血。":"团刷与机动，优先救急。"));
                for(auto const& md:state.duties.misdirection)
                    RaidSay(scope,MemberName(scope,md.first)+"：误导给"+MemberName(scope,md.second)+"，就位后开格鲁尔并耗尽误导。");
                RaidSay(scope,"输出格鲁尔：近战圈内仇恨低于痛苦打击坦，圈外低于主坦。平时8码尽量分散、同小队相邻、保持治疗覆盖；击飞后只按生存分散，坦克安全回中。碎裂结算后恢复岗位。");
                return;
            }
            std::set<unsigned> tanks;
            for(auto const& owner:plan.owners)
            {
                auto const shared=plan.coOwners.find(owner.first);
                auto holders=shared==plan.coOwners.end()?std::set<unsigned>{owner.second}:shared->second;
                for(unsigned guid:holders)
                {tanks.insert(guid);RaidSay(scope,MemberName(scope,guid)+"：坦克，负责"+ActorName(scope,state.actors,owner.first)+"。");}
            }
            for(auto const& m:state.roster)
                if(m.member.tank && tanks.insert(m.member.guid).second)
                    RaidSay(scope,MemberName(scope,m.member.guid)+"：副坦，按Boss机制接怪并协助主坦。");
            for(unsigned healer:plan.healers)
            {
                std::set<unsigned> patients;
                if(state.ten)patients=tanks;
                for(uint32 entry:plan.specs[plan.membership.at(healer)].targets)
                {
                    patients.insert(plan.owners.at(entry));
                    auto const co=plan.coOwners.find(entry);
                    if(co!=plan.coOwners.end())patients.insert(co->second.begin(),co->second.end());
                }
                std::string line=MemberName(scope,healer)+"：治疗，主刷";
                for(unsigned patient:patients)line+=MemberName(scope,patient)+" ";
                auto const mage=plan.owners.find(18832);
                if(mage!=plan.owners.end() && patients.count(mage->second))line+="，法师坦时刻满血";
                RaidSay(scope,line+"。");
            }
            for(auto const& md:state.duties.misdirection)
                RaidSay(scope,MemberName(scope,md.first)+"：误导给"+MemberName(scope,md.second)
                    +"，等法师施法成功后开指定目标并耗尽误导。");
            for(unsigned g=0;g<plan.specs.size();++g)
            {
                std::string const prefix="输出：";
                std::string line=prefix;
                std::string targets;
                for(uint32 entry:plan.specs[g].targets)targets+=(targets.empty()?"":"→")+ActorName(scope,state.actors,entry);
                for(unsigned guid:plan.assignment.membersPerGroup[g])
                {
                    if(plan.healers.count(guid) || tanks.count(guid))continue;
                    std::string const name=MemberName(scope,guid)+" ";
                    if(line.size()+name.size()+targets.size()>220 && line!=prefix)
                    {RaidSay(scope,line+"；目标顺序："+targets+"。");line=prefix;}
                    line+=name;
                }
                if(line!=prefix)RaidSay(scope,line+"；目标顺序："+targets+"。");
            }
            if(!state.ten)RaidSay(scope,"坦克取消拯救祝福；近战及猎人宠物禁攻法师和萨满Boss；盲眼先破盾再打断群疗，术士保持语言诅咒。");
            if(!state.duties.automatic)
                RaidSay(scope,"本次有真人承担起手施法：请按分工手动开怪，bot沿用锁定职责协作；不自动操控真人。");
        }
        void RefreshReady(Player* scope,ReadyState& state)
        {
            if(!state.duties.plan.valid || state.stale)return;
            uint32 const now=WorldTimer::getMSTime();
            if(!state.started && (!state.checked || WorldTimer::getMSTimeDiff(state.checked,now)>=250))
            {
                state.checked=now?now:1;
                state.stale=!SameReadyRoster(state.roster,ReadyRoster(scope));
                for(auto const& actor:state.actors)
                    if(Creature* p=scope->GetMap()->GetCreature(actor.second);!p || !p->IsAlive())state.stale=true;
            }
            if(state.ten || state.gruul)
            {
                auto const leader=state.actors.find(state.duties.plan.specs.front().encounterEntry);
                Creature* boss=leader==state.actors.end()?nullptr:scope->GetMap()->GetCreature(leader->second);
                if(boss && partypos::EngagedByParty(scope,boss))state.started=true;
                else if(boss && state.started)state.stale=true;
            }
        }
        Runtime const* Current(Player* bot)
        {
            if(!Eligible(bot))return nullptr;
            auto const it=states.find(Scope(bot));
            if(it==states.end() || !it->second.plan.valid || !it->second.plan.membership.count(bot->GetGUIDLow()))return nullptr;
            return &it->second;
        }
        // Called under the ready-state mutex. Gruul shares a boss between two
        // threat-building tanks, without inheriting the council runtime/groups.
        ReadyState const* GruulReady(Player* bot,Unit* target=nullptr)
        {
            if(!Eligible(bot) || bot->GetMapId()!=565)return nullptr;
            auto it=readyStates.find(Scope(bot));
            if(it==readyStates.end() || !it->second.gruul || it->second.stale
                || !it->second.duties.plan.valid || !it->second.duties.plan.membership.count(bot->GetGUIDLow()))return nullptr;
            auto actor=it->second.actors.find(19044);
            if(actor==it->second.actors.end() || (target && (!target->IsInMap(bot) || target->GetObjectGuid()!=actor->second)))return nullptr;
            return &it->second;
        }
        Player* ResolveOwner(Player* bot,Runtime const& state,uint32 entry)
        {
            auto const shared=state.plan.coOwners.find(entry);
            if(shared!=state.plan.coOwners.end())
            {
                // Prefer the current free holder; polymorph never changes duties.
                auto const actorGuid=state.actors.find(entry);
                Creature* actor=actorGuid==state.actors.end()?nullptr:bot->GetMap()->GetCreature(actorGuid->second);
                Player* first=nullptr;
                for(unsigned guid:shared->second)
                    if(Player* member=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                        Eligible(member) && member->IsAlive() && member->IsInMap(bot)
                        && member->GetGroup()==bot->GetGroup()
                        && !member->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
                    {
                        if(actor && actor->GetVictim()==member)return member;
                        if(!first)first=member;
                    }
                return first;
            }
            auto const found=state.plan.owners.find(entry);
            if(found==state.plan.owners.end())return nullptr;
            Player* owner=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,found->second));
            return owner && owner->IsAlive() && Eligible(owner) && owner->IsInMap(bot)
                && owner->GetGroup()==bot->GetGroup()?owner:nullptr;
        }
    }

    void OnReadyCheck(Player* requester)
    {
        if(!Eligible(requester) || !Human(requester) || !requester->GetGroup()->IsRaidGroup())return;
        Group* group=requester->GetGroup();
        bool const ten=requester->GetMapId()!=565 && group->GetMembersCount()==10;
        if(!group->IsLeader(requester->GetObjectGuid()) && !group->IsAssistant(requester->GetObjectGuid()))return;
        for(GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
            if(Player* p=ref->getSource();p && p->IsInCombat())
            {RaidSay(requester,"战斗中保持本次职责，就位确认不重新分工。");return;}
        // The role-dependent loadout reads ReadyPlan, so refresh only after the
        // new duties are stored and the ready-state mutex has been released.
        auto refreshGear=[&]()
        {
            for(GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
                if(Player* member=ref->getSource();Eligible(member) && member->IsInMap(requester) && !Human(member))
                {
                    std::string error;
                    playerbot::UpdateFixedBotGear(member,error);
                    if(!error.empty())RaidSay(requester,MemberName(requester,member->GetGUIDLow())+"换装未完成："+error);
                }
        };
        if(!ten && requester->GetMapId()!=565){refreshGear();return;}
        (void)spread::Profiles();
        ReadyState next;
        next.ten=ten;
        next.roster=ReadyRoster(requester);
        auto const specs=ten?std::vector<spread::EncounterGroupSpec>{}:spread::EncounterGroups(565,18831);
        Creature* selected=requester->GetMap()->GetCreature(requester->GetSelectionGuid());
        next.gruul=requester->GetMapId()==565 && selected && selected->GetEntry()==19044;
        if(ten)
        {
            partypos::EnsureRegisteredBosses();
            auto isBoss=[&](Unit* target) {return target && target->IsAlive() && target->IsInMap(requester)
                && partypos::IsBossLike(target);};
            if(!isBoss(selected))selected=nullptr;
            // Reuse an explicit pending pull target before considering a unique
            // nearby boss. Ordinary combat auto-detection remains unchanged.
            bool ambiguousPending=false;
            if(!selected)
            {
                Creature* pending=nullptr;
                for(GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
                    if(Player* p=ref->getSource();p && p->GetPlayerbotAI())
                        if(auto* pull=PullStrategy::Get(p->GetPlayerbotAI());pull && pull->IsPullPendingToStart()
                            && isBoss(pull->GetTarget()) && pull->GetTarget()->GetTypeId()==TYPEID_UNIT)
                        {
                            auto* target=static_cast<Creature*>(pull->GetTarget());
                            if(pending && pending!=target)ambiguousPending=true;
                            else pending=target;
                        }
                if(!ambiguousPending)selected=pending;
            }
            if(!selected && !ambiguousPending)
            {
                Creature* unique=nullptr;bool ambiguous=false;
                auto& objects=requester->GetMap()->GetObjectsStore();
                for(auto it=objects.begin<Creature>();it!=objects.end<Creature>();++it)
                    if(Creature* p=it->second;isBoss(p) && requester->IsWithinDistInMap(p,80.0f))
                    {if(unique)ambiguous=true;else unique=p;}
                if(!ambiguous)selected=unique;
            }
        }
        std::set<uint32> entries{18831};
        for(auto const& spec:specs)entries.insert(spec.targets.begin(),spec.targets.end());
        if(ten || next.gruul){entries.clear();if(selected)entries.insert(selected->GetEntry());}
        if(!selected || !selected->IsAlive() || !entries.count(selected->GetEntry()))
            next.duties.error=ten?"无法唯一识别当前Boss，请选中Boss后再次发起就位确认。"
                :"请选择莫加尔、助手或格鲁尔，再次发起就位确认以锁定职责。";
        else if(next.roster.size()!=std::size_t(group->GetMembersCount()-std::count_if(group->GetMemberSlots().begin(),group->GetMemberSlots().end(),[&](auto const& slot){Player* p=requester->GetMap()->GetPlayer(slot.guid);return p && p->IsGameMaster();})))
            next.duties.error="全体团员须在线并位于同一副本，才能锁定Boss职责。";
        else
        {
            for(auto const& m:next.roster)
                if(Player* p=requester->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,m.member.guid));!p || !p->IsAlive())
                    next.duties.error="全体团员须存活，才能锁定Boss职责。";
            if(next.duties.error.empty())
            {
                if(ten)
                {
                    spread::EncounterGroupSpec spec;
                    spec.map=requester->GetMapId();spec.encounterEntry=selected->GetEntry();
                    spec.name="raid";spec.targets={selected->GetEntry()};
                    next.duties=BuildTenReadyDuties(spec,next.roster);
                }
                else if(next.gruul)next.duties=BuildGruulReadyDuties(next.roster);
                else next.duties=BuildReadyDuties(specs,next.roster);
            }
            auto& objects=requester->GetMap()->GetObjectsStore();
            for(auto it=objects.begin<Creature>();it!=objects.end<Creature>();++it)
                if(Creature* actor=it->second;actor && actor->IsInWorld() && actor->IsAlive()
                    && !actor->IsInCombat() && actor->IsInMap(requester) && entries.count(actor->GetEntry())
                    && (!(ten || next.gruul) || actor==selected))
                    next.actors.emplace(actor->GetEntry(),actor->GetObjectGuid());
            if(next.actors.size()!=entries.size())
            {next.duties.plan.valid=false;next.duties.error="Boss或助手不齐，不能锁定本次职责。";}
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            next.generation=++readyGeneration;
            readyStates[Scope(requester)]=next;
            states.erase(Scope(requester));
        }
        // The next preparation must use the newly advertised tank and role set.
        // Never acquire the spread lock while holding the ready-state lock.
        spread::ResetPlan(requester);
        refreshGear();
        if(!next.duties.error.empty())RaidSay(requester,"职责未锁定："+next.duties.error);
        else
        {
            if(next.gruul)gruul::Bind(requester,selected,next.duties,next.roster,next.generation);
            PublishReady(requester,next);
        }
    }

    bool ReadyPlan(Player* scope,Plan& plan,std::map<unsigned,unsigned>* misdirection,
        bool* automatic,std::uint64_t* generation,bool notify)
    {
        if(!Eligible(scope))return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto const found=readyStates.find(Scope(scope));
        if(found==readyStates.end() && !notify)return false;
        ReadyState& state=readyStates[Scope(scope)];
        RefreshReady(scope,state);
        if(!state.duties.plan.valid || state.stale)
        {
            if(notify && !state.notified)
            {
                state.notified=true;
                RaidSay(scope,state.stale?"阵容或Boss已变化，旧职责已失效；请重新发起就位确认。"
                    :"请由团长选中当前Boss，发起就位确认以锁定并发布职责。");
            }
            return false;
        }
        plan=state.duties.plan;
        if(misdirection)*misdirection=state.duties.misdirection;
        if(automatic)*automatic=state.duties.automatic;
        if(generation)*generation=state.generation;
        return true;
    }

    bool ReadyRole(Player* member,Unit* boss,bool& tank,bool& healer,int& talentTab)
    {
        if(!Eligible(member) || !boss || !boss->IsInMap(member))return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto const found=readyStates.find(Scope(member));
        if(found==readyStates.end() || !(found->second.ten || found->second.gruul))return false;
        ReadyState& state=found->second;
        auto const actor=state.actors.find(boss->GetEntry());
        if(actor==state.actors.end() || actor->second!=boss->GetObjectGuid())return false;
        RefreshReady(member,state);
        if(state.stale || !state.duties.plan.valid)return false;
        for(auto const& m:state.roster)if(m.member.guid==member->GetGUIDLow())
        {
            tank=m.member.tank;healer=m.member.healer;
            talentTab=int(std::distance(m.talents.begin(),std::max_element(m.talents.begin(),m.talents.end())));
            return true;
        }
        return false;
    }
    bool ReadyPullAllowed(Player* scope,Unit* boss)
    {
        if(!Eligible(scope) || !boss)return true;
        if(scope->GetMapId()==565 && boss->GetEntry()==19044)
        {
            Plan plan;return ReadyPlan(scope,plan,nullptr,nullptr,nullptr,true) && plan.owners.count(19044)
                && gruul::FormationReady(scope);
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto const it=readyStates.find(Scope(scope));
            if(it==readyStates.end() || !it->second.ten)return true;
            auto const actor=it->second.actors.find(boss->GetEntry());
            if(it->second.duties.plan.valid && (actor==it->second.actors.end()
                || actor->second!=boss->GetObjectGuid()))return true;
        }
        Plan plan;
        return ReadyPlan(scope,plan,nullptr,nullptr,nullptr,true);
    }
    bool ReadyForCheck(Player* member)
    {
        if(!Eligible(member))return true;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(readyStates.find(Scope(member))==readyStates.end())return true;
        }
        Plan plan;
        return ReadyPlan(member,plan);
    }
    void AnnouncePreparationPoint(Player* scope,Player* member,float x,float y,float z)
    {
        if(!Eligible(scope) || !member || !Human(member))return;
        std::ostringstream line;
        line<<MemberName(scope,member->GetGUIDLow())<<"：请手动预站位到副本坐标 "
            <<std::fixed<<std::setprecision(1)<<x<<", "<<y<<", "<<z<<"；到位后由团长继续开怪。";
        RaidSay(scope,line.str());
    }

    void AnnounceCountdown(Player* scope,unsigned seconds)
    {
        if(!Eligible(scope) || !scope->GetGroup())return;
        RaidSay(scope,"开怪倒数："+std::to_string(seconds)+" 秒");
    }

    void Update(Player* bot)
    {
        if(!Eligible(bot))return;
        // No spread profile is needed: its cache loader also reads group specs.
        (void)spread::Profiles();
        auto const configured=spread::EncounterGroupSnapshot();
        bool configuredMap=false;
        for(auto const& item:configured)if(item.first.first==bot->GetMapId())configuredMap=true;
        Plan ready;
        bool const hasReady=bot->GetMapId()==565 && ReadyPlan(bot,ready);
        std::lock_guard<std::mutex> lock(mutex);
        Key const key=Scope(bot);
        if(!configuredMap){states.erase(key);return;}
        uint32 const now=WorldTimer::getMSTime();
        Runtime& state=states[key];
        if(state.checked && WorldTimer::getMSTimeDiff(state.checked,now)<250)return;
        state.checked=now?now:1;

        std::vector<spread::GroupMember> roster;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* member=ref->getSource();
            if(Eligible(member) && member->IsInMap(bot))
                roster.push_back(DescribeGroupMember(member));
        }
        std::sort(roster.begin(),roster.end(),[](auto const& a,auto const& b){return a.guid<b.guid;});

        // Only an encounter actually fighting this raid can acquire the plan.
        std::vector<spread::EncounterGroupSpec> specs;
        std::map<uint32,ObjectGuid> actors;
        ObjectGuid leader;
        for(auto const& item:configured)
        {
            if(item.first.first!=bot->GetMapId())continue;
            std::set<uint32> entries{item.first.second};
            for(auto const& spec:item.second)entries.insert(spec.targets.begin(),spec.targets.end());
            std::map<uint32,ObjectGuid> candidates;
            bool engaged=false;
            auto& objects=bot->GetMap()->GetObjectsStore();
            for(auto it=objects.begin<Creature>();it!=objects.end<Creature>();++it)
            {
                Creature* actor=it->second;
                if(!actor || !actor->IsInWorld() || !actor->IsInMap(bot) || !entries.count(actor->GetEntry()))continue;
                candidates[actor->GetEntry()]=actor->GetObjectGuid();
                if(!actor->IsAlive() || !actor->IsInCombat() || actor->GetCombatManager().IsInEvadeMode())continue;
                for(auto const& member:roster)
                    if(Player* player=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,member.guid)))
                        if(actor->GetVictim()==player || actor->getThreatManager().getThreat(player)>0)engaged=true;
            }
            if(!engaged)continue;
            specs=item.second;actors=std::move(candidates);leader=actors[item.first.second];break;
        }
        if(specs.empty())
        {
            // A temporarily unloaded live actor cannot prove an evade/reset.
            // Retain the frozen duties until the native units can be observed.
            if(state.plan.valid)
                for(auto const& actor:state.actors)
                    if(!state.plan.dead.count(actor.first) && !bot->GetMap()->GetCreature(actor.second))return;
            if(state.plan.valid)
            {
                sLog.outString("[ENCOUNTER-GROUP-END] map=%u instance=%u raid=%u",bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId());
                auto locked=readyStates.find(key);
                if(locked!=readyStates.end() && locked->second.started)locked->second.stale=true;
            }
            state=Runtime{};state.checked=now?now:1;return;
        }
        if(!state.plan.valid)
        {
            Plan next=bot->GetMapId()==565?(hasReady?ready:Plan{}):Build(specs,roster);
            bool allActors=bool(leader);
            for(auto const& spec:specs)for(uint32 entry:spec.targets)allActors=allActors && actors.count(entry);
            if(!next.valid || !allActors)
            {
                std::string reason=next.valid?"missing-actor":"composition-or-healers";
                if(reason!=state.rejected)
                    sLog.outError("[ENCOUNTER-GROUP-REJECT] map=%u instance=%u raid=%u bots=%u reason=%s",
                        bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId(),unsigned(roster.size()),reason.c_str());
                state.rejected=reason;return;
            }
            state.plan=std::move(next);state.actors=actors;state.leader=leader;state.rejected.clear();
            if(bot->GetMapId()==565)
            {readyStates[key].started=true;specs=state.plan.specs;}
            for(unsigned g=0;g<specs.size();++g)
            {
                std::string members;
                for(unsigned guid:state.plan.assignment.membersPerGroup[g])members+=(members.empty()?"":",")+std::to_string(guid);
                sLog.outString("[ENCOUNTER-GROUP-ACTIVE] map=%u instance=%u raid=%u encounter=%u group=%u name=%s members=%s healers=%u mode=combat",
                    bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId(),specs[g].encounterEntry,specs[g].index,specs[g].name.c_str(),members.c_str(),specs[g].healers);
            }
        }
        // Replaced spawns cannot inherit a pull. Missing actors are never deaths.
        if(leader && leader!=state.leader)
        {if(bot->GetMapId()==565)readyStates[key].stale=true;state=Runtime{};return;}
        for(auto const& actor:state.actors)
            if(Creature* unit=bot->GetMap()->GetCreature(actor.second))
                if(!unit->IsAlive() && state.plan.dead.insert(actor.first).second)
                    sLog.outString("[ENCOUNTER-GROUP-TARGET-DEAD] raid=%u entry=%u",bot->GetGroup()->GetId(),actor.first);
    }

    bool Active(Player* bot)
    {
        std::lock_guard<std::mutex> lock(mutex);return Current(bot)!=nullptr;
    }
    Unit* Focus(Player* bot)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if(ReadyState const* ready=GruulReady(bot))
        {
            Creature* boss=bot->GetMap()->GetCreature(ready->actors.at(19044));
            return boss && boss->IsAlive() && boss->IsInCombat()?boss:nullptr;
        }
        Runtime const* state=Current(bot);if(!state)return nullptr;
        uint32 const entry=FocusEntry(state->plan,bot->GetGUIDLow());
        auto const found=state->actors.find(entry);if(found==state->actors.end())return nullptr;
        Creature* target=bot->GetMap()->GetCreature(found->second);
        return target && target->IsInWorld() && target->IsAlive() && target->IsInMap(bot)
            && target->IsInCombat() && !target->GetCombatManager().IsInEvadeMode()?target:nullptr;
    }
    bool AllowsTarget(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);
        Runtime const* state=Current(bot);if(!state || !target || target->GetTypeId()!=TYPEID_UNIT)return true;
        uint32 const entry=FocusEntry(state->plan,bot->GetGUIDLow());
        auto const found=state->actors.find(entry);
        return found!=state->actors.end() && found->second==target->GetObjectGuid() && target->IsInMap(bot);
    }
    bool HasAssignedOwner(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target && GruulReady(bot,target))return true;
        return state && target && target->IsInMap(bot) && state->actors.count(target->GetEntry())
            && state->actors.at(target->GetEntry())==target->GetObjectGuid() && state->plan.owners.count(target->GetEntry());
    }
    Player* Owner(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target)if(ReadyState const* ready=GruulReady(bot,target))
        {
            auto const& tanks=ready->duties.plan.coOwners.at(19044);
            if(tanks.count(bot->GetGUIDLow()))return bot;
            return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,ready->duties.gruulTanks[0]));
        }
        if(!state || !target || !target->IsInMap(bot))return nullptr;
        auto const found=state->actors.find(target->GetEntry());
        return found!=state->actors.end() && found->second==target->GetObjectGuid()?ResolveOwner(bot,*state,target->GetEntry()):nullptr;
    }
    bool IsOwner(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target)if(ReadyState const* ready=GruulReady(bot,target))
            return ready->duties.plan.coOwners.at(19044).count(bot->GetGUIDLow());
        if(!state || !target || !target->IsInMap(bot))return false;
        auto const actor=state->actors.find(target->GetEntry());
        if(actor==state->actors.end() || actor->second!=target->GetObjectGuid())return false;
        auto const shared=state->plan.coOwners.find(target->GetEntry());
        if(shared!=state->plan.coOwners.end())return shared->second.count(bot->GetGUIDLow());
        auto const owner=state->plan.owners.find(target->GetEntry());
        return owner!=state->plan.owners.end() && owner->second==bot->GetGUIDLow();
    }
    bool AllowsHealing(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(!state || !target)return true;
        Player const* patient=target->GetControllingPlayer();
        return patient && patient->IsInMap(bot) && ai::encountergroup::AllowsHealing(state->plan,bot->GetGUIDLow(),patient->GetGUIDLow());
    }
    bool IsAssignedTank(Player* bot,Unit* patient)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(patient && patient->GetTypeId()==TYPEID_PLAYER && patient->IsInMap(bot))
            if(ReadyState const* ready=GruulReady(bot))return ready->duties.plan.coOwners.at(19044).count(patient->GetGUIDLow());
        if(!state || !patient || patient->GetTypeId()!=TYPEID_PLAYER)return false;
        for(auto const& owner:state->plan.owners)
            if(!state->plan.dead.count(owner.first) && owner.second==patient->GetGUIDLow())return true;
        for(auto const& shared:state->plan.coOwners)
            if(!state->plan.dead.count(shared.first) && shared.second.count(patient->GetGUIDLow()))return true;
        return false;
    }
    Player* PlannedOwner(Player* bot, uint32 entry)
    {
        if (!Eligible(bot)) return nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (Runtime const* state = Current(bot)) return ResolveOwner(bot, *state, entry);
        }
        Plan plan;
        if(ReadyPlan(bot,plan))
        {
            auto const owner = plan.owners.find(entry);
            if(plan.valid && owner != plan.owners.end())
                return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, owner->second));
        }
        // The pull command runs before ActiveInstance/engaged runtimes exist.
        // Reuse the same main/adds assignment that the encounter uses in combat.
        if(bot->GetMapId()==568 && entry==NPC_JANALAI)return janalai::AssignTanks(bot).main;
        return nullptr;
    }

    bool PlannedTank(Player* bot, Player* patient)
    {
        if(!Eligible(bot) || !Eligible(patient) || bot->GetMapId()!=565
            || !patient->IsInMap(bot) || patient->GetGroup()!=bot->GetGroup())return false;
        Plan plan;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(Runtime const* state=Current(bot))plan=state->plan;
        }
        if(!plan.valid)
        {
            if(!ReadyPlan(bot,plan))return false;
        }
        if(!plan.valid)return false;
        for(auto const& owner:plan.owners)if(owner.second==patient->GetGUIDLow())return true;
        for(auto const& shared:plan.coOwners)if(shared.second.count(patient->GetGUIDLow()))return true;
        return false;
    }

    Player* FullHealthPatient(Player* bot)
    {
        if (!bot || bot->GetMapId() != 565) return nullptr;
        if(Player* tank=gruul::FullHealthPatient(bot))return tank;
        std::lock_guard<std::mutex> lock(mutex);
        Runtime const* state = Current(bot);
        if (!state || !state->plan.healers.count(bot->GetGUIDLow())
            || state->plan.dead.count(18832)) return nullptr;
        Player* mage = ResolveOwner(bot, *state, 18832);
        if (!mage || mage->getClass() != CLASS_MAGE
            || state->plan.membership.at(bot->GetGUIDLow()) != state->plan.membership.at(mage->GetGUIDLow())) return nullptr;
        return mage;
    }
}

namespace encounterpull
{
    namespace
    {
        struct Countdown { uint32 started=0,end=0,announced=10; };
        std::mutex countdownMutex;
        std::map<uint32,Countdown> countdowns; // groupId
        Countdown* Find(Player* scope)
        {
            if(!scope || !scope->GetGroup())return nullptr;
            auto it=countdowns.find(scope->GetGroup()->GetId());
            return it==countdowns.end()?nullptr:&it->second;
        }
    }
    void Begin(Player* scope,uint32 durationMs)
    {
        if(!scope || !scope->GetGroup())return;
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            auto& clock=countdowns[scope->GetGroup()->GetId()];
            clock.started=WorldTimer::getMSTime();
            clock.end=clock.started+durationMs;
            clock.announced=(durationMs+999)/1000;
        }
        ai::encountergroup::AnnounceCountdown(scope,(durationMs+999)/1000);
    }
    void Cancel(Player* scope)
    {
        if(!scope || !scope->GetGroup())return;
        std::lock_guard<std::mutex> lock(countdownMutex);
        countdowns.erase(scope->GetGroup()->GetId());
    }
    bool Active(Player* scope)
    {
        std::lock_guard<std::mutex> lock(countdownMutex);
        auto const clock=Find(scope);
        return clock && clock->end>WorldTimer::getMSTime();
    }
    uint32 EndsAt(Player* scope)
    {
        std::lock_guard<std::mutex> lock(countdownMutex);
        auto const clock=Find(scope);
        return clock?clock->end:0;
    }
    uint32 Remaining(Player* scope)
    {
        uint32 const now=WorldTimer::getMSTime();
        std::lock_guard<std::mutex> lock(countdownMutex);
        auto const clock=Find(scope);
        return clock && clock->end>now?clock->end-now:0;
    }
    void Tick(Player* scope)
    {
        uint32 const now=WorldTimer::getMSTime();
        uint32 remaining=0,previous=0;
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            auto const clock=Find(scope);
            if(!clock || !clock->end)return;
            remaining=now<clock->end?(clock->end-now+999)/1000:0;
            previous=clock->announced;
            if(remaining>=previous)return;
            clock->announced=remaining;
        }
        // Begin() announces the first number. Emit every crossed second in
        // order, including a delayed final tick, once for the whole group.
        while(previous>remaining)
            if(--previous)ai::encountergroup::AnnounceCountdown(scope,previous);
    }
}
