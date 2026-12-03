#pragma once
#include "playerbot/EncounterGroupPlan.h"
#include <array>

namespace ai::encountergroup
{
    enum ReadyAbility : unsigned { ReadyMisdirection=1, ReadySpellsteal=2 };
    struct ReadyMember
    {
        spread::GroupMember member;
        bool human=false;
        unsigned subgroup=0,abilities=0;
        std::array<int,3> talents{};
        std::string specialization;

        bool SameIdentity(ReadyMember const& other) const
        {
            // Stances and forms can change after ready check without changing the
            // agreed duty. Respecialization, membership and subgroup edits cannot.
            return member.guid==other.member.guid && member.classId==other.member.classId
                && human==other.human && subgroup==other.subgroup && talents==other.talents
                && abilities==other.abilities && (human || specialization==other.specialization);
        }
    };
    inline bool SameReadyRoster(std::vector<ReadyMember> const& a,std::vector<ReadyMember> const& b)
    {
        if(a.size()!=b.size())return false;
        for(std::size_t i=0;i<a.size();++i)if(!a[i].SameIdentity(b[i]))return false;
        return true;
    }
    struct ReadyDuties
    {
        Plan plan;
        std::map<unsigned,unsigned> misdirection; // hunter -> physical tank
        std::array<unsigned,3> gruulTanks{}; // main, Hurtful Strike, reserve
        std::map<unsigned,unsigned> gruulHealers; // healer -> primary patient; zero = raid
        bool automatic=true;
        std::string error;
    };
    inline ReadyDuties BuildTenReadyDuties(spread::EncounterGroupSpec spec,std::vector<ReadyMember> roster)
    {
        ReadyDuties out;
        if(roster.size()!=10){out.error="十人团职责需要全团共10人。";return out;}
        std::set<unsigned> identities;
        for(auto const& m:roster)
            if(!m.member.guid || !spread::IsPlayerClassId(m.member.classId)
                || !identities.insert(m.member.guid).second)
            {out.error="团员身份无效或重复。";return out;}
        std::sort(roster.begin(),roster.end(),[](auto const& a,auto const& b) {
            return a.human!=b.human?!a.human:a.member.guid<b.member.guid;
        });
        std::stable_sort(roster.begin(),roster.end(),[](auto const& a,auto const& b) {
            return a.member.tank>b.member.tank;
        });
        std::vector<spread::GroupMember> members;
        spread::GroupAssignment assignment;
        assignment.membersPerGroup.resize(1);
        std::map<unsigned,unsigned> classes;
        spec.healers=0;
        bool tank=false;
        for(auto const& m:roster)
        {
            tank=tank||m.member.tank;
            members.push_back(m.member);assignment.membersPerGroup[0].push_back(m.member.guid);
            ++classes[m.member.classId];spec.healers+=m.member.healer;
        }
        if(!tank || !spec.healers){out.error="缺少本次Boss的坦克或治疗。";return out;}
        spec.composition.assign(classes.begin(),classes.end());
        out.plan=BuildAssigned({spec},members,assignment);
        if(!out.plan.valid)out.error="无法生成完整的十人团职责。";
        return out;
    }
    inline ReadyDuties BuildGruulReadyDuties(std::vector<ReadyMember> roster)
    {
        ReadyDuties out;
        if(roster.size()!=25){out.error="格鲁尔职责需要25名参战团员。";return out;}
        std::set<unsigned> ids;
        for(auto const& m:roster)
            if(!m.member.guid || !spread::IsPlayerClassId(m.member.classId) || !ids.insert(m.member.guid).second)
            {out.error="团员身份无效或重复。";return out;}
        std::sort(roster.begin(),roster.end(),[](auto const& a,auto const& b){
            return a.human!=b.human?!a.human:a.member.guid<b.member.guid;
        });
        std::set<unsigned> used;
        for(unsigned slot=0;slot<3;++slot)
        {
            ReadyMember const* selected=nullptr;
            for(auto const& m:roster)if(m.member.tank && !m.member.healer
                && (m.member.classId==1 || m.member.classId==2 || m.member.classId==11) && !used.count(m.member.guid))
            {
                if(!selected)selected=&m;
                // Prefer bots first, then the planned warrior/bear/paladin.
                unsigned preferred=slot==0?1u:slot==1?11u:2u;
                if(m.human==selected->human && m.member.classId==preferred){selected=&m;break;}
                if(m.human!=selected->human)break;
            }
            if(selected){out.gruulTanks[slot]=selected->member.guid;used.insert(selected->member.guid);}
        }
        if(!out.gruulTanks[1]){out.error="格鲁尔至少需要两名坦克。";return out;}
        unsigned healers=0,hunters=0;
        spread::EncounterGroupSpec spec;spec.map=565;spec.encounterEntry=19044;spec.name="gruul";spec.targets={19044};
        spread::GroupAssignment assignment;assignment.membersPerGroup.resize(1);
        std::vector<spread::GroupMember> members;std::map<unsigned,unsigned> classes;
        for(auto const& m:roster)
        {
            members.push_back(m.member);assignment.membersPerGroup[0].push_back(m.member.guid);++classes[m.member.classId];
            if(m.member.healer)
            {
                unsigned patient=healers<2?out.gruulTanks[0]:healers<4?out.gruulTanks[1]:0;
                out.gruulHealers[m.member.guid]=patient;++healers;
            }
            if(m.member.classId==3 && (m.abilities&ReadyMisdirection))
                out.misdirection[m.member.guid]=out.gruulTanks[(hunters++)%2];
        }
        if(healers<4){out.error="格鲁尔双坦至少需要四名治疗分担主责。";return out;}
        spec.healers=healers;spec.composition.assign(classes.begin(),classes.end());
        out.plan=BuildAssigned({spec},members,assignment);
        out.plan.owners[19044]=out.gruulTanks[0];
        for(unsigned tank:out.gruulTanks)if(tank)out.plan.coOwners[19044].insert(tank);
        if(!out.plan.valid)out.error="无法生成完整的格鲁尔职责。";
        return out;
    }
    inline ReadyDuties BuildReadyDuties(std::vector<spread::EncounterGroupSpec> specs,
        std::vector<ReadyMember> roster)
    {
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
                if(specs[g].map==565 && specs[g].encounterEntry==18831
                    && std::find(specs[g].targets.begin(),specs[g].targets.end(),target)!=specs[g].targets.end())return g;
            return unsigned(specs.size());
        };
        unsigned const main=groupOf(18831),mage=groupOf(18832),kiggler=groupOf(18835),raid=groupOf(18836);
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
        auto const* bear=take(raid,[](auto const& m){return m.member.tank && m.member.classId==11;});
        if(!bear)return fail("缺少负责盲眼的熊坦。");
        auto tank=[](auto const& m){return m.member.tank && !m.member.healer;};
        if(!take(main,tank) || !take(raid,tank))return fail("缺少莫加尔或奥尔姆的坦克。");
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
        for(unsigned g=0;g<specs.size();++g)
            for(unsigned i=0;i<specs[g].healers;++i)
                if(!take(g,[](auto const& m){return m.member.healer;}))return fail("缺少各坦克组所需的治疗。");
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
