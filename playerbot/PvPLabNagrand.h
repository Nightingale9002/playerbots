#pragma once

// Opt-in local training rendezvous. Only used by the isolated 18086 realm.
#include "Accounts/AccountMgr.h"
#include "playerbot/PvPDuelControl.h"
#include "playerbot/PvPDuelPosition.h"
#include "playerbot/PvPParity.h"
#include "playerbot/BotMovement.h"
#include "Spells/SpellMgr.h"
#include "BattleGround/BattleGround.h"
#include "BattleGround/BattleGroundMgr.h"
#include "Config/Config.h"
#include "Entities/Item.h"
#include "Maps/MapManager.h"
#include "playerbot/PlayerbotFactory.h"
#include "playerbot/Talentspec.h"
#include "../../../../dep/json/json.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pvp_lab_native
{
    using Json = nlohmann::json;
    namespace Fs = std::filesystem;
    struct Fixture
    {
        char const* slot;
        uint8 cls;
        uint8 race;
        char const* talents;
        std::array<uint32, 8> items;
        uint32 requiredSpell;
    };
    inline constexpr std::array<Fixture, 4> Roster{{
        {"A0", CLASS_MAGE, RACE_UNDEAD, "23004500102--0505223313205010241401",
            {{25855,25854,25856,25858,25857,28239,24557,0}}, 31687},
        {"A1", CLASS_PRIEST, RACE_UNDEAD, "5050320103025000531551-20305-05",
            {{31410,31412,31413,31411,31409,30346,32451,32452}}, 33206},
        {"B0", CLASS_WARRIOR, RACE_ORC, "05005021352015023021211-55000131002-03",
            {{24545,24546,24544,24547,24549,30344,28298,0}}, 12294},
        {"B1", CLASS_PRIEST, RACE_UNDEAD, "5050320103025000531551-20305-05",
            {{31410,31412,31413,31411,31409,30346,32451,32452}}, 33206}
    }};
    inline constexpr std::array<uint8,8> EquipSlots{{
        EQUIPMENT_SLOT_HEAD,EQUIPMENT_SLOT_SHOULDERS,EQUIPMENT_SLOT_CHEST,EQUIPMENT_SLOT_LEGS,
        EQUIPMENT_SLOT_HANDS,EQUIPMENT_SLOT_TRINKET1,EQUIPMENT_SLOT_MAINHAND,EQUIPMENT_SLOT_OFFHAND
    }};
    inline constexpr std::array<char const*,8> Actions{{
        "baseline", "frost nova", "blink", "ice lance", "mortal strike", "pummel",
        "flash heal on party", "psychic scream"
    }};
    inline constexpr std::array<char const*,12> Features{{
        "health", "power", "ally_health", "enemy1_visible", "enemy1_health", "enemy1_distance",
        "enemy2_visible", "enemy2_health", "enemy2_distance", "is_mage", "is_warrior", "is_priest"
    }};
    inline bool IsAllowedAction(Fixture const& f, size_t index)
    {
        return index == 0 || (f.cls == CLASS_MAGE && index >= 1 && index <= 3)
            || (f.cls == CLASS_WARRIOR && index >= 4 && index <= 5)
            || (f.cls == CLASS_PRIEST && index >= 6 && index <= 7);
    }
    inline Team TeamFor(size_t i, bool swap) { return (i < 2) != swap ? ALLIANCE : HORDE; }

    struct Lab
    {
        uint32 arena = 0;
        uint32 tick = 0;
        uint32 startAt = 0;
        bool swapped = false;
        bool prepared = false;
        std::array<uint32, 4> guids{};
        Json identity;
        Json lastMask;
        std::string episode;
        Json pending;
        bool pendingReset = false;
        uint32 waitAt = 0;

        static Player* Find(uint32 guid) { return sObjectMgr.GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid)); }
        BattleGround* arenaObject() const { return sBattleGroundMgr.GetBattleGround(arena, BATTLEGROUND_NA); }

        static bool Verify(Player* p, size_t i)
        {
            if (!p || !p->IsInWorld() || !p->GetPlayerbotAI() || !p->GetSession()
                || p->GetPlayerbotAI()->IsRealPlayer()
                || p->getClass() != Roster[i].cls || p->getRace() != Roster[i].race)
                return false;
            std::string account;
            return sAccountMgr.GetName(p->GetSession()->GetAccountId(), account) && account == "PVPLAB0";
        }

        static bool PrepareGear(Player* p, Fixture const& f)
        {
            p->CombatStop(true);
            p->GiveLevel(70);
            PlayerbotFactory factory(p, 70);
            factory.InitSpells();
            factory.InitSkills();
            std::ostringstream validation;
            TalentSpec spec(p, f.talents);
            if (!spec.CheckTalents(p,&validation))
            {
                sLog.outString("[PVP-LAB] fixture=%s talent_invalid %s", f.slot, validation.str().c_str());
                return false;
            }
            spec.ApplyTalents(p,&validation);
            if (!p->HasSpell(f.requiredSpell))
            {
                sLog.outString("[PVP-LAB] fixture=%s missing_required_spell=%u",f.slot,f.requiredSpell);
                return false;
            }
            for (size_t slot = 0; slot < EquipSlots.size(); ++slot)
            {
                uint32 wanted = f.items[slot];
                uint8 position = EquipSlots[slot];
                Item* current = p->GetItemByPos(INVENTORY_SLOT_BAG_0, position);
                if (current && current->GetEntry() == wanted)
                    continue;
                if (current)
                    p->DestroyItem(INVENTORY_SLOT_BAG_0, position, true);
                if (!wanted)
                    continue;
                uint16 dest = 0;
                auto error=p->CanEquipNewItem(position, dest, wanted, false);
                if (error!=EQUIP_ERR_OK || uint8(dest & 0xff)!=position || !p->EquipNewItem(dest,wanted,true))
                {
                    sLog.outString("[PVP-LAB] fixture=%s gear_failure=%u position=%u dest=%u error=%u",
                                   f.slot,wanted,uint32(position),uint32(dest),uint32(error));
                    return false;
                }
            }
            return true;
        }

        void ExitOldArena()
        {
            if (BattleGround* bg = arenaObject())
                for (uint32 guid : guids)
                    if (Player* p = Find(guid))
                        if (p->GetBattleGround() == bg)
                            bg->RemovePlayerAtLeave(p->GetObjectGuid(), true, true);
            arena = 0;
        }

        static Json Rejected(char const* why) { return Json{{"ok",false},{"reason",why}}; }

        Json Start(std::array<Player*,4> const& team)
        {
            for (size_t i=0; i<team.size(); ++i)
                if (!Verify(team[i], i) || team[i]->IsBeingTeleported() || team[i]->InBattleGround())
                    return Rejected("roster_not_ready");
            if (!prepared)
            {
                for (size_t i=0; i<team.size(); ++i)
                    if (!PrepareGear(team[i], Roster[i])) return Rejected("native_fixture_equipping_failed");
                prepared = true;
            }
            uint32 id = sMapMgr.GenerateInstanceId();
            auto* bg = sBattleGroundMgr.CreateNewBattleGround(BATTLEGROUND_NA, BG_BRACKET_ID_LAST,
                                                              ARENA_TYPE_2v2, false, id, id);
            if (!bg) return Rejected("nagrand_template_unavailable");
            arena = id;
            bg->SetInvitedCount(ALLIANCE, 2);
            bg->SetInvitedCount(HORDE, 2);
            bg->StartBattleGround();
            for (size_t i=0; i<team.size(); ++i)
            {
                Player* p = team[i];
                p->CombatStop(true);
                if (!p->IsAlive())
                    p->ResurrectPlayer(1.0f);
                p->RemoveArenaAuras();
                p->RemoveArenaSpellCooldowns();
                p->SetHealth(p->GetMaxHealth());
                Powers const power = p->GetPowerType();
                p->SetPower(power, power == POWER_RAGE ? 0 : p->GetMaxPower(power));
                p->SetBattleGroundEntryPoint();
                p->AddBattleGroundQueueId(BATTLEGROUND_QUEUE_2v2);
                p->SetBattleGroundId(arena, BATTLEGROUND_NA);
                p->SetInviteForBattleGroundQueueType(BATTLEGROUND_QUEUE_2v2, arena);
                p->SetBGTeam(TeamFor(i, swapped));
                sBattleGroundMgr.SendToBattleGround(p, arena, BATTLEGROUND_NA);
            }
            return Json{{"ok",true}};
        }

        static bool IsVisible(Player* observer, Player* other)
        {
            return observer && other && other->IsAlive() && other->IsInMap(observer)
                && other->IsVisibleForOrDetect(observer, observer->GetCamera().GetBody(), true)
                && observer->IsWithinLOSInMap(other);
        }

        Json Turn(bool fresh, Json execution = Json::object())
        {
            BattleGround* bg=arenaObject();
            if (!bg) return Rejected("arena_disappeared");
            Json packet={{"ok",true},{"episode",episode},{"tick",tick},{"execution",execution}};
            if (bg->GetStatus()==STATUS_WAIT_LEAVE || (startAt && WorldTimer::getMSTimeDiff(startAt,WorldTimer::getMSTime())>240000))
            {
                packet["terminal"]=true;
                auto w=bg->GetWinner();
                if (w==WINNER_ALLIANCE || w==WINNER_HORDE)
                {
                    packet["reason"]="win";
                    packet["winner"]=w==WINNER_ALLIANCE ? (swapped?"B":"A") : (swapped?"A":"B");
                }
                else
                {
                    packet["reason"]="timeout";
                    packet["winner"]=nullptr;
                }
                return packet;
            }
            for (uint32 guid : guids)
                if (!Find(guid) || Find(guid)->GetBattleGround()!=bg)
                    return Rejected("actor_lost");
            packet["fresh"]=fresh;
            packet["job_identity"]=identity;
            packet["terminal"]=false;
            packet["agents"]=Json::object();
            lastMask=Json::object();
            for (size_t i=0; i<guids.size(); ++i)
            {
                Player* p=Find(guids[i]);
                Player* ally=Find(guids[i^1]);
                Player* one=Find(guids[(i<2)?2:0]);
                Player* two=Find(guids[(i<2)?3:1]);
                bool visible1=IsVisible(p,one), visible2=IsVisible(p,two);
                std::array<bool,Actions.size()> legal{};
                legal[0]=true;
                for (size_t j=1; j<Actions.size(); ++j)
                    legal[j]=p->IsAlive() && IsAllowedAction(Roster[i],j)
                        && p->GetPlayerbotAI()->CanDoSpecificAction(Actions[j],true,true);
                Json visible=Json::array();
                if (visible1) visible.push_back(Json{{"slot",i<2?"B0":"A0"},{"health",one->GetHealthPercent()/100}});
                if (visible2) visible.push_back(Json{{"slot",i<2?"B1":"A1"},{"health",two->GetHealthPercent()/100}});
                Json self={{"health",p->GetHealthPercent()/100},{"power",p->GetPowerPercent()/100},
                           {"ally_health",ally->GetHealthPercent()/100}};
                Json features=Json::array({p->GetHealthPercent()/100,p->GetPowerPercent()/100,ally->GetHealthPercent()/100,
                    visible1?1.f:0.f,visible1?one->GetHealthPercent()/100:0.f,
                    visible1?std::min(1.f,p->GetDistance(one)/60):0.f,
                    visible2?1.f:0.f,visible2?two->GetHealthPercent()/100:0.f,
                    visible2?std::min(1.f,p->GetDistance(two)/60):0.f,
                    Roster[i].cls==CLASS_MAGE?1.f:0.f,Roster[i].cls==CLASS_WARRIOR?1.f:0.f,
                    Roster[i].cls==CLASS_PRIEST?1.f:0.f});
                Json observation={{"self",self},{"visible",visible},{"geometry",Json{{"map",559}}}};
                packet["agents"][Roster[i].slot]={{"features",features},{"legal",legal},{"observation",observation}};
                lastMask[Roster[i].slot]=legal;
            }
            return packet;
        }
    };

    inline void Write(Fs::path const& mailbox, Json const& value)
    {
        auto tmp=mailbox/"reply.tmp";
        {
            std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
            f << value.dump() << '\n';
        }
        Fs::rename(tmp,mailbox/"reply.json");
    }


    struct DuelProbe
    {
        std::array<uint32,2> ids{};
        uint32 begin=0, lastSample=0, combatStart=0;
        uint8 stage=0;
        static float Ground(Map* map,float x,float y) { return map->GetHeight(x,y,35.0f); }
        static bool Floor(Map* map,float x,float y,float z)
        {
            if (!std::isfinite(z) || z<5.f || z>33.f) return false;
            auto const* area=GetAreaEntryByAreaID(map->GetTerrain()->GetAreaId(x,y,z+1.f));
            return area && (area->flags&AREA_FLAG_ARENA) && (area->flags&AREA_FLAG_DUEL);
        }

        bool learning=false;
        uint32 decision=0, previousDecision=0;
        Json pendingStepReply;
        float centerX=0.f,centerY=0.f;
        struct Choice { uint32 spell; uint8 aim; };
        std::vector<Choice> catalog;
        void Configure(Player* mage,Player* warrior)
        {
            catalog.clear();
            catalog.push_back({0,0}); // Wait without clearing the current cast.
            catalog.push_back({0,1}); // Explicitly cancel a cast.
            for (auto const& entry : mage->GetSpellMap())
            {
                SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(entry.first);
                if (!spell || !mage->HasSpell(entry.first) || IsPassiveSpell(spell)
                    || spell->SpellFamilyName!=SPELLFAMILY_MAGE)
                    continue;
                // No portals, hearths, or conjuring into a running episode.
                bool outsideDuel=false;
                for (uint32 effect : spell->Effect)
                    outsideDuel|=effect==SPELL_EFFECT_TELEPORT_UNITS || effect==SPELL_EFFECT_CREATE_ITEM
                        || effect==SPELL_EFFECT_SUMMON_OBJECT_WILD;
                if (outsideDuel) continue;
                if (spell->Targets & TARGET_FLAG_DEST_LOCATION)
                {
                    catalog.push_back({entry.first,4}); // ground at self
                    catalog.push_back({entry.first,5}); // ground at enemy
                }
                else
                {
                    bool const helpful=IsPositiveSpell(spell,mage,warrior);
                    catalog.push_back({entry.first,uint8(helpful ? 2 : 3)});
                }
            }
            std::sort(catalog.begin()+2,catalog.end(),[](Choice a, Choice b){return a.spell<b.spell || (a.spell==b.spell && a.aim<b.aim);});
        }
        bool OpponentVisible(Player* mage,Player* warrior) const
        {
            return mage->IsInMap(warrior) && mage->IsWithinLOSInMap(warrior)
                && warrior->IsVisibleForOrDetect(mage,mage,true);
        }
        bool SkillAllowed(Player* mage, Player* warrior, size_t skill, bool visible) const
        {
            if (!skill) return true;
            bool const casting=mage->IsNonMeleeSpellCasted(false,false,true);
            if (skill==1) return casting;
            if (casting || mage->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_CLIENT_CONTROL_LOST)
                || !mage->IsAlive() || mage->IsMounted()) return false;
            Choice c=catalog[skill];
            auto const* spell=sSpellTemplate.LookupEntry<SpellEntry>(c.spell);
            if (!spell || !mage->HasSpell(c.spell) || mage->GetSpellCooldownLeftMs(*spell) || mage->HasGCD(spell))
                return false;
            if ((c.aim==3 || c.aim==5) && (!visible || !mage->CanAttackNow(warrior))) return false;
            auto* ai=mage->GetPlayerbotAI();
            if(c.aim<=3) return ai->CanCastSpell(c.spell,c.aim==2 ? mage : warrior,0,true);
            auto* where=c.aim==4 ? mage : warrior;
            return ai->CanCastSpell(c.spell,where->GetPositionX(),where->GetPositionY(),where->GetPositionZ(),0,true);
        }
        bool Destination(Player* mage,Player* warrior,uint32 move,float& x,float& y,float& z,bool visible) const
        {
            if (move<2 || move>5 || !visible || mage->IsNonMeleeSpellCasted(false,false,true)
                || mage->IsImmobilizedState() || mage->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_CLIENT_CONTROL_LOST))
                return false;
            if (!DuelDestination(mage->GetPositionX(),mage->GetPositionY(),
                    warrior->GetPositionX(),warrior->GetPositionY(),move,centerX,centerY,x,y)) return false;
            z=Ground(mage->GetMap(),x,y);
            return Floor(mage->GetMap(),x,y,z) && std::abs(z-mage->GetPositionZ())<2.f;
        }
        Parity parity;

        void UpdateParity(Player* mage, Player* warrior, uint32 now)
        {
            if (WorldTimer::getMSTimeDiff(combatStart,now)<2200)
                return;
            if (!parity.start)
            {
                parity.start=now;
                parity.report["actors"]={Parity::Snapshot(mage,warrior,0),Parity::Snapshot(warrior,mage,1)};
                // Sample the native floor (including VMAP geometry) only inside this duel.
                Json cells=Json::array();
                for (int j=-50;j<=50;++j)
                    for (int i=-50;i<=50;++i)
                    {
                        if (i*i+j*j>2500) { cells.push_back(nullptr); continue; }
                        float x=centerX+i*0.5f, y=centerY+j*0.5f;
                        float z=Ground(mage->GetMap(),x,y);
                        if (Floor(mage->GetMap(),x,y,z)) cells.push_back(z);
                        else cells.push_back(nullptr);
                    }
                parity.report["floor"]={{"center",{centerX,centerY}},{"step",0.5f},{"width",101},{"z",std::move(cells)}};
                if (std::getenv("NMPVP_LAB_EXPORT"))
                {
                    // 2-yard LOS lattice cut from the same map instance and its dynamic tree.
                    auto& field=parity.report["floor"];
                    std::vector<std::array<float,3>> points;
                    for (int j=-12;j<=12;++j)
                        for (int i=-12;i<=12;++i)
                        {
                            auto const& h=field["z"][(50+4*j)*101+50+4*i];
                            if (!h.is_null()) points.push_back({centerX+2*i,centerY+2*j,h.get<float>()});
                        }
                    field["nodes"]=points;
                    field["blocked"]=Json::array();
                    for (size_t i=0;i<points.size();++i)
                        for (size_t j=0;j<points.size();++j)
                        {
                            auto const& a=points[i]; auto const& b=points[j];
                            if (i!=j && !mage->GetMap()->IsInLineOfSight(
                                    a[0],a[1],a[2]+mage->GetCollisionHeight(),
                                    b[0],b[1],b[2]+warrior->GetCollisionHeight(),false))
                                field["blocked"].push_back({i,j});
                        }
                    parity.report["forms"]=Parity::ProbeForms(warrior,mage);
                }
                pvp_duel_control::damage.Begin();
            }
            uint32 ms=WorldTimer::getMSTimeDiff(parity.start,now);
            if (parity.next<parity.script.size() && ms>=parity.script[parity.next][0])
            {
                auto const& line=parity.script[parity.next++];
                auto* p=line[1]?warrior:mage;
                auto* target=line[1]?mage:warrior;
                Json result={{"ms",ms},{"command",line}};
                if (line[2])
                {
                    auto const* spell=sSpellTemplate.LookupEntry<SpellEntry>(line[2]);
                    auto* castTarget=Parity::CasterArea(spell) ? p : target;
                    if (castTarget!=p)
                        p->SetFacingToObject(castTarget);
                    result["target_guid"]=castTarget->GetGUIDLow();
                    result["result"]=int(p->CastSpell(castTarget,line[2],TRIGGERED_NONE));
                }
                else
                {
                    float x,y,z;
                    uint32 direction=line.size()==4 ? line[3] : 2;
                    bool valid=Destination(p,target,direction,x,y,z,OpponentVisible(p,target));
                    result["moved"]=valid && ai::botmove::MoveTo(p,x,y,z+0.1f);
                    if (valid) result["point"]={x,y,z+0.1f};
                }
                parity.report["casts"].push_back(std::move(result));
            }
            parity.report["samples"].push_back(Json{{"ms",ms},{"units",{Parity::Sample(mage,0),Parity::Sample(warrior,1)}}});
            if (ms>=parity.duration)
            {
                std::vector<pvp_duel_control::SpellDamage> hits;
                std::vector<pvp_duel_control::Draw> draws;
                bool complete=false;
                parity.report["damage_complete"]=pvp_duel_control::damage.Finish(hits,draws,complete);
                parity.report["draws_complete"]=complete;
                auto& inputs=parity.report["draws"]=Json::array();
                for (auto const& draw : draws)
                    inputs.push_back({draw.source,draw.target,draw.spell,draw.kind,draw.index,draw.low,draw.high,draw.value});
                auto& events=parity.report["spell_damage"]=Json::array();
                for (auto const& hit : hits)
                    events.push_back({{"ms",WorldTimer::getMSTimeDiff(parity.start,hit.tick)},
                        {"source",hit.source},{"target",hit.target},{"spell",hit.spell},
                        {"amount",hit.amount},{"absorbed",hit.absorbed},{"resisted",hit.resisted},
                        {"blocked",hit.blocked},{"critical",hit.critical}});
                parity.report["complete"]=parity.next==parity.script.size();
                parity.active=false;
                stage=0;
                mage->DuelComplete(DUEL_INTERRUPTED);
            }
        }

        Json State(bool includeCatalog)
        {
            if (!learning || (stage!=3 && stage!=0))
                return Json{{"ok",true},{"ready",false},{"terminal",false}};
            auto* mage=Lab::Find(ids[0]); auto* warrior=Lab::Find(ids[1]);
            if (!stage || !mage || !warrior || !mage->IsInDuelWith(warrior))
                return Json{{"ok",true},{"ready",false},{"terminal",true}};
            bool visible=OpponentVisible(mage,warrior);
            Json mask=Json::array(), movement=Json::array({0});
            for(size_t i=0;i<catalog.size();++i)
                if(SkillAllowed(mage,warrior,i,visible)) mask.push_back(i);
            if(!mage->IsNonMeleeSpellCasted(false,false,true)) movement.push_back(1);
            if(visible) movement.push_back(6);
            for(uint32 move=2;move<=5;++move)
            {
                float x,y,z;
                if(Destination(mage,warrior,move,x,y,z,visible)) movement.push_back(move);
            }
            auto power=[](Player* p)
            {
                auto type=p->GetPowerType();
                return float(p->GetPower(type))/std::max(1u,p->GetMaxPower(type));
            };
            Json reply={{"ok",true},{"ready",true},{"terminal",false},{"decision",decision},{"step_observation",true},
                {"hp",mage->GetHealth()},{"enemy_hp",visible ? warrior->GetHealth() : 0u},
                {"state",Json::array({mage->GetHealthPercent()/100.f,visible ? warrior->GetHealthPercent()/100.f : 0.f,
                    power(mage),visible ? power(warrior) : 0.f,visible ? std::min(1.f,mage->GetDistance(warrior)/40.f) : 1.f,
                    float(visible),float(mage->IsNonMeleeSpellCasted(false,false,true)),
                    float(visible && warrior->IsNonMeleeSpellCasted(false,false,true)),
                    float(mage->IsImmobilizedState()),float(visible && warrior->GetVictim()==mage),
                    float(mage->IsMoving()),std::min(1.f,mage->GetDistance2d(centerX,centerY)/25.f)})},
                {"xy",Json::array({mage->GetPositionX(),mage->GetPositionY()})},
                {"skill_mask",mask},{"move_mask",movement}};
            if(includeCatalog)
            {
                reply["catalog"]=Json::array();
                for(auto const& c:catalog) reply["catalog"].push_back(Json::array({c.spell,c.aim}));
            }
            return reply;
        }
        Json Step(Json const& msg)
        {
            if(!learning || stage!=3) return State(false);
            uint32 tick=msg.value("decision",UINT32_MAX);
            if(tick!=decision || previousDecision && WorldTimer::getMSTimeDiff(previousDecision,WorldTimer::getMSTime())<250)
                return Lab::Rejected("duel_rl_step_too_early_or_stale");
            auto* mage=Lab::Find(ids[0]); auto* warrior=Lab::Find(ids[1]);
            if(!Lab::Verify(mage,0) || !Lab::Verify(warrior,2) || !mage->IsInDuelWith(warrior)
                || !warrior->IsInDuelWith(mage) || mage->duel->outOfBound || warrior->duel->outOfBound)
                return Lab::Rejected("duel_rl_actors_invalid");
            uint32 skill=msg.value("skill",0u),move=msg.value("move",0u);
            bool visible=OpponentVisible(mage,warrior);
            if(skill>=catalog.size() || move>6) return Lab::Rejected("duel_rl_unknown_action");
            ++decision;
            previousDecision=WorldTimer::getMSTime();
            bool moveIssued=false,skillIssued=false;
            int result=-1;
            if(move==6 && visible)
            {
                mage->SetFacingToObject(warrior);
                moveIssued=true;
            }
            if(skill && SkillAllowed(mage,warrior,skill,visible))
            {
                if(skill==1)
                {
                    mage->InterruptNonMeleeSpells(false);
                    skillIssued=true;
                }
                else
                {
                    auto c=catalog[skill];
                    if(c.aim==3 || c.aim==5) mage->SetFacingToObject(warrior);
                    if(c.aim<=3) result=int(mage->CastSpell(c.aim==2 ? mage : warrior,c.spell,TRIGGERED_NONE));
                    else
                    {
                        auto* where=c.aim==4 ? mage : warrior;
                        result=int(mage->CastSpell(where->GetPositionX(),where->GetPositionY(),where->GetPositionZ(),c.spell,TRIGGERED_NONE));
                    }
                    skillIssued=result==int(SPELL_CAST_OK);
                }
            }
            if(move==1 && !mage->IsNonMeleeSpellCasted(false,false,true))
            {
                mage->GetMotionMaster()->Clear(false);
                mage->StopMoving();
                moveIssued=true;
            }
            float x,y,z;
            if(Destination(mage,warrior,move,x,y,z,visible))
            {
                mage->GetMotionMaster()->MovePoint(0,x,y,z+0.1f);
                moveIssued=true;
            }
            return Json{{"ok",true},{"decision",decision},{"cast_result",result},
                {"skill_issued",skillIssued},{"move_issued",moveIssued}};
        }
        Json Start(std::array<uint32,2> requested,bool train=false,float half=8.f)
        {
            if (stage) return Lab::Rejected("duel_already_running");
            if (!std::isfinite(half) || half<5.f || half>13.f) return Lab::Rejected("duel_start_distance_out_of_range");
            auto* mage=Lab::Find(requested[0]);
            auto* warrior=Lab::Find(requested[1]);
            if (!Lab::Verify(mage,0) || !Lab::Verify(warrior,2))
                return Lab::Rejected("duel_roster_not_ready");
            for (auto* player : {mage,warrior})
                if (player->duel || player->InBattleGround() || player->IsBeingTeleported() || !player->IsAlive())
                    return Lab::Rejected("duel_actor_busy");
            auto* map=sMapMgr.FindMap(0);
            if (!map) return Lab::Rejected("eastern_kingdoms_not_loaded");

            // Find flat, unobstructed floor in the arena's FFA subarea, not the
            // game_tele marker on the approach outside the pit.
            float cx=-13202.f, cy=277.f, z1=0.f,z2=0.f;
            bool found=false;
            for (int r=0;r<=8 && !found;++r)
                for (int i=-r;i<=r && !found;++i)
                    for (int j=-r;j<=r && !found;++j)
                    {
                        if (std::max(std::abs(i),std::abs(j))!=r) continue;
                        float x=-13202.f+4.f*i,y=277.f+4.f*j;
                        float a=Ground(map,x-half,y), b=Ground(map,x+half,y), c=Ground(map,x,y);
                        if (Floor(map,x-half,y,a) && Floor(map,x+half,y,b) && Floor(map,x,y,c)
                            && std::abs(a-b)<1.f && std::abs(a-c)<1.f)
                        {
                            cx=x; cy=y; z1=a; z2=b; found=true;
                        }
                    }
            if (!found) return Lab::Rejected("gurubashi_floor_not_found");
            if (!Lab::PrepareGear(mage,Roster[0]) || !Lab::PrepareGear(warrior,Roster[2]))
                return Lab::Rejected("duel_gear_invalid");
            for (auto* player : {mage,warrior})
            {
                player->RemoveArenaSpellCooldowns();
                player->SetHealth(player->GetMaxHealth());
                auto power=player->GetPowerType();
                player->SetPower(power,power==POWER_MANA ? player->GetMaxPower(power) : 0);
            }
            if (!mage->TeleportTo(0,cx-half,cy,z1+0.2f,0.f) ||
                !warrior->TeleportTo(0,cx+half,cy,z2+0.2f,3.14159f))
                return Lab::Rejected("duel_teleport_failed");
            learning=train; centerX=cx; centerY=cy; decision=0; previousDecision=0;
            ids=requested; begin=WorldTimer::getMSTime(); combatStart=0; lastSample=begin; stage=1;
            sLog.outString("[PVP-LAB-DUEL] staged map=0 center=(%.2f,%.2f) floor=(%.2f,%.2f) mage=%u warrior=%u",cx,cy,z1,z2,ids[0],ids[1]);
            return Json{{"ok",true},{"map","gurubashi"},{"mode","1v1"},{"roster",ids}};
        }

        void Update()
        {
            if (!stage) return;
            uint32 now=WorldTimer::getMSTime(), elapsed=WorldTimer::getMSTimeDiff(begin,now);
            auto* mage=Lab::Find(ids[0]); auto* warrior=Lab::Find(ids[1]);
            if (!Lab::Verify(mage,0) || !Lab::Verify(warrior,2) || elapsed>125000)
            {
                stage=0; pvp_duel_control::trainee=0;
                if (mage && mage->duel && mage->duel->opponent==warrior)
                    mage->DuelComplete(DUEL_INTERRUPTED);
                sLog.outString("[PVP-LAB-DUEL] aborted reason=%s",elapsed>125000 ? "timeout" : "actor_missing");
                return;
            }
            if (stage==1)
            {
                if (mage->IsBeingTeleported() || warrior->IsBeingTeleported()) return;
                if (mage->GetMapId()!=0 || warrior->GetMapId()!=0 || !mage->IsWithinLOSInMap(warrior))
                {
                    stage=0; pvp_duel_control::trainee=0;
                    sLog.outString("[PVP-LAB-DUEL] aborted reason=arrival_or_line_of_sight");
                    return;
                }
                mage->CastSpell(warrior,7266,TRIGGERED_OLD_TRIGGERED);
                if (!warrior->duel || warrior->duel->opponent!=mage)
                {
                    stage=0; pvp_duel_control::trainee=0;
                    sLog.outString("[PVP-LAB-DUEL] aborted reason=duel_invite_failed areas=%u,%u",mage->GetAreaId(),warrior->GetAreaId());
                    return;
                }
                WorldPacket accept(CMSG_DUEL_ACCEPTED,8);
                accept << warrior->GetGuidValue(PLAYER_DUEL_ARBITER);
                warrior->GetSession()->HandleDuelAcceptedOpcode(accept);
                stage=2;
                return;
            }
            if (!mage->duel || !warrior->duel)
            {
                stage=0; pvp_duel_control::trainee=0;
                return;
            }
            if (stage==2 && mage->duel->startTime && warrior->duel->startTime)
            {
                combatStart=now; stage=3;
                // A teleport can trigger the normal bot specialization repair.
                // Restore exact requested talents after that, before first action.
                for (auto* actor : {mage,warrior})
                {
                    auto const& fixture=Roster[actor==mage ? 0 : 2];
                    std::ostringstream validation;
                    TalentSpec desired(actor,fixture.talents);
                    if (!desired.CheckTalents(actor,&validation))
                    {
                        stage=0; pvp_duel_control::trainee=0;
                        sLog.outString("[PVP-LAB-DUEL] aborted reason=talents_invalid_after_teleport");
                        mage->DuelComplete(DUEL_INTERRUPTED);
                        return;
                    }
                    desired.ApplyTalents(actor,&validation);
                    actor->SetHealth(actor->GetMaxHealth());
                    auto power=actor->GetPowerType();
                    actor->SetPower(power,power==POWER_MANA ? actor->GetMaxPower(power) : 0);
                }
                if (!mage->CanAttack(warrior) || !warrior->CanAttack(mage)
                    || !mage->HasSpell(Roster[0].requiredSpell) || !warrior->HasSpell(Roster[2].requiredSpell))
                {
                    stage=0; pvp_duel_control::trainee=0;
                    sLog.outString("[PVP-LAB-DUEL] aborted reason=hostility_or_fixture can=%u,%u spells=%u,%u",
                        unsigned(mage->CanAttack(warrior)),unsigned(warrior->CanAttack(mage)),
                        unsigned(mage->HasSpell(Roster[0].requiredSpell)),unsigned(warrior->HasSpell(Roster[2].requiredSpell)));
                    mage->DuelComplete(DUEL_INTERRUPTED);
                    return;
                }
                for (auto* player : {mage,warrior})
                {
                    auto* ai=player->GetPlayerbotAI();
                    ai->ChangeStrategy("+duel",BotState::BOT_STATE_COMBAT);
                    ai->ChangeStrategy("+duel",BotState::BOT_STATE_NON_COMBAT);
                }
                sLog.outString("[PVP-LAB-DUEL] started mage_hp=%u warrior_hp=%u dist=%.2f",mage->GetHealth(),warrior->GetHealth(),mage->GetDistance(warrior));
                if (parity.active)
                {
                    for (auto* actor : {mage,warrior})
                    {
                        actor->CombatStop(true);
                        actor->GetMotionMaster()->Clear(false);
                        actor->StopMoving();
                    }
                    if (warrior->GetShapeshiftForm()!=FORM_BERSERKERSTANCE && warrior->HasSpell(2458))
                        warrior->CastSpell(warrior,2458,TRIGGERED_NONE);
                }
                if (learning)
                {
                    Configure(mage,warrior);
                    mage->CombatStop(true);
                    mage->GetMotionMaster()->Clear(false);
                    mage->StopMoving();
                    pvp_duel_control::trainee=mage->GetGUIDLow();
                }
            }
            if (stage==3 && parity.active)
            {
                UpdateParity(mage,warrior,now);
                return;
            }
            if (stage==3 && WorldTimer::getMSTimeDiff(lastSample,now)>=2000)
            {
                lastSample=now;
                sLog.outString("[PVP-LAB-DUEL] sample ms=%u mage_hp=%u warrior_hp=%u dist=%.2f mage_victim=%u warrior_victim=%u mage_mounted=%u warrior_mounted=%u mage_can=%u warrior_can=%u",
                    WorldTimer::getMSTimeDiff(combatStart,now),mage->GetHealth(),warrior->GetHealth(),mage->GetDistance(warrior),
                    mage->GetVictim() ? mage->GetVictim()->GetGUIDLow() : 0u,
                    warrior->GetVictim() ? warrior->GetVictim()->GetGUIDLow() : 0u,
                    unsigned(mage->IsMounted()),unsigned(warrior->IsMounted()),
                    unsigned(mage->CanAttackNow(warrior)),unsigned(warrior->CanAttackNow(mage)));
            }
        }
    };

    inline void Tick()
    {
        static Lab lab;
        static DuelProbe duel;
        char const* dir=std::getenv("NMPVP_LAB_MAILBOX");
        if (!dir || !sPlayerbotAIConfig.simMode ||
            sConfig.GetIntDefault("WorldServerPort",0)!=18086 ||
            sConfig.GetStringDefault("BindIP","")!="127.0.0.1")
            return;
        Fs::path p(dir);
        try
        {
            duel.Update();
            if (!duel.stage && pvp_duel_control::peer.load())
            {
                duel.parity.active=false;
                pvp_duel_control::trainee=0;
                pvp_duel_control::peer=0;
            }
            if (!duel.pendingStepReply.is_null())
            {
                if (duel.stage==3 && WorldTimer::getMSTimeDiff(duel.previousDecision,WorldTimer::getMSTime())<285)
                    return;
                duel.pendingStepReply["observation"]=duel.State(false);
                Write(p,duel.pendingStepReply);
                duel.pendingStepReply=Json();
                return;
            }
            if (Fs::exists(p/"reply.json"))
                return;
            if (lab.pendingReset)
            {
                if (WorldTimer::getMSTimeDiff(lab.waitAt,WorldTimer::getMSTime())>110000)
                {
                    lab.ExitOldArena();
                    lab.pendingReset=false;
                    Write(p,Lab::Rejected("timeout_waiting_for_roster_or_native_gate"));
                    return;
                }
                std::array<Player*,4> team{};
                for (size_t i=0;i<team.size();++i)
                    team[i]=Lab::Find(lab.guids[i]);
                if (!lab.arena)
                {
                    for (size_t i=0;i<team.size();++i)
                        if (!Lab::Verify(team[i],i) || team[i]->IsBeingTeleported() || team[i]->InBattleGround())
                            return;
                    Json started=lab.Start(team);
                    if (!started.value("ok",false))
                    {
                        lab.pendingReset=false;
                        Write(p,started);
                    }
                    return;
                }
                auto* bg=lab.arenaObject();
                if (!bg || bg->GetStatus()!=STATUS_IN_PROGRESS || bg->GetPlayers().size()!=4)
                    return;
                for (size_t i=0;i<team.size();++i)
                {
                    if (!Lab::Verify(team[i],i) || !team[i]->IsInGroup(team[i^1]))
                    {
                        lab.pendingReset=false;
                        lab.ExitOldArena();
                        Write(p,Lab::Rejected("native_team_membership_invalid"));
                        return;
                    }
                    // The native hostility rule in this client version is arena FFA
                    // plus the native two-player raid, not Alliance/Horde race.
                    team[i]->SetPvPFreeForAll(true);
                    team[i]->UpdatePvP(true,true);
                    team[i]->GetPlayerbotAI()->ResetStrategies(false);
                }
                if (team[0]->IsFriend(team[2]) || team[2]->IsFriend(team[0]))
                {
                    lab.pendingReset=false;
                    lab.ExitOldArena();
                    Write(p,Lab::Rejected("native_opposing_team_not_hostile"));
                    return;
                }
                sLog.outString("[PVP-LAB] Nagrand gates open, four dedicated actors and opposing relations verified");
                lab.startAt=WorldTimer::getMSTime();
                lab.pendingReset=false;
                Write(p,lab.Turn(true));
                return;
            }
            auto request=p/"request.json";
            if (!Fs::exists(request))
                return;
            Json msg;
            {
                std::ifstream f(request,std::ios::binary);
                f >> msg;
            }
            Fs::remove(request);
            std::string op=msg.value("op",std::string());
            if (op=="duel_parity_observe")
            {
                if (duel.parity.active)
                    Write(p,Json{{"ok",true},{"ready",false},{"stage",duel.stage}});
                else if (duel.parity.report.is_object() && duel.parity.report.value("complete",false))
                    Write(p,Json{{"ok",true},{"ready",true},{"report",duel.parity.report}});
                else
                    Write(p,Lab::Rejected("no_completed_parity_script"));
                return;
            }
            if (op=="duel_parity_start")
            {
                Parity candidate;
                if (lab.arena || lab.pendingReset || duel.stage || !duel.pendingStepReply.is_null())
                    Write(p,Lab::Rejected("busy"));
                else if (!candidate.Parse(msg.at("script")))
                    Write(p,Lab::Rejected("invalid_script"));
                else
                {
                    auto result=duel.Start(msg.at("roster").get<std::array<uint32,2>>(),false,6.f);
                    if (result.value("ok",false))
                    {
                        duel.parity=std::move(candidate);
                        pvp_duel_control::trainee=duel.ids[0];
                        pvp_duel_control::peer=duel.ids[1];
                    }
                    Write(p,result);
                }
                return;
            }
            if (op=="duel_rl_observe")
            {
                Write(p,duel.State(msg.value("catalog",false)));
                return;
            }
            if (op=="duel_rl_step")
            {
                Json result=duel.Step(msg);
                if (msg.value("wait_for_observation",false) && result.value("ok",false) && duel.stage==3)
                    duel.pendingStepReply=std::move(result);
                else
                    Write(p,result);
                return;
            }
            if (op=="duel_start" || op=="duel_rl_start")
            {
                Write(p,(lab.arena || lab.pendingReset) ? Lab::Rejected("nagrand_active") : duel.Start(msg.at("roster").get<std::array<uint32,2>>(),op=="duel_rl_start",msg.value("half_distance",8.f)));
                return;
            }
            if (duel.stage && op=="reset")
            {
                Write(p,Lab::Rejected("duel_active"));
                return;
            }
            if (op=="hello")
            {
                char const* hash=std::getenv("NMPVP_LAB_BINARY_SHA");
                if (!hash || std::char_traits<char>::length(hash)!=64)
                {
                    Write(p,Lab::Rejected("missing_binary_identity"));
                    return;
                }
                Write(p,Json{{"ok",true},{"protocol",1},{"native",true},{"isolated",true},
                             {"build_sha256",hash},{"features",Features},{"actions",Actions},
                             {"supported_maps",Json::array({"nagrand"})}});
                return;
            }
            if (op=="reset")
            {
                auto guids=msg.at("roster").get<std::array<uint32,4>>();
                auto sorted=guids;
                std::sort(sorted.begin(),sorted.end());
                if (!sorted[0] || std::adjacent_find(sorted.begin(),sorted.end())!=sorted.end())
                {
                    Write(p,Lab::Rejected("invalid_roster"));
                    return;
                }
                if (lab.prepared && lab.guids!=guids)
                {
                    Write(p,Lab::Rejected("roster_cannot_change"));
                    return;
                }
                for (size_t i=0;i<guids.size();++i)
                    if (!Lab::Verify(Lab::Find(guids[i]),i))
                    {
                        Write(p,Lab::Rejected("dedicated_roster_not_online"));
                        return;
                    }
                lab.ExitOldArena();
                lab.guids=guids;
                lab.swapped=msg.value("swap",false);
                lab.identity=msg.at("identity");
                lab.episode=msg.at("episode").get<std::string>();
                lab.tick=0;
                lab.startAt=0;
                lab.waitAt=WorldTimer::getMSTime();
                lab.pendingReset=true;
                return;
            }
            if (op=="step" && lab.arena && msg.value("episode",std::string())==lab.episode &&
                msg.at("tick").get<uint32>()==lab.tick)
            {
                Json executed=Json::object();
                auto* bg=lab.arenaObject();
                for (size_t i=0;i<lab.guids.size();++i)
                {
                    std::string id=Roster[i].slot;
                    auto action=msg.at("actions").at(id).get<std::string>();
                    auto it=std::find(Actions.begin(),Actions.end(),action);
                    auto* actor=Lab::Find(lab.guids[i]);
                    if (!actor || !Lab::Verify(actor,i) || !bg || actor->GetBattleGround()!=bg
                        || it==Actions.end() || !lab.lastMask.at(id).at(size_t(it-Actions.begin())).get<bool>())
                    { executed[id]="rejected_state_changed"; continue; }
                    if (it==Actions.begin())
                    {
                        if (bg->GetStatus()==STATUS_IN_PROGRESS && i%2==0 && !actor->GetVictim())
                        {
                            // Enter the documented PvP strategy's target/attack path,
                            // not a training-only raw damage or synthetic reward.
                            actor->GetPlayerbotAI()->DoSpecificAction("attack enemy player",Event(),true);
                        }
                        executed[id]="applied";
                        continue;
                    }
                    if (bg->GetStatus()!=STATUS_IN_PROGRESS)
                    { executed[id]="not_executed"; continue; }
                    auto* ai=actor->GetPlayerbotAI();
                    executed[id]=ai->CanDoSpecificAction(action,true,true) &&
                        ai->DoSpecificAction(action,Event(),true) ? "applied":"rejected_state_changed";
                }
                ++lab.tick;
                Write(p,lab.Turn(false,executed));
                return;
            }
            Write(p,Lab::Rejected("unsupported_or_stale_operation"));
        }
        catch (std::exception const& error)
        {
            lab.pendingReset=false;
            // Never emit file contents or paths into game/chat logs.
            auto const* fsError=dynamic_cast<Fs::filesystem_error const*>(&error);
            auto const* jsonError=dynamic_cast<Json::exception const*>(&error);
            auto failure=Lab::Rejected("native_lab_operation_failed");
            failure["kind"]=fsError ? "filesystem" : jsonError ? "json" : "other";
            failure["code"]=fsError ? fsError->code().value() : jsonError ? jsonError->id : 0;
            failure["parity_step"]=duel.parity.next;
            try { if (!Fs::exists(p/"reply.json")) Write(p,failure); }
            catch (std::exception const&) {}
        }
    }
}
