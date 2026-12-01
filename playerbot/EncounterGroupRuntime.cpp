#include "playerbot/playerbot.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterGroupPlan.h"
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/PlayerbotAI.h"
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

        Key Scope(Player* bot) { return {bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId()}; }
        bool Eligible(Player* bot)
        {
            return bot && bot->IsInWorld() && bot->GetMap() && bot->GetGroup()
                && bot->GetPlayerbotAI() && !bot->isRealPlayer() && !bot->IsBeingTeleported();
        }
        Runtime const* Current(Player* bot)
        {
            if(!Eligible(bot))return nullptr;
            auto const it=states.find(Scope(bot));
            if(it==states.end() || !it->second.plan.valid || !it->second.plan.membership.count(bot->GetGUIDLow()))return nullptr;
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

    void Update(Player* bot)
    {
        if(!Eligible(bot))return;
        // No spread profile is needed: its cache loader also reads group specs.
        (void)spread::Profiles();
        auto const configured=spread::EncounterGroupSnapshot();
        bool configuredMap=false;
        for(auto const& item:configured)if(item.first.first==bot->GetMapId())configuredMap=true;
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
                roster.push_back({member->GetGUIDLow(),member->getClass(),PlayerbotAI::IsHeal(member),PlayerbotAI::IsTank(member)});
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
            if(state.plan.valid)sLog.outString("[ENCOUNTER-GROUP-END] map=%u instance=%u raid=%u",bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId());
            state=Runtime{};state.checked=now?now:1;return;
        }
        if(!state.plan.valid)
        {
            Plan next=Build(specs,roster);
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
            for(unsigned g=0;g<specs.size();++g)
            {
                std::string members;
                for(unsigned guid:state.plan.assignment.membersPerGroup[g])members+=(members.empty()?"":",")+std::to_string(guid);
                sLog.outString("[ENCOUNTER-GROUP-ACTIVE] map=%u instance=%u raid=%u encounter=%u group=%u name=%s members=%s healers=%u mode=combat",
                    bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId(),specs[g].encounterEntry,specs[g].index,specs[g].name.c_str(),members.c_str(),specs[g].healers);
            }
        }
        // Replaced spawns cannot inherit a pull. Missing actors are never deaths.
        if(leader && leader!=state.leader){state=Runtime{};return;}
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
        return state && target && target->IsInMap(bot) && state->actors.count(target->GetEntry())
            && state->actors.at(target->GetEntry())==target->GetObjectGuid() && state->plan.owners.count(target->GetEntry());
    }
    Player* Owner(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(!state || !target || !target->IsInMap(bot))return nullptr;
        auto const found=state->actors.find(target->GetEntry());
        return found!=state->actors.end() && found->second==target->GetObjectGuid()?ResolveOwner(bot,*state,target->GetEntry()):nullptr;
    }
    bool IsOwner(Player* bot,Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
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
        if(!state || !patient || patient->GetTypeId()!=TYPEID_PLAYER)return false;
        for(auto const& owner:state->plan.owners)
            if(!state->plan.dead.count(owner.first) && owner.second==patient->GetGUIDLow())return true;
        for(auto const& shared:state->plan.coOwners)
            if(!state->plan.dead.count(shared.first) && shared.second.count(patient->GetGUIDLow()))return true;
        return false;
    }
    Player* PlannedOwner(Player* bot, uint32 entry)
    {
        if (!Eligible(bot) || bot->GetMapId() != 565) return nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (Runtime const* state = Current(bot)) return ResolveOwner(bot, *state, entry);
        }
        auto const specs = spread::EncounterGroups(565, 18831);
        std::vector<spread::GroupMember> roster;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); Eligible(member) && member->IsInMap(bot))
                roster.push_back({member->GetGUIDLow(), member->getClass(), PlayerbotAI::IsHeal(member), PlayerbotAI::IsTank(member)});
        Plan const plan = Build(specs, roster);
        auto const owner = plan.owners.find(entry);
        return plan.valid && owner != plan.owners.end()
            ? bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, owner->second)) : nullptr;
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
            std::vector<spread::GroupMember> roster;
            for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
                if(Player* member=ref->getSource();Eligible(member) && member->IsInMap(bot))
                    roster.push_back({member->GetGUIDLow(),member->getClass(),PlayerbotAI::IsHeal(member),PlayerbotAI::IsTank(member)});
            plan=Build(spread::EncounterGroups(565,18831),roster);
        }
        if(!plan.valid)return false;
        for(auto const& owner:plan.owners)if(owner.second==patient->GetGUIDLow())return true;
        for(auto const& shared:plan.coOwners)if(shared.second.count(patient->GetGUIDLow()))return true;
        return false;
    }

    Player* FullHealthPatient(Player* bot)
    {
        if (!bot || bot->GetMapId() != 565) return nullptr;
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
