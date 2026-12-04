#pragma once
#include "playerbot/EncounterGroups.h"
#include <set>

namespace ai::encountergroup
{
    // Frozen for one pull. Death changes target progress, never membership.
    struct Plan
    {
        std::vector<spread::EncounterGroupSpec> specs;
        spread::GroupAssignment assignment;
        std::map<unsigned,unsigned> membership; // player guid -> spec vector index
        std::set<unsigned> healers;
        std::map<uint32,unsigned> owners;        // entry -> designated tank/ranged tank
        std::map<uint32,std::set<unsigned>> coOwners; // both Kiggler ranged tanks build threat
        std::set<uint32> dead;
        bool valid=false;
    };

    inline Plan BuildAssigned(std::vector<spread::EncounterGroupSpec> const& specs,
        std::vector<spread::GroupMember> const& roster,spread::GroupAssignment const& assignment)
    {
        Plan plan;plan.specs=specs;
        plan.assignment=assignment;
        if(specs.empty() || !assignment.complete || !assignment.unassigned.empty()
            || assignment.membersPerGroup.size()!=specs.size())return plan;
        for(unsigned g=0;g<specs.size();++g)
        {
            std::vector<unsigned> tanks,damage;
            for(unsigned guid:plan.assignment.membersPerGroup[g])
            {
                auto member=std::find_if(roster.begin(),roster.end(),[=](auto const& m){return m.guid==guid;});
                if(member==roster.end() || !plan.membership.emplace(guid,g).second)return plan;
                if(member->healer)plan.healers.insert(guid);
                else { damage.push_back(guid);if(member->tank)tanks.push_back(guid); }
            }
            if(damage.empty())return plan;
            // A group without a conventional tank uses its first composed DPS.
            // For multi-tank groups, each tank holds a different target immediately;
            // the damage dealers still follow the group's kill order.
            if(tanks.empty())tanks.push_back(damage.front());
            auto const blindeye=std::find(specs[g].targets.begin(),specs[g].targets.end(),18836u);
            if(blindeye!=specs[g].targets.end())
            {
                auto const bear=std::find_if(tanks.begin(),tanks.end(),[&](unsigned guid) {
                    auto const member=std::find_if(roster.begin(),roster.end(),[=](auto const& m){return m.guid==guid;});
                    return member!=roster.end() && member->tank && member->classId==11; // druid tank
                });
                if(bear==tanks.end())return plan;
                std::iter_swap(tanks.begin()+std::distance(specs[g].targets.begin(),blindeye)%tanks.size(),bear);
            }
            for(unsigned i=0;i<specs[g].targets.size();++i)
                if(!plan.owners.emplace(specs[g].targets[i],tanks[i%tanks.size()]).second)return plan;
            if(std::find(specs[g].targets.begin(),specs[g].targets.end(),18835u)!=specs[g].targets.end())
            {
                for(unsigned guid:damage)
                {
                    auto const member=std::find_if(roster.begin(),roster.end(),[=](auto const& m){return m.guid==guid;});
                    if(member->classId==9)plan.coOwners[18835].insert(guid);
                }
                if(plan.coOwners[18835].size()!=2)return plan;
                plan.owners[18835]=*plan.coOwners[18835].begin();
            }
        }
        plan.valid=plan.membership.size()==roster.size();
        return plan;
    }

    inline Plan Build(std::vector<spread::EncounterGroupSpec> const& specs,
        std::vector<spread::GroupMember> const& roster)
    { return BuildAssigned(specs,roster,spread::AssignByComposition(specs,roster)); }

    inline uint32 FirstAlive(Plan const& plan,unsigned group)
    {
        for(uint32 entry:plan.specs[group].targets)if(!plan.dead.count(entry))return entry;
        return 0;
    }
    inline uint32 FocusEntry(Plan const& plan,unsigned guid)
    {
        // [2026-12-04] 格鲁尔是单 boss 遭遇：所有职责的 focus 都是 19044。
        // 放在 focus 层而不是 AllowsTarget 的特判，DPS/治疗/坦克统一。
        if(!plan.specs.empty() && plan.specs.front().encounterEntry==19044) return 19044;
        auto const found=plan.membership.find(guid);
        if(!plan.valid || found==plan.membership.end())return 0;
        // Owners retain their own live target even when it is second in kill order.
        for(uint32 entry:plan.specs[found->second].targets)
            if(!plan.dead.count(entry) && plan.owners.at(entry)==guid)return entry;
        if(uint32 entry=FirstAlive(plan,found->second))return entry;
        // Released groups assist the last configured group first, preserving each
        // group's target order, then work back toward the encounter leader.
        for(auto it=plan.specs.rbegin();it!=plan.specs.rend();++it)
            for(uint32 entry:it->targets)if(!plan.dead.count(entry))return entry;
        return 0;
    }
    inline bool AllowsHealing(Plan const& plan,unsigned healer,unsigned patient)
    {
        auto const h=plan.membership.find(healer),p=plan.membership.find(patient);
        if(!plan.valid || h==plan.membership.end())return true;
        if(p==plan.membership.end())return false;
        return !FirstAlive(plan,h->second) || h->second==p->second;
    }
}
