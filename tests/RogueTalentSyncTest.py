#!/usr/bin/env python3
"""Execute production talent migration with explicit player/config/database stubs.

Requires the local TBC Talent/TalentTab DBCs; this does not run a game server.
"""
from pathlib import Path
import argparse
import re
import struct
import subprocess


MODULE = Path(__file__).resolve().parents[1]
REPO = MODULE.parents[2]


def function(text, signature):
    begin = text.index(signature)
    opening = text.index("{", begin)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[begin:end]


def dbc(path):
    blob = path.read_bytes()
    magic, count, fields, size, _ = struct.unpack_from("<4sIIII", blob)
    assert magic == b"WDBC" and size == 4 * fields
    return [struct.unpack_from(f"<{fields}I", blob, 20 + i * size) for i in range(count)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dbc", type=Path, default=REPO.parent / "x64_Debug/dbc")
    parser.add_argument("--build-dir", type=Path, default=Path("/root/nb-build/tests/rogue-talent-sync"))
    args = parser.parse_args()
    pages = {row[0]: row[21] for row in dbc(args.dbc / "TalentTab.dbc") if row[20] & 8}
    rows = sorted((row for row in dbc(args.dbc / "Talent.dbc") if row[1] in pages),
                  key=lambda row: (pages[row[1]], row[2], row[3]))
    data = ",\n".join("{%d,%d,%d,%d,%d,{%s}}" % (row[0], pages[row[1]], row[2], row[13], row[16],
                       ",".join(str(value) for value in row[4:9])) for row in rows)
    config = (MODULE / "playerbot/aiplayerbot.conf.dist.in.tbc").read_text(encoding="utf-8-sig")
    links = {int(match[1]): match[2] for match in re.finditer(
        r"^AiPlayerbot\.PremadeSpecLink\.4\.(\d+)\.70\s*=\s*(\S+)", config, re.M)}
    assert sorted(links) == list(range(14))
    source = (MODULE / "playerbot/BotSpecialization.cpp").read_text(encoding="utf-8-sig")
    definitions = "\n".join(function(source, signature) for signature in (
        "void SetExactTalents(", "bool SameTalents(", "bool UsesFixedBotGear(", "bool SyncRogueExposeTalents("))
    maintenance = function(source, "bool UpdateFixedBotGear(")
    prefix = maintenance[:maintenance.index("BotSpecialization const* spec = GearSpecialization(bot);")]
    prefix += "return talentsChanged;\n}"
    assert "SyncRogueExposeTalents" in prefix
    generated = PREFIX.replace("@ROWS@", data).replace("@LINKS@", ",\n".join('"' + links[i] + '"' for i in range(14)))
    generated += "\n" + definitions + "\n" + prefix + "\n" + TESTS
    args.build_dir.mkdir(parents=True, exist_ok=True)
    cpp = args.build_dir / "RogueTalentSyncTest.cpp"
    executable = args.build_dir / "RogueTalentSyncTest"
    cpp.write_text(generated, encoding="utf-8")
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1", "-g",
                    "-fsanitize=address,undefined", "-fno-pie", "-no-pie", str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


PREFIX = r'''
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
using uint8=uint8_t;
using uint32=uint32_t;
constexpr int MAX_TALENT_RANK=5, MAX_POWERS=3, DEFAULT_MAX_LEVEL=70, CLASS_ROGUE=4;
enum Powers { MANA, RAGE, ENERGY };
enum PlayerSpellState { PLAYERSPELL_UNCHANGED, PLAYERSPELL_REMOVED };
enum class BotState { BOT_STATE_ALL };
struct TalentEntry { uint32 id; int page,row; uint32 dependency,dependencyRank; uint32 RankID[5]; };
std::vector<TalentEntry> talents={@ROWS@};
std::string const configuredLinks[]={@LINKS@};
struct PlayerSpell { int state=0; bool active=true,dependent=false,disabled=false; };
using PlayerSpellMap=std::map<uint32,PlayerSpell>;
struct Session { uint32 account=1; uint32 GetAccountId() const { return account; } };
struct PlayerbotAI {
    int updated=0,quarantined=0,duration=0;
    void UpdateTalentSpec() { ++updated; }
    void ChangeStrategy(char const*,BotState) { ++quarantined; }
    void SetActionDuration(int value) { duration=value; }
};
struct Player {
    PlayerSpellMap spells;
    Session session;
    PlayerbotAI ai;
    bool real=false,alive=true,combat=false,taxi=false,teleport=false,casting=false,inWorld=true,hasMap=true;
    uint32 level=70,clz=4,health=5000;
    std::array<uint32,MAX_POWERS> powers{{0,0,57}};
    uint32 failOnce=0,failAlways=0;
    int saves=0,stats=0,equipment=8765;
    Session* GetSession() { return &session; }
    PlayerbotAI* GetPlayerbotAI() { return &ai; }
    bool isRealPlayer() const { return real; }
    uint32 getClass() const { return clz; }
    uint32 GetLevel() const { return level; }
    uint32 GetGUIDLow() const { return 42; }
    bool IsAlive() const { return alive; }
    bool IsInCombat() const { return combat; }
    bool IsTaxiFlying() const { return taxi; }
    bool IsBeingTeleported() const { return teleport; }
    bool IsNonMeleeSpellCasted(bool) const { return casting; }
    bool IsInWorld() const { return inWorld; }
    void* FindMap() { return hasMap ? this : nullptr; }
    uint32 CalculateTalentsPoints() const { return level<10 ? 0 : level-9; }
    PlayerSpellMap const& GetSpellMap() const { return spells; }
    bool HasSpell(uint32 id) const {
        auto it=spells.find(id); return it!=spells.end() && it->second.state!=PLAYERSPELL_REMOVED && !it->second.disabled;
    }
    void removeSpell(uint32 id,bool,bool) { spells[id].state=PLAYERSPELL_REMOVED; }
    void learnSpell(uint32 id,bool) {
        if(id==failAlways) return;
        if(id==failOnce) { failOnce=0; return; }
        spells[id]={};
    }
    void addSpell(uint32 id,bool active,bool,bool dependent,bool disabled) {
        if(id==failAlways) return;
        spells[id]={0,active,dependent,disabled};
    }
    void UpdateFreeTalentPoints(bool) {}
    uint32 GetHealth() const { return health; }
    uint32 GetMaxHealth() const { return 10000; }
    void SetHealth(uint32 value) { health=value; }
    uint32 GetPower(Powers power) const { return powers[power]; }
    uint32 GetMaxPower(Powers) const { return 100; }
    void SetPower(Powers power,uint32 value) { powers[power]=value; }
    void UpdateAllStats() { ++stats; }
    void SaveToDB() { ++saves; }
};
struct TalentSpec {
    struct Entry { TalentEntry const* talentInfo; int rank; };
    std::vector<Entry> talents;
    uint32 points=0;
    TalentSpec()=default;
    explicit TalentSpec(Player* bot) {
        for(auto const& row: ::talents) {
            int rank=0;
            for(int i=0;i<5;++i) if(row.RankID[i] && bot->HasSpell(row.RankID[i])) rank=i+1;
            talents.push_back({&row,rank}); points+=rank;
        }
    }
    explicit TalentSpec(std::string const& link) {
        std::array<std::string,3> parts;
        unsigned page=0;
        for(char ch:link) { if(ch=='-') ++page; else parts.at(page)+=ch; }
        std::array<size_t,3> positions{};
        for(auto const& row: ::talents) {
            size_t const position=positions[row.page]++;
            int const rank=position<parts[row.page].size() ? parts[row.page][position]-'0' : 0;
            talents.push_back({&row,rank}); points+=rank;
        }
    }
    void CropTalents(Player*) {}
    bool CheckTalents(Player* bot,std::ostringstream*) {
        if(points>bot->CalculateTalentsPoints()) return false;
        for(auto const& entry:talents) {
            int max=0,below=0,dependency=0;
            for(uint32 spell:entry.talentInfo->RankID) if(spell) ++max;
            if(entry.rank<0 || entry.rank>max) return false;
            if(!entry.rank) continue;
            for(auto const& other:talents) {
                if(other.talentInfo->page==entry.talentInfo->page && other.talentInfo->row<entry.talentInfo->row) below+=other.rank;
                if(other.talentInfo->id==entry.talentInfo->dependency) dependency=other.rank;
            }
            if(below<entry.talentInfo->row*5) return false;
            if(entry.talentInfo->dependency && dependency<int(entry.talentInfo->dependencyRank+1)) return false;
        }
        return true;
    }
    std::string GetTalentLink() const {
        std::array<std::string,3> parts;
        for(auto const& entry:talents) parts[entry.talentInfo->page]+=char('0'+entry.rank);
        for(auto& part:parts) while(!part.empty() && part.back()=='0') part.pop_back();
        std::string result=parts[0]+"-"+parts[1]+"-"+parts[2];
        while(!result.empty() && result.back()=='-') result.pop_back();
        return result;
    }
    static void SetPublicNote(Player*) {}
};
struct TalentPath { int id; std::vector<TalentSpec> talentSpec; };
struct ClassSpecs { std::vector<TalentPath> talentPath; };
struct Config {
    std::map<uint32,ClassSpecs> classSpecs;
    bool IsInRandomAccountList(uint32 id) { return id==1; }
} sPlayerbotAIConfig;
struct Manager {
    std::map<std::string,uint32> values;
    std::map<std::string,std::string> data;
    uint32 GetValue(Player*,std::string const& key) { return values[key]; }
    void SetValue(Player*,std::string const& key,uint32 value,std::string const& text="") { values[key]=value; data[key]=text; }
} sRandomPlayerbotMgr;
namespace ai::dpsfsm { int invalidated=0; void InvalidateSpecialization(uint32) { ++invalidated; } }
'''


TESTS = r'''
int checks=0;
void check(bool okay,char const* message) {
    ++checks;
    if(!okay) throw std::runtime_error(message);
}
void resetConfig() {
    sRandomPlayerbotMgr={}; sPlayerbotAIConfig.classSpecs.clear();
    for(int id=0;id<14;++id) sPlayerbotAIConfig.classSpecs[4].talentPath.push_back({id,{TalentSpec(configuredLinks[id])}});
}
Player previous(int id) {
    Player bot;
    TalentSpec desired(configuredLinks[id]);
    for(auto& entry:desired.talents) {
        if(entry.talentInfo->id==278) entry.rank=0;
        if(entry.talentInfo->id==269) entry.rank+=2;
    }
    SetExactTalents(&bot,desired);
    bot.spells[123456]={0,false,true,false};
    sRandomPlayerbotMgr.values["specNo"]=id+1;
    sRandomPlayerbotMgr.data["specLink"]="old-saved-link";
    return bot;
}
std::map<uint32,std::array<bool,3>> liveSpells(Player const& bot) {
    std::map<uint32,std::array<bool,3>> result;
    for(auto const& spell:bot.spells) if(spell.second.state!=PLAYERSPELL_REMOVED)
        result[spell.first]={{spell.second.active,spell.second.dependent,spell.second.disabled}};
    return result;
}
int main() {
    std::string error;
    for(int id:{1,4,5,7,8,9,10,12}) {
        resetConfig(); Player bot=previous(id); auto const energy=bot.powers;
        check(UpdateFixedBotGear(&bot,error),"existing nondefault path must migrate");
        check(SameTalents(&bot,TalentSpec(configuredLinks[id])),"migration must use exact saved path");
        check(bot.HasSpell(14169) && TalentSpec(&bot).points==61,"migration must reallocate, not append points");
        check(sRandomPlayerbotMgr.values["specNo"]==uint32(id+1),"saved path number must stay unchanged");
        check(sRandomPlayerbotMgr.data["specLink"]==configuredLinks[id],"verified exact link must persist");
        check(bot.equipment==8765 && bot.ai.quarantined==0 && bot.powers==energy && bot.health==5000,"ordinary migration must preserve gear, strategies and resources");
        check(bot.saves==1 && bot.ai.updated==1,"successful migration must save and refresh once");
        check(!UpdateFixedBotGear(&bot,error) && bot.saves==1,"already-synchronized bot must remain unchanged");
    }
    resetConfig(); Player harp;
    SetExactTalents(&harp,TalentSpec("-302305202205015000001-50024310023212104"));
    sRandomPlayerbotMgr.values["specNo"]=7;
    check(UpdateFixedBotGear(&harp,error) && SameTalents(&harp,TalentSpec(configuredLinks[6])),"historical HARP must migrate to its exact approved replacement");
    check(harp.HasSpell(13877) && harp.HasSpell(16511) && harp.HasSpell(14185) && !harp.HasSpell(13750),"approved HARP signatures and Adrenaline Rush tradeoff");
    check(sRandomPlayerbotMgr.values["specNo"]==7 && harp.equipment==8765,"historical HARP path and gear must remain selected");
    for(int condition=0;condition<12;++condition) {
        resetConfig(); Player bot=previous(12); auto const before=liveSpells(bot);
        switch(condition) {
            case 0:bot.alive=false;break; case 1:bot.combat=true;break;
            case 2:bot.taxi=true;break; case 3:bot.teleport=true;break;
            case 4:bot.casting=true;break; case 5:sRandomPlayerbotMgr.values["specQuarantine"]=1;break;
            case 6:bot.real=true;break; case 7:bot.session.account=2;break;
            case 8:bot.level=69;break; case 9:bot.clz=8;break;
            case 10:bot.inWorld=false;break; case 11:bot.hasMap=false;break;
        }
        check(!UpdateFixedBotGear(&bot,error),"unsafe/ineligible bot must decline");
        check(liveSpells(bot)==before && bot.saves==0 && bot.ai.updated==0,"safety gate must precede talent mutation");
    }
    for(int fault=0;fault<4;++fault) {
        resetConfig(); Player bot=previous(12); auto const before=liveSpells(bot);
        if(fault==0) sRandomPlayerbotMgr.values["specNo"]=0;
        if(fault==1) sRandomPlayerbotMgr.values["specNo"]=100;
        if(fault==2) sPlayerbotAIConfig.classSpecs[4].talentPath[12].talentSpec.clear();
        if(fault==3) sPlayerbotAIConfig.classSpecs[4].talentPath[12].talentSpec[0].points=0,
            sPlayerbotAIConfig.classSpecs[4].talentPath[12].talentSpec[0].talents[0].rank=1;
        check(!UpdateFixedBotGear(&bot,error) && !error.empty(),"missing/invalid template must report refusal");
        check(liveSpells(bot)==before && bot.saves==0,"invalid configuration must not mutate player");
    }
    resetConfig(); Player failed=previous(12); auto const before=liveSpells(failed);
    failed.failOnce=14169;
    check(!UpdateFixedBotGear(&failed,error),"failed talent learn must not report success");
    check(liveSpells(failed)==before && failed.saves==0,"failed transaction must restore exact old spell state without saving");
    check(sRandomPlayerbotMgr.values["specNo"]==13 && sRandomPlayerbotMgr.data["specLink"]=="old-saved-link", "failed transaction must retain saved selectors");
    check(!sRandomPlayerbotMgr.values["specQuarantine"] && failed.equipment==8765 && failed.powers[ENERGY]==57,"successful rollback must retain ordinary operation and gear");
    resetConfig(); Player broken=previous(12);
    TalentSpec original(&broken);
    for(auto const& entry:original.talents) if(entry.talentInfo->id==269) broken.failAlways=entry.talentInfo->RankID[entry.rank-1];
    broken.failOnce=14169;
    check(!UpdateFixedBotGear(&broken,error) && sRandomPlayerbotMgr.values["specQuarantine"]==1,"failed rollback must quarantine");
    check(broken.saves==0 && broken.ai.quarantined==1 && broken.ai.duration==60000,"quarantine must block reuse without publishing an incomplete talent state");
    std::cout<<"PASS RogueTalentSync: "<<checks<<" assertions; production setters, sync and maintenance safety prefix; real local DBC templates; ASan/UBSan\n";
}
'''


if __name__ == "__main__":
    main()
