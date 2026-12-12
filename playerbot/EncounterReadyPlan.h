#pragma once
#include "playerbot/EncounterGroupPlan.h"
#include <algorithm>
#include <array>
#include <tuple>

namespace ai::encountergroup
{
    enum ReadyAbility : unsigned { ReadyMisdirection=1, ReadySpellsteal=2 };
    struct ReadyMember
    {
        spread::GroupMember member;
        bool human=false;
        bool mainTank=false; // native raid assignment, independent of subgroup order
        unsigned subgroup=0,abilities=0;
        std::array<int,3> talents{};
        std::string specialization;

        bool SameIdentity(ReadyMember const& other) const
        {
            // Stances and forms can change after ready check without changing the
            // agreed duty. Respecialization, membership and subgroup edits cannot.
            return member.guid==other.member.guid && member.classId==other.member.classId
                && human==other.human && mainTank==other.mainTank && subgroup==other.subgroup && talents==other.talents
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
        unsigned manualMainTank=0;
        std::map<unsigned,unsigned> gruulHealers; // healer -> primary patient; zero = raid
        // Gruul formation is a combat layout agreed at ready-check time.  Each
        // combat party gets one 72-degree sector, while the three tanks keep
        // their fixed carry sectors. A zero entry means that one of the five
        // conceptual inner-ring slots is vacant (the all-ranged trial has only
        // three tanks after melee DPS are replaced).
        std::map<unsigned,unsigned> gruulFormationSector; // member -> sector [0,4]
        std::array<unsigned,5> gruulInnerSlots{}; // sector -> member, or zero
        bool automatic=true;
        std::string error;
    };
    inline ReadyDuties BuildRaidReadyDuties(spread::EncounterGroupSpec spec,std::vector<ReadyMember> roster)
    {
        ReadyDuties out;
        if(roster.empty() || roster.size()>40){out.error="本次Boss的参战名单无效。";return out;}
        std::set<unsigned> identities;
        for(auto const& m:roster)
            if(!m.member.guid || !spread::IsPlayerClassId(m.member.classId)
                || !identities.insert(m.member.guid).second)
            {out.error="团员身份无效或重复。";return out;}
        std::sort(roster.begin(),roster.end(),[](auto const& a,auto const& b) {
            return a.human!=b.human?!a.human:a.member.guid<b.member.guid;
        });
        std::stable_sort(roster.begin(),roster.end(),[](auto const& a,auto const& b) {
            if(a.member.tank!=b.member.tank)return a.member.tank>b.member.tank;
            return a.member.tank && !a.member.healer && a.mainTank
                && !(b.member.tank && !b.member.healer && b.mainTank);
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
        if(!out.plan.valid)out.error="无法生成完整的团队职责。";
        return out;
    }
    inline ReadyDuties BuildTenReadyDuties(spread::EncounterGroupSpec spec,std::vector<ReadyMember> roster)
    {
        if(roster.size()!=10){ReadyDuties out;out.error="十人团职责需要全团共10人。";return out;}
        return BuildRaidReadyDuties(std::move(spec),std::move(roster));
    }
    inline bool GruulInnerRole(ReadyMember const& m)
    {
        if(m.member.tank)return true;
        if(m.member.healer)return false;
        unsigned spec=unsigned(std::distance(m.talents.begin(),std::max_element(m.talents.begin(),m.talents.end())));
        switch(m.member.classId)
        {
            case 1:case 4:return true;
            case 7:case 11:return spec==1;
            case 2:return spec==2;
            default:return false;
        }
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
            if(slot==0)
                for(auto const& m:roster)if(m.mainTank && m.member.tank && !m.member.healer
                    && (m.member.classId==1 || m.member.classId==2 || m.member.classId==11))
                {selected=&m;out.manualMainTank=m.member.guid;break;}
            if(!selected)
            for(auto const& m:roster)if(m.member.tank && !m.member.healer
                && (m.member.classId==1 || m.member.classId==2 || m.member.classId==11) && !used.count(m.member.guid))
            {
                if(!selected)selected=&m;
                // Prefer bots first, then two bears with a paladin reserve.
                unsigned preferred=slot<2?11u:2u;
                if(m.human==selected->human && m.member.classId==preferred){selected=&m;break;}
                if(m.human!=selected->human)break;
            }
            if(selected){out.gruulTanks[slot]=selected->member.guid;used.insert(selected->member.guid);}
        }
        if(!out.gruulTanks[1]){out.error="格鲁尔至少需要两名坦克。";return out;}

        // Build the five party-centred sectors before the tactical assignment is
        // published.  The normal position solver consumes this map verbatim;
        // it no longer rebalances members into a lopsided side of the arena.
        std::array<std::vector<unsigned>,5> sectorMembers;
        auto reserveSector=[&](unsigned guid,unsigned sector)
        {
            if(!guid || sector>=sectorMembers.size())return;
            out.gruulFormationSector[guid]=sector;
            sectorMembers[sector].push_back(guid);
        };
        reserveSector(out.gruulTanks[0],2); // main tank carry sector
        reserveSector(out.gruulTanks[1],0); // Hurtful Strike tank sector
        reserveSector(out.gruulTanks[2],1); // reserve tank sector
        out.gruulInnerSlots[2]=out.gruulTanks[0];
        out.gruulInnerSlots[0]=out.gruulTanks[1];
        out.gruulInnerSlots[1]=out.gruulTanks[2];
        for(auto const& m:roster)if(GruulInnerRole(m) && !out.gruulFormationSector.count(m.member.guid))
        {
            unsigned sector=5;
            for(unsigned step=0;step<5;++step)
            {unsigned candidate=(m.subgroup+step)%5;if(!out.gruulInnerSlots[candidate]){sector=candidate;break;}}
            if(sector==5){out.error="格鲁尔近战圈共五个槽位，请将多余近战输出调整为远程。";return out;}
            reserveSector(m.member.guid,sector);out.gruulInnerSlots[sector]=m.member.guid;
        }
        std::array<unsigned,5> sectorHealers{};
        for(auto const& m:roster)if(m.member.healer)
        {
            if(out.gruulFormationSector.count(m.member.guid))continue;
            unsigned sector=5;
            std::tuple<unsigned,unsigned,unsigned> best{~0u,~0u,~0u};
            for(unsigned candidate=0;candidate<5;++candidate)if(sectorMembers[candidate].size()<5)
            {
                auto key=std::make_tuple(sectorHealers[candidate],unsigned(sectorMembers[candidate].size()),
                    (candidate+5-m.subgroup%5)%5);
                if(key<best){best=key;sector=candidate;}
            }
            if(sector==5){out.error="格鲁尔治疗无法分配完整扇区。";return out;}
            reserveSector(m.member.guid,sector);++sectorHealers[sector];
        }
        for(auto const& m:roster)
        {
            if(out.gruulFormationSector.count(m.member.guid))continue;
            unsigned preferred=m.subgroup<sectorMembers.size()?m.subgroup:0;
            unsigned sector=preferred;
            if(sectorMembers[sector].size()>=5)
                for(unsigned step=1;step<sectorMembers.size();++step)
                {
                    unsigned candidate=(preferred+step)%sectorMembers.size();
                    if(sectorMembers[candidate].size()<5){sector=candidate;break;}
                }
            if(sectorMembers[sector].size()>=5){out.error="无法为格鲁尔五个小队生成完整扇区。";return out;}
            reserveSector(m.member.guid,sector);
        }
        for(auto const& membersInSector:sectorMembers)
            if(membersInSector.size()!=5){out.error="格鲁尔每个扇区必须恰好分配五名成员。";return out;}

        unsigned healers=0,hunters=0;
        spread::EncounterGroupSpec spec;spec.map=565;spec.encounterEntry=19044;spec.name="gruul";spec.targets={19044};
        spread::GroupAssignment assignment;assignment.membersPerGroup.resize(1);
        std::vector<spread::GroupMember> members;std::map<unsigned,unsigned> classes;
        // [2026-12-10 站长口径] 刷T/刷团按职业专精分配：奶骑/戒律 → 主坦/副坦；
        //   神牧/恢复萨/奶德 → 团刷；只有坦位不够时才由团刷职业回退补位。
        auto tankCapable=[](ReadyMember const& m)
        {
            return m.specialization=="hpal" || m.specialization=="discipline"
                || (m.specialization.empty() && m.member.classId==2);
        };
        auto tankOrder=[](ReadyMember const& m){return m.specialization=="hpal"?0:1;};
        auto raidOrder=[](ReadyMember const& m)
        {
            if(m.specialization=="rsham")return 0;
            if(m.specialization=="holy")return 1;
            if(m.specialization=="rdruid")return 2;
            return 3;
        };
        std::vector<ReadyMember const*> tankPool,raidPool;
        for(auto const& m:roster)if(m.member.healer)
        {
            if(tankCapable(m))tankPool.push_back(&m);
            else raidPool.push_back(&m);
        }
        std::stable_sort(tankPool.begin(),tankPool.end(),[&](ReadyMember const* a,ReadyMember const* b)
            {int const ar=tankOrder(*a),br=tankOrder(*b);return ar!=br?ar<br:a->member.guid<b->member.guid;});
        std::stable_sort(raidPool.begin(),raidPool.end(),[&](ReadyMember const* a,ReadyMember const* b)
            {int const ar=raidOrder(*a),br=raidOrder(*b);return ar!=br?ar<br:a->member.guid<b->member.guid;});
        std::vector<unsigned> tankSlots; // [0..1] 主坦, [2..3] 痛苦打击副坦
        for(ReadyMember const* m:tankPool)if(tankSlots.size()<4)tankSlots.push_back(m->member.guid);
        for(ReadyMember const* m:raidPool)if(tankSlots.size()<4)tankSlots.push_back(m->member.guid);
        std::map<unsigned,unsigned> tankAssign;
        for(std::size_t i=0;i<tankSlots.size();++i)
            tankAssign[tankSlots[i]]=i<2?out.gruulTanks[0]:out.gruulTanks[1];
        for(auto const& m:roster)
        {
            members.push_back(m.member);assignment.membersPerGroup[0].push_back(m.member.guid);++classes[m.member.classId];
            if(m.member.healer)
            {
                auto const patient=tankAssign.find(m.member.guid);
                out.gruulHealers[m.member.guid]=patient==tankAssign.end()?0:patient->second;++healers;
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
