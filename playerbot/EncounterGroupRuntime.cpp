#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/BotMovement.h"
#include "playerbot/MovementPlanningTick.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/EncounterPullCountdown.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/EncounterGroupPlan.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/encounters/gruul/gruul.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/EncounterSpreadRules.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/AiFactory.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "Chat/Chat.h"
#include <cmath>
#include <iomanip>
#include <sstream>
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Combat/ThreatManager.h"
#include "Util/Timer.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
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
        struct DutyNotices
        {
            ObjectGuid boss;
            uint32 checked = 0;
            std::map<unsigned,std::string> assigned;
        };
        struct ReadyState
        {
            ObjectGuid eyeTarget;
            std::pair<unsigned,unsigned> solarianReceivers;
            DutyNotices notices;
            ReadyDuties duties;
            lurker::Layout posts;
            std::shared_ptr<morogrim::State> tide;
            std::shared_ptr<vashj::State> lady;
            std::shared_ptr<karathress::State> council;
            ObjectGuid westGuardian;
            uint32 fishingRequested=0, fishingStarts=0, fishingDriver=0;
            std::vector<ReadyMember> roster;
            std::map<uint32,ObjectGuid> actors;
            std::uint64_t generation=0;
            uint32 checked=0,combatChecked=0;
            bool started=false,stale=false,notified=false;
            bool single=false,gruul=false,temporary=false,plannedPull=false;
            bool tenPlayerPlan=false;
            ObjectGuid releasedTarget, releasedOwner;
            uint32 releasedAt=0;
            std::string combatRejected;
        };
        std::map<Key,ReadyState> readyStates;
        std::uint64_t readyGeneration=0;

        Key Scope(Player* bot) { return {bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId()}; }
        bool Eligible(Player* bot)
        {
            return bot && bot->IsInWorld() && bot->GetMap() && bot->GetGroup()
                && !bot->IsBeingTeleported();
        }
        std::size_t ExpectedReadyMembers(Player* scope)
        {
            // Keep unavailable slots in the expected count. ReadyRoster must
            // still reject a missing member, never infer an observer from absence.
            auto const& slots=scope->GetGroup()->GetMemberSlots();
            return slots.size()-std::count_if(slots.begin(),slots.end(),[&](auto const& slot)
            {
                Player* p=scope->GetMap()->GetPlayer(slot.guid);
                return p && p->IsGameMaster();
            });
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
            out.mainTank=player->GetGroup()->GetMainTankGuid()==player->GetObjectGuid();
            out.subgroup=player->GetGroup()->GetMemberGroup(player->GetObjectGuid());
            auto const tabs=AiFactory::GetPlayerSpecTabs(player);
            for(unsigned i=0;i<3;++i)out.talents[i]=tabs.at(i);
            if(player->HasSpell(34477))out.abilities|=ReadyMisdirection;
            if(player->HasSpell(30449))out.abilities|=ReadySpellsteal;
            auto spec=out.human?playerbot::PlayerSpecialization(player):playerbot::GearSpecialization(player);
            if(spec)out.specialization=spec->key;
            return out;
        }
        std::vector<ReadyMember> ReadyRoster(Player* scope, bool pool = false)
        {
            std::vector<ReadyMember> result;
            for(auto const& slot:scope->GetGroup()->GetMemberSlots())
            {
                Player* player=scope->GetMap()->GetPlayer(slot.guid);
                if(!Eligible(player) || player->GetGroup()!=scope->GetGroup() || !player->GetSession()
                    || !player->IsInMap(scope))
                {
                    if (pool && (!player || Human(player))) continue;
                    return {};
                }
                if(!player->IsGameMaster())result.push_back(DescribeReadyMember(player));
            }
            std::sort(result.begin(),result.end(),[](auto const& a,auto const& b){return a.member.guid<b.member.guid;});
            return result;
        }
        Player* RaidSpeaker(Player* scope)
        {
            Player* speaker=scope;
            for(GroupReference* ref=scope->GetGroup()->GetFirstMember();ref;ref=ref->next())
                if(Player* p=ref->getSource();Eligible(p) && p->IsInMap(scope) && !Human(p)
                    && (speaker==scope || p->GetGUIDLow()<speaker->GetGUIDLow()))speaker=p;
            return speaker;
        }
        void WhisperDuty(Player* scope,unsigned guid,std::string const& text)
        {
            Player* member=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            if(!Eligible(member) || !Human(member) || !member->GetSession()
                || member->GetGroup()!=scope->GetGroup() || !member->IsInMap(scope))return;
            Player* speaker=RaidSpeaker(scope);
            if(!Human(speaker) && speaker->GetSession())
                speaker->Whisper(text,LANG_UNIVERSAL,member->GetObjectGuid());
        }
        // One snapshot per raid. Never call encounter logic or send chat under the group lock.
        void NotifyEyeDuties(Player* scope, Creature* readyBoss = nullptr)
        {
            if (scope->GetMapId()!=550 || !scope->GetGroup()->IsRaidGroup()) return;
            Key const key=Scope(scope);
            uint32 const now=WorldTimer::getMSTime();
            if (!readyBoss)
            {
                if (!scope->IsInCombat() || !scope->IsAlive() || scope->HasCharmer()) return;
                std::lock_guard<std::mutex> lock(mutex);
                auto& notices=readyStates[key].notices;
                if (notices.checked && WorldTimer::getMSTimeDiff(notices.checked,now)<1000) return;
                notices.checked=now;
            }
            bool hasRecipient=false;
            for (auto r=scope->GetGroup()->GetFirstMember(); r; r=r->next())
                if (Player* p=r->getSource(); Eligible(p) && Human(p) && !p->IsGameMaster() && p->IsInMap(scope))
                { hasRecipient=true; break; }
            if (!hasRecipient) return;
            Creature* boss=readyBoss;
            if (!boss)
            {
                auto* instance=dynamic_cast<ScriptedInstance*>(scope->GetInstanceData());
                if (!instance) return;
                for (uint32 entry:{19514u,19622u})
                    if (Creature* actor=instance->GetSingleCreatureFromStorage(entry,true);
                        actor && actor->IsInCombat() && actor->IsAlive()
                        && actor->getThreatManager().HasThreat(scope))
                    { boss=actor; break; }
            }
            if (!boss) return;
            std::map<unsigned,std::string> next;
            if (boss->GetEntry()==19514) alar::DescribeDuties(scope,boss,next);
            else if (boss->GetEntry()==19622) the_eye_kaelthas::DescribeDuties(scope,boss,next);
            if (next.empty()) return;
            std::map<unsigned,std::string> previous;
            {
                std::lock_guard<std::mutex> lock(mutex);
                auto& notices=readyStates[key].notices;
                if (!readyBoss && notices.boss==boss->GetObjectGuid()) previous.swap(notices.assigned);
                notices={boss->GetObjectGuid(),now,next};
            }
            std::string const prefix=std::string(boss->GetEntry()==19514 ? "【奥】" : "【凯尔萨斯】")
                +(readyBoss ? "就位分工：" : "当前分工：");
            for (auto const& [id,text]:next)
            {
                auto it=previous.find(id);
                if (it==previous.end() || it->second!=text) WhisperDuty(scope,id,prefix+text);
            }
            for (auto const& [id,text]:previous)
                if (!next.count(id))
                    if (Player* p=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
                        p && p->IsAlive() && !p->HasCharmer())
                        WhisperDuty(scope,id,prefix+"原职责已解除，按团长指挥行动。");
        }
        void RaidSay(Player* scope,std::string const& text)
        {
            // A manual ready check is announced by its requester, as in Magtheridon's briefing.
            Player* speaker=Human(scope)?scope:RaidSpeaker(scope);
            WorldPacket packet;
            ChatHandler::BuildChatPacket(packet,CHAT_MSG_RAID,text.c_str(),LANG_UNIVERSAL,CHAT_TAG_NONE,
                speaker->GetObjectGuid(),speaker->GetName());
            scope->GetGroup()->BroadcastPacket(packet,true);
        }
        std::string MemberName(Player* scope,unsigned guid)
        {
            Player* p=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            if (!p) return "离线队友";
            if (Human(p)) return p->GetName();
            auto const* spec = playerbot::GearSpecialization(p);
            return std::to_string(1 + p->GetSubGroup()) + "队" + (spec ? spec->name : "机器人");
        }
        // Only collect public duties during a manual check. Keep individual whispers separate.
        struct DutyBoard
        {
            std::vector<std::pair<std::string, std::map<std::string, unsigned>>> tasks;

            void Add(std::string const& label, std::string const& task)
            {
                for (auto& row : tasks)
                    if (row.first == task)
                    {
                        ++row.second[label];
                        return;
                    }
                tasks.push_back({task, {{label, 1}}});
            }

            void Publish(Player* scope, std::string line = {}) const
            {
                auto append = [&](std::string const& duty)
                {
                    if (!line.empty() && line.size() + duty.size() + 3 > 240)
                    {
                        RaidSay(scope, line);
                        line.clear();
                    }
                    if (!line.empty()) line += "　";
                    line += duty;
                };
                for (auto const& row : tasks)
                {
                    std::string labels;
                    for (auto const& who : row.second)
                    {
                        std::string label = who.first;
                        if (who.second > 1) label += "×" + std::to_string(who.second);
                        // Split on a member boundary, never inside a UTF-8 name or instruction.
                        if (!labels.empty() && labels.size() + label.size() + row.first.size() + 6 > 240)
                        {
                            append(labels + "：" + row.first);
                            labels.clear();
                        }
                        if (!labels.empty()) labels += "、";
                        labels += label;
                    }
                    if (!labels.empty()) append(labels + "：" + row.first);
                }
                if (!line.empty()) RaidSay(scope, line);
            }
        };

        unsigned AnnounceBotDuties(Player* scope)
        {
            Group* group = scope->GetGroup();
            unsigned present = 0, tanks = 0, healers = 0, damage = 0;
            bool hasMain = false;
            DutyBoard bots;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!Eligible(p) || p->IsGameMaster() || !p->GetSession() || !p->IsInMap(scope) || !p->IsAlive()) continue;
                auto const member = DescribeGroupMember(p);
                bool const main = member.tank && group->GetMainTankGuid() == p->GetObjectGuid();
                hasMain |= main;
                ++present;
                if (member.tank) ++tanks;
                else if (member.healer) ++healers;
                else ++damage;
                if (!Human(p))
                    bots.Add(MemberName(scope,member.guid), main ? "标记主坦" : member.tank ? "坦克"
                        : member.healer ? "治疗" : "输出");
            }
            if (!bots.tasks.empty())
            {
                bots.Publish(scope,"机器人分工（全团到场含真人 " + std::to_string(tanks) + "坦 "
                    + std::to_string(healers) + "治疗 " + std::to_string(damage) + "输出）");
            }
            if (!scope->GetMap()->IsRaid()) return tanks;
            std::string missing;
            if (!tanks) missing = "坦克";
            else if (!group->GetMainTankGuid().IsEmpty() && !hasMain) missing = "已标记的主坦";
            if (!healers) missing += missing.empty() ? "治疗" : "、治疗";
            if (!damage) missing += missing.empty() ? "输出" : "、输出";
            if (!missing.empty()) RaidSay(scope,"职责不全，缺少" + missing + "。请补齐后重新就位确认。");
            auto const expected = ExpectedReadyMembers(scope);
            if (present < expected)
                RaidSay(scope,std::to_string(expected - present) + "名团员未到位，请检查在线状态、副本和存活情况。");
            return tanks;
        }
        std::string ActorName(Player* scope,std::map<uint32,ObjectGuid> const& actors,uint32 entry)
        {
            auto const it=actors.find(entry);
            Creature* actor=it==actors.end()?nullptr:scope->GetMap()->GetCreature(it->second);
            if(!actor && entry==lurker::Boss && scope->GetMapId()==lurker::MapId)return "鱼斯拉";
            return actor?actor->GetName():std::to_string(entry);
        }
        void PublishReady(Player* scope,ReadyState const& state)
        {
            // [2026-12-11 站长口径] 五人本不刷屏：职责分配/意外开怪只在**团队**里播报，
            //   小队副本一律静默（服务器日志仍保留）。
            if (!scope || !scope->GetGroup() || !scope->GetGroup()->IsRaidGroup())
            {
                sLog.outDetail("[ENCOUNTER-GROUP] publish suppressed in party scope=%s temporary=%d",
                    scope && scope->GetName() ? scope->GetName() : "-", int(state.temporary));
                return;
            }
            auto const& plan=state.duties.plan;
            std::string const encounter=(state.single || state.gruul)?ActorName(scope,state.actors,plan.specs.front().encounterEntry):"莫加尔议会";
            DutyBoard duties;
            auto personal=[&](unsigned guid,std::string const& text)
            {
                if(state.temporary)
                {
                    WhisperDuty(scope,guid,"【"+encounter+"】临时分工："+text);
                    return;
                }
                duties.Add(MemberName(scope,guid),text);
                WhisperDuty(scope,guid,"【"+encounter+"】"+text);
            };
            char const* prefix=!state.temporary?"就位确认：":state.plannedPull?"正常开怪：":"意外开怪：";
            RaidSay(scope,prefix+encounter+"，全团"+std::to_string(plan.membership.size())
                +(state.temporary?"人，沿用本场临时分工。":"人，分工已确定。换人或调整小队后请重新确认。"));
            if(state.gruul)
            {
                RaidSay(scope,"全团进闸门后在入口空地等倒数。开战后远程尽量拉远，彼此间隔8码。避开落石，击飞落地先散开，碎裂后再归位。");
                if (!state.temporary)
                    for (auto const& seat : state.duties.gruulFormationSector)
                        duties.Add(MemberName(scope,seat.first),"站位第" + std::to_string(seat.second + 1) + "扇区");
                char const* tasks[]={"你是主坦。倒数结束接住格鲁尔，尽量保持在场地中央。",
                    "你是副坦。保持近战范围内第二仇恨，承受痛苦打击。","你是后备坦。主副坦倒下时接手。"};
                for(unsigned i=0;i<3;++i)if(state.duties.gruulTanks[i])
                    personal(state.duties.gruulTanks[i],std::string(tasks[i])+"开怪前取消拯救祝福。");
                for(auto const& heal:state.duties.gruulHealers)
                    personal(heal.first,heal.second?"请主刷"+MemberName(scope,heal.second)+"，有余力时支援另一坦。":"负责团刷，碎裂后优先救低血队友。");
                for(auto const& md:state.duties.misdirection)
                    personal(md.first,"请误导给"+MemberName(scope,md.second)+"，倒数结束再射击格鲁尔。");
                duties.Publish(scope);
                RaidSay(scope,"近战仇恨保持在副坦以下，远程保持在主坦以下。");
                return;
            }
            std::set<unsigned> tanks;
            for(auto const& owner:plan.owners)
            {
                auto const shared=plan.coOwners.find(owner.first);
                auto holders=shared==plan.coOwners.end()?std::set<unsigned>{owner.second}:shared->second;
                for(unsigned guid:holders)
                {
                    tanks.insert(guid);
                    std::string task="请接住"+ActorName(scope,state.actors,owner.first)+"。";
                    if(!state.single && owner.first==18832)task+="听团长指令先读条开怪，及时偷取法术护盾。";
                    if(!state.single && owner.first==18835)task+="等法师起手后在远处建立仇恨。";
                    if(!state.single && owner.first==18831)task+="背靠墙等猎人误导，让大王背对大团。";
                    personal(guid,task);
                }
            }
            for(auto const& m:state.roster)
                if(m.member.tank && tanks.insert(m.member.guid).second)
                    personal(m.member.guid,std::string("你是副坦，")
                        +(state.council?karathress::GuardDuty(*state.council,m.member.guid):"按Boss机制接怪并协助主坦。"));
            for(unsigned healer:plan.healers)
            {
                if (state.council)
                {
                    unsigned patient=karathress::OpeningPatient(*state.council,healer);
                    personal(healer,(patient?"起手主刷"+MemberName(scope,patient)+"。":"团刷，优先补灾难之箭。"));
                    continue;
                }
                if (state.tenPlayerPlan)
                {
                    personal(healer,"按血线补位，优先救急。");
                    continue;
                }
                std::set<unsigned> patients;
                if(state.single)patients=tanks;
                for(uint32 entry:plan.specs[plan.membership.at(healer)].targets)
                {
                    patients.insert(plan.owners.at(entry));
                    auto const co=plan.coOwners.find(entry);
                    if(co!=plan.coOwners.end())patients.insert(co->second.begin(),co->second.end());
                }
                std::string line="请主刷";
                for(unsigned patient:patients)line+=MemberName(scope,patient)+" ";
                auto const mage=plan.owners.find(18832);
                if(mage!=plan.owners.end() && patients.count(mage->second))line+="，法师坦时刻满血";
                personal(healer,line+"。");
            }
            for(auto const& md:state.duties.misdirection)
            {
                std::string target;
                for(uint32 entry:{18831u,18834u,18836u})
                    if(plan.owners.count(entry) && plan.owners.at(entry)==md.second)
                    {target=ActorName(scope,state.actors,entry);break;}
                personal(md.first,"请误导给"+MemberName(scope,md.second)+"，等法师起手成功后射击"+target+"。");
            }
            if (state.single) duties.Publish(scope);
            if (state.lady)
            {
                RaidSay(scope,"瓦斯琪：静电跑外圈。护盾阶段分区清元素，污染核心传给中继和发生器旁队员。破盾后避毒集火首领。");
                return;
            }
            if (state.council)
            {
                RaidSay(scope,"主坦兼拉猎人及其宠物。盗贼跟副熊打断治疗波。其余输出优先飞火图腾，再打猎人→萨满→卡莉蒂丝→深水领主。避开旋风。");
                return;
            }
            for(unsigned g=0;g<plan.specs.size();++g)
            {
                std::string targets;
                for(uint32 entry:plan.specs[g].targets)targets+=(targets.empty()?"":"→")+ActorName(scope,state.actors,entry);
                if(targets.empty())continue;
                if(state.single)RaidSay(scope,"集火顺序："+targets+"。");
                else for(unsigned guid:plan.assignment.membersPerGroup[g])
                    if(!plan.healers.count(guid) && !tanks.count(guid))
                        personal(guid,"开怪后请按顺序攻击："+targets+"。");
            }
            if(!state.single) duties.Publish(scope);
            if(!state.single)RaidSay(scope,"坦克取消拯救祝福；近战及猎人宠物禁攻法师和萨满Boss；盲眼先破盾再打断群疗，术士保持语言诅咒。");
            if(!state.duties.automatic)
                RaidSay(scope,"本次有真人承担起手施法：请按分工手动开怪，bot沿用锁定职责协作；不自动操控真人。");
        }
        void RefreshReady(Player* scope,ReadyState& state)
        {
            if(!state.duties.plan.valid || state.stale)return;
            // The raid can lose all threat briefly between tank deaths and
            // reacquisition. Keep the locked Gruul duties until the native encounter ends.
            if(state.gruul && state.started && gruul::EncounterInProgress(scope))return;
            if(!state.posts.empty() && state.started)
            {
                state.stale=lurker::Ended(scope);
                return;
            }
            uint32 const now=WorldTimer::getMSTime();
            if(!state.started && (!state.checked || WorldTimer::getMSTimeDiff(state.checked,now)>=250))
            {
                state.checked=now?now:1;
                state.stale=!SameReadyRoster(state.roster,ReadyRoster(scope,!state.posts.empty()));
                for(auto const& actor:state.actors)
                    if(Creature* p=scope->GetMap()->GetCreature(actor.second);!p || !p->IsAlive())state.stale=true;
            }
            if(state.single || state.gruul || state.temporary)
            {
                bool engaged=false,observed=false;
                for(auto const& actor:state.actors)
                    if(Creature* boss=scope->GetMap()->GetCreature(actor.second))
                    {observed=true;engaged|=partypos::EngagedByParty(scope,boss);}
                if(engaged)state.started=true;
                else if(observed && state.started)state.stale=true;
            }
        }
        // Unroll the two rings onto two rows along the doorway (+50 degrees).
        // Opposite seats must not collapse onto one lateral projection.
        spread::Point MaidenPost(Player* member, Creature* boss, float dx, float dy, bool inner)
        {
            float const c=std::cos(50.f*M_PI_F/180.f),s=std::sin(50.f*M_PI_F/180.f);
            float const side=7.f*std::atan2(dy*c-dx*s,dx*c+dy*s)/M_PI_F;
            float const depth=boss->GetAttackDistance(member)+4.f+(inner?0.f:3.f);
            return {boss->GetPositionX()+c*depth-s*side,boss->GetPositionY()+s*depth+c*side,boss->GetPositionZ()};
        }

        void AssignMaiden(Player* scope, Creature* boss, ReadyState const& state)
        {
            if (!boss || scope->GetMapId()!=532 || boss->GetEntry()!=16457) return;
            Player* driver=RaidSpeaker(scope);
            if (Human(driver)) return;
            if (!spread::BeginPull(driver,boss,0))
            {
                RaidSay(scope,"贞洁圣女站位分配失败，请检查阵容和场地后重新确认。");
                return;
            }
            auto team=spread::FindTeam(driver);
            if (!team) return;
            std::map<uint32,spread::Point> seats;
            spread::Point center;
            {
                std::lock_guard<std::mutex> lock(team->mutex);
                auto& plan=team->plan;
                if (plan.gate.scope.boss!=boss->GetObjectGuid().GetRawValue() || !plan.profile.layout.slotFirst) return;
                if (!state.started) plan.readyGeneration=state.generation;
                seats=plan.slots;
                center=plan.anchor;
            }
            for (auto const& [guid,seat]:seats)
            {
                Player* member=scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
                if (!member || !Human(member)) continue;
                float const dx=seat.x-center.x,dy=seat.y-center.y;
                int const half=(24-int(std::lround(std::atan2(dy,dx)*12.f/M_PI_F)))%24;
                std::string const clock=std::to_string(half<2?12:half/2)+(half%2?"点半":"点");
                std::string line="【贞洁圣女】";
                bool const inner=spread::EncounterLayout(532,16457).IsInner(partypos::RoleOf(member,boss));
                if (!state.started)
                {
                    auto const post=MaidenPost(member,boss,dx,dy,inner);
                    line+=inner?"入口前排":"入口后排";
                    line+="等开怪，距首领约"+std::to_string(std::lround(boss->GetDistance2d(post.x,post.y,DIST_CALC_NONE)))+"码。";
                }
                line+="战斗站位以首领为中心，小地图北为12点，你在";
                line+=inner?"内圈":"外圈";
                WhisperDuty(scope,guid,line+clock+"方向，约"+std::to_string(std::lround(std::hypot(dx,dy)))+"码。");
            }
        }

        void EnsureCombatReady(Player* scope)
        {
            if(!Eligible(scope) || !scope->GetMap()->IsDungeon())return;
            Key const key=Scope(scope);
            uint32 const now=WorldTimer::getMSTime();
            std::uint64_t previous=0;
            std::map<uint32,ObjectGuid> known;
            {
                std::lock_guard<std::mutex> lock(mutex);
                ReadyState& state=readyStates[key];
                RefreshReady(scope,state);
                if(state.duties.plan.valid && !state.stale && state.started)return;
                // One probe per raid, including absent/idle Bosses and rejected
                // compositions. Individual bot ticks cannot multiply the work.
                if(state.combatChecked && WorldTimer::getMSTimeDiff(state.combatChecked,now)<250)return;
                state.combatChecked=now?now:1;
                previous=state.generation;
                known=state.actors;
            }
            partypos::EnsureRegisteredBosses();
            auto engagedBoss=[&](Unit* unit)
            {return partypos::EngagedByParty(scope,unit) && partypos::IsBossLike(unit);};
            Creature* boss=nullptr;
            // Follow this raid's live targets first, then reuse the shared
            // bounded hostile-grid query. Selection is not a combat signal.
            for(auto const& actor:known)
                if(Creature* p=scope->GetMap()->GetCreature(actor.second);engagedBoss(p)){boss=p;break;}
            if(!boss)
                for(GroupReference* ref=scope->GetGroup()->GetFirstMember();ref;ref=ref->next())
                    if(Player* member=ref->getSource();Eligible(member) && member->IsInMap(scope))
                        if(Unit* p=member->GetVictim();engagedBoss(p)){boss=static_cast<Creature*>(p);break;}
            if(!boss)
                for(Unit* p:partypos::ScanHostiles(scope,120.0f))
                    if(engagedBoss(p)){boss=static_cast<Creature*>(p);break;}
            if(!boss)return;

            {
                std::lock_guard<std::mutex> lock(mutex);
                ReadyState& state=readyStates[key];
                if(!state.posts.empty() && !state.stale && boss->GetEntry()==lurker::Boss)
                    state.actors.emplace(lurker::Boss,boss->GetObjectGuid());
                auto const actor=state.actors.find(boss->GetEntry());
                if(state.duties.plan.valid && !state.stale && actor!=state.actors.end()
                    && actor->second==boss->GetObjectGuid())
                {state.started=true;return;}
            }

            ReadyState next;
            next.gruul=scope->GetMapId()==565 && boss->GetEntry()==19044;
            next.temporary=next.started=true;
            next.roster=ReadyRoster(scope);
            // Deaths at the pull do not change the agreed role pool. Reuse the
            // same planner as ready check, without combat gear swaps or a countdown.
            if(next.gruul)next.duties=BuildGruulReadyDuties(next.roster);
            else
            {
                auto specs=scope->GetMapId()==565?spread::EncounterGroups(565,18831)
                    :std::vector<spread::EncounterGroupSpec>{};
                bool council=boss->GetEntry()==18831;
                for(auto const& spec:specs)
                    council|=std::find(spec.targets.begin(),spec.targets.end(),boss->GetEntry())!=spec.targets.end();
                if(!specs.empty() && council)
                {
                    next.duties=BuildReadyDuties(specs,next.roster);
                    std::set<uint32> entries{18831};
                    for(auto const& spec:specs)entries.insert(spec.targets.begin(),spec.targets.end());
                    for(uint32 entry:entries)
                        if(Creature* actor=GetClosestCreatureWithEntry(boss,entry,120.0f))
                            next.actors.emplace(entry,actor->GetObjectGuid());
                    if(next.actors.size()!=entries.size())
                    {next.duties.plan.valid=false;next.duties.error="Boss或助手不齐，不能锁定本次职责。";}
                }
                else
                {
                    next.single=true;
                    spread::EncounterGroupSpec spec;
                    spec.map=scope->GetMapId();spec.encounterEntry=boss->GetEntry();
                    spec.name="raid";spec.targets={boss->GetEntry()};
                    next.duties=BuildRaidReadyDuties(spec,next.roster);
                }
            }
            if(!next.duties.plan.valid)
            {
                std::lock_guard<std::mutex> lock(mutex);
                ReadyState& state=readyStates[key];
                if(state.generation==previous && state.combatRejected!=next.duties.error)
                {
                    state.combatRejected=next.duties.error;
                    sLog.outError("[ENCOUNTER-COMBAT-PLAN] map=%u instance=%u raid=%u encounter=%u phase=rejected reason=%s",
                        scope->GetMapId(),scope->GetInstanceId(),scope->GetGroup()->GetId(),boss->GetEntry(),next.duties.error.c_str());
                }
                return;
            }
            next.actors.emplace(boss->GetEntry(),boss->GetObjectGuid());
            {
                std::lock_guard<std::mutex> lock(mutex);
                // A native ready request or another update may have published a
                // newer generation while we were describing the roster.
                ReadyState const& current=readyStates[key];
                if(current.generation!=previous)return;
                // A 25-player raid may first bind duties in combat even after a normal countdown.
                next.plannedPull=current.releasedTarget==boss->GetObjectGuid()
                    && WorldTimer::getMSTimeDiff(current.releasedAt,now)<30000;
                next.generation=++readyGeneration;
                readyStates[key]=next;
                states.erase(key);
            }
            // Bind outside the ready mutex: Gruul's role lookup reads ReadyPlan.
            spread::ResetPlan(scope);
            if(next.gruul)gruul::Bind(scope,boss,next.duties,next.roster,next.generation,false);
            sLog.outString("[ENCOUNTER-COMBAT-PLAN] map=%u instance=%u raid=%u encounter=%u phase=temporary generation=%llu members=%u",
                scope->GetMapId(),scope->GetInstanceId(),scope->GetGroup()->GetId(),
                boss->GetEntry(),static_cast<unsigned long long>(next.generation),unsigned(next.roster.size()));
            PublishReady(scope,next);
            AssignMaiden(scope,boss,next);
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
        // Called under the ready-state mutex. Single-Boss duties must also
        // reach tank admission when there is no configured encounter runtime.
        Player* SingleReadyOwner(Player* bot,Unit* target,bool* canAssist = nullptr)
        {
            if(!Eligible(bot) || !target || !target->IsInMap(bot))return nullptr;
            auto it=readyStates.find(Scope(bot));
            if(it==readyStates.end() || !it->second.single)return nullptr;
            ReadyState& state=it->second;
            RefreshReady(bot,state);
            if(state.stale || !state.duties.plan.valid
                || !state.duties.plan.membership.count(bot->GetGUIDLow()))return nullptr;
            auto const actor=state.actors.find(target->GetEntry());
            auto const assigned=state.duties.plan.owners.find(target->GetEntry());
            if(actor==state.actors.end() || actor->second!=target->GetObjectGuid()
                || assigned==state.duties.plan.owners.end())return nullptr;
            // A single opening assignment does not reserve attacks after contact.
            // Only use the locked roster here; live role queries may re-enter this mutex.
            bool const lady = state.lady && target->GetEntry() == vashj::Boss;
            if (state.started && (lady || (canAssist && state.actors.size() == 1 && state.posts.empty()
                    && !state.gruul && !state.tide && !state.lady && !state.council))
                && target->IsAlive() && target->IsInCombat() && target->GetVictim())
            {
                auto rosterTank = [&](uint32 id) {
                    auto const member = std::lower_bound(state.roster.begin(), state.roster.end(), id,
                        [](ReadyMember const& row, uint32 guid) { return row.member.guid < guid; });
                    return member != state.roster.end() && member->member.guid == id && member->member.tank;
                };
                if (canAssist && bot->IsAlive() && bot->IsInCombat()
                    && (lady ? !bot->HasCharmer() : assigned->second != bot->GetGUIDLow()))
                    *canAssist = rosterTank(bot->GetGUIDLow());
                // Grounding swaps change who holds Vashj. Assisting is not a taunt order.
                if (lady && target->GetVictim()->GetTypeId() == TYPEID_PLAYER)
                {
                    Player* holder = static_cast<Player*>(target->GetVictim());
                    if (Eligible(holder) && holder->IsAlive() && !holder->HasCharmer()
                        && holder->GetGroup() == bot->GetGroup() && rosterTank(holder->GetGUIDLow()))
                        return holder;
                }
            }
            Player* owner=bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,assigned->second));
            return Eligible(owner) && owner->IsAlive() && owner->IsInMap(bot)
                && owner->GetGroup()==bot->GetGroup()?owner:nullptr;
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

    namespace
    {
        Creature* OpeningInRoom(Player* requester)
        {
            Creature* selected = requester->GetMap()->GetCreature(requester->GetSelectionGuid());
            if (selected)
            {
                switch (selected->GetEntry())
                {
                    case 19514: case 19516: case 18805: return selected;
                    default: return nullptr;
                }
            }
            // Only resolve a missing selection from inside the corresponding room.
            if (requester->IsWithinDist2d(333.f, 0.f, 90.f))
            {
                auto* instance = dynamic_cast<ScriptedInstance*>(requester->GetInstanceData());
                return instance ? instance->GetSingleCreatureFromStorage(19514, true) : nullptr;
            }
            if (requester->IsWithinDist2d(424.f, 403.f, 75.f))
                return GetClosestCreatureWithEntry(requester, 19516, 80.f);
            if (requester->IsWithinDist2d(433.f, -373.f, 70.f))
                return GetClosestCreatureWithEntry(requester, 18805, 75.f);
            return nullptr;
        }

        Creature* StagingTarget(Player* member)
        {
            if ((member->GetMapId() != 550 && member->GetMapId() != 532) || member->IsInCombat() || Human(member)
                || !member->GetPlayerbotAI() || !member->GetPlayerbotAI()->IsRaidReadyHolding()) return nullptr;
            ObjectGuid guid;
            {
                std::lock_guard<std::mutex> lock(mutex);
                auto const it = readyStates.find(Scope(member));
                if (it == readyStates.end()) return nullptr;
                if (member->GetMapId()==532)
                {
                    auto& state=it->second;
                    auto const actor=state.actors.find(16457);
                    if (actor==state.actors.end() || !state.duties.plan.valid) return nullptr;
                    RefreshReady(member,state);
                    if (state.stale || state.started) return nullptr;
                    guid=actor->second;
                }
                else guid = it->second.eyeTarget;
            }
            Creature* boss = guid ? member->GetMap()->GetCreature(guid) : nullptr;
            return boss && boss->IsAlive() && !boss->IsInCombat() ? boss : nullptr;
        }

        bool AtRaidPost(Player* member, Creature* boss, bool move)
        {
            auto& motion = *member->GetMotionMaster();
            // A point move can temporarily cover a follow generator. Remove
            // that order before staging so it cannot resume on arrival.
            auto stop = [&]()
            {
                MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
                return botmove::Stop(member);
            };
            if (move && motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE && !stop()) return false;
            auto arrived = [&]()
            {
                // Clear a remaining route before acknowledging the post. A
                // distance-only check must never issue movement commands.
                if (!move) return true;
                auto const type = motion.GetCurrentMovementGeneratorType();
                if (type == FOLLOW_MOTION_TYPE || type == POINT_MOTION_TYPE)
                {
                    // Stop updates the spline position. It can be outside the
                    // post even though the pre-stop position passed. Recheck
                    // on the next ready tick before sending a final reply.
                    stop();
                    return false;
                }
                return type == IDLE_MOTION_TYPE && !member->IsMoving();
            };
            if (boss->GetEntry() == 19514) return alar::ReadyForCheck(member, boss, move) && arrived();
            bool const tank = PlayerbotAI::IsTank(member);
            // Stage on the entrance side, outside aggro. Combat posts take over on engagement.
            spread::Point post;
            std::function<bool(Movement::PointsArray const&)> admit;
            if (boss->GetEntry()==16457)
            {
                auto team=spread::FindTeam(member);
                if (!team) return false;
                spread::Point seat,center;
                {
                    std::lock_guard<std::mutex> lock(team->mutex);
                    auto const& plan=team->plan;
                    auto const it=plan.slots.find(member->GetGUIDLow());
                    if (!plan.readyGeneration || plan.gate.scope.boss!=boss->GetObjectGuid().GetRawValue()
                        || it==plan.slots.end()) return false;
                    seat=it->second;
                    center=plan.anchor;
                }
                bool const inner=spread::EncounterLayout(532,16457).IsInner(partypos::RoleOf(member,boss));
                post=MaidenPost(member,boss,seat.x-center.x,seat.y-center.y,inner);
            }
            else if (boss->GetEntry() == 18805)
            {
                // Stay on the approach side. Fixed north posts cut across the
                // detection circle when the raid comes from the west.
                float const radius = boss->GetAttackDistance(member) + (tank ? 4.f : 8.f);
                post = spread::InnerRingPoint(spread::At(boss), radius, boss->GetAngle(member), 0, 1);
                post.z += 3.f;
            }
            else
            {
                post = void_reaver::OpeningPost(member, boss);
                post.z += 3.f; // Project the raised rim from above.
            }
            if (boss->GetEntry() == 16457 || boss->GetEntry() == 18805)
            {
                pullback::Point const origin{boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()};
                float const safe=boss->GetAttackDistance(member)+2.f;
                admit=[origin,safe](Movement::PointsArray const& path)
                {
                    for (size_t i=1;i<path.size();++i)
                    {
                        auto const& a=path[i-1]; auto const& b=path[i];
                        if (pullback::SegmentDistance(origin,{a.x,a.y,origin.z},{b.x,b.y,origin.z})<safe) return false;
                    }
                    return true;
                };
            }
            if (!partypos::SafeFromHazards(member, post.x, post.y)) return false;
            float const tolerance=admit?0.8f:1.5f;
            if (partypos::ReachedPoint2d(member, post.x, post.y, tolerance)) return arrived();
            if (move && movementplanning::Frame::Allowed() && member->GetPlayerbotAI()->CanMove()
                && !member->IsNonMeleeSpellCasted(false, false, true) && !member->GetPlayerbotAI()->IsJumping()
                && !(motion.OwnsBotMovement(MovementOwner::BossMechanic) && member->IsMoving())
                && partypos::TerrainOK(member->GetMap(), post.z, post.x, post.y, post.z))
            {
                MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
                encounterposition::MoveToPoint(member, post, admit, nullptr, tolerance, false, nullptr,
                    spread::RouteEnd::Advance, nullptr, !admit);
            }
            return false;
        }
    }

    void OnReadyCheck(Player* requester, bool nativeScenario)
    {
        if(!Eligible(requester) || (!Human(requester) && !(nativeScenario && sPlayerbotAIConfig.simMode))
            || !requester->GetGroup()->IsRaidGroup())return;
        Group* group=requester->GetGroup();
        if(!group->IsLeader(requester->GetObjectGuid()) && !group->IsAssistant(requester->GetObjectGuid()))return;
        bool const pool = lurker::AtPool(requester);
        for(GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
            if(Player* p=ref->getSource();p && !(pool && Human(p)) && p->IsInCombat())
            {RaidSay(requester,"战斗中保持本次职责，就位确认不重新分工。");return;}
        // The role-dependent loadout reads ReadyPlan, so refresh only after the
        // new duties are stored and the ready-state mutex has been released.
        auto refreshGear=[&]()
        {
            for(GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
                if(Player* member=ref->getSource();Eligible(member) && member->IsInMap(requester) && !Human(member))
                {
                    // Gear maintenance retries once the bot can safely equip.
                    if(playerbot::IsFixedGearUpdateTemporarilyBlocked(member))continue;
                    std::string error;
                    playerbot::UpdateFixedBotGear(member,error);
                    if(!error.empty())RaidSay(requester,MemberName(requester,member->GetGUIDLow())+"换装未完成："+error);
                }
        };
        unsigned const presentTanks = AnnounceBotDuties(requester);
        if (requester->GetMapId() == 550)
        {
            Creature* selected = OpeningInRoom(requester);
            if (selected && (!selected->IsAlive() || selected->IsInCombat())) selected = nullptr;
            auto const receivers = selected && selected->GetEntry() == 18805
                ? solarian::ChooseReceivers(requester) : std::pair<unsigned,unsigned>{};
            {
                std::lock_guard<std::mutex> lock(mutex);
                auto& state = readyStates[Scope(requester)];
                state.eyeTarget = selected ? selected->GetObjectGuid() : ObjectGuid();
                state.solarianReceivers = receivers;
            }
            if (selected && selected->GetEntry()==19514) NotifyEyeDuties(requester,selected);
            if (!selected)
                if (auto* instance=dynamic_cast<ScriptedInstance*>(requester->GetInstanceData()))
                    if (Creature* prince=instance->GetSingleCreatureFromStorage(19622,true);
                        prince && prince->IsAlive() && !prince->IsInCombat()
                        && (requester->GetSelectionGuid()==prince->GetObjectGuid()
                            || requester->IsWithinDistInMap(prince,120.f)))
                        NotifyEyeDuties(requester,prince);
            if (selected && selected->GetEntry() != 18805)
            {
                refreshGear();
                if (selected->GetEntry() == 19514 && presentTanks < 3)
                    RaidSay(requester, "奥的职责不全。一号台、二号台和余烬各需一名坦克，还缺"
                        + std::to_string(3 - presentTanks) + "人。");
                RaidSay(requester, selected->GetEntry() == 19514
                    ? "主坦一号台远程开怪，副坦二号台，余烬坦留在底层，远程和治疗下层接应。"
                    : "坦克沿中轴接怪带到场心，近战贴首领，治疗和远程拉开至射程外沿躲奥术球。");
                return;
            }
            if (selected)
            {
                refreshGear();
                std::string const brief = solarian::ReadyBrief(requester);
                if (!brief.empty())
                {
                    RaidSay(requester, brief);
                    RaidSay(requester, "远程和治疗集中，首领消失时近战归队。中了星术师之怒去奥抗位交接，传出后立即归队。");
                }
                return;
            }
        }
        if(requester->GetMapId()==magtheridon::MapId)
        {
            refreshGear();
            magtheridon::ReadyCheck(requester,ReadyRoster(requester),WhisperDuty,MemberName);
            return;
        }
        auto const hydrossRoles = hydross::OnReadyCheck(requester);
        leotheras::OnReadyCheck(requester);
        if(requester->GetMapId()==lurker::MapId)
        {
            if(pool)
            {
                ReadyState next;
                next.single=true;
                next.roster=ReadyRoster(requester,true);
                spread::EncounterGroupSpec spec;
                spec.map=lurker::MapId;spec.encounterEntry=lurker::Boss;
                spec.name="raid";spec.targets={lurker::Boss};
                auto dutiesRoster = next.roster;
                lurker::PreferMeleeTank(dutiesRoster);
                next.duties=BuildRaidReadyDuties(spec,std::move(dutiesRoster));
                if(next.duties.plan.valid)
                {
                    next.posts=lurker::Assign(requester,next.roster,next.duties.plan.owners.at(lurker::Boss));
                    if(next.posts.empty())
                    {next.duties.plan.valid=false;next.duties.error="请确认参战机器人存活并进入鱼斯拉场地。";}
                }
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    next.generation=++readyGeneration;
                    readyStates[Scope(requester)]=next;
                    states.erase(Scope(requester));
                }
                spread::ResetPlan(requester);
                refreshGear();
                if(next.duties.plan.valid)
                {
                    PublishReady(requester,next);
                    unsigned anglers = 0;
                    for (auto const& seat : next.posts)
                        if (Player* p = requester->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,seat.first));
                            p && !Human(p) && lurker::FishingSpell(p,seat.second)) ++anglers;
                    if (anglers)
                        RaidSay(requester,"鱼斯拉有" + std::to_string(anglers)
                            + "名内环机器人钓手。团长或助理请在鱼池35码内取消首领目标，团队频道发送 pull。倒数后自动抛竿，真人自行站位。");
                    else
                        RaidSay(requester,"鱼斯拉没有符合条件的内环机器人钓手。请安排会钓鱼的非坦克机器人，或由真人手动钓鱼。");
                }
                else RaidSay(requester,"鱼斯拉职责未锁定："+next.duties.error);
                return;
            }
            std::lock_guard<std::mutex> lock(mutex);
            auto it=readyStates.find(Scope(requester));
            if(it!=readyStates.end() && !it->second.posts.empty())readyStates.erase(it);
        }
        if (hydrossRoles)
        {
            refreshGear();
            auto const& roles = *hydrossRoles;
            if (roles.ice && roles.nature && roles.adds)
            {
                RaidSay(requester,"海度丝分工，冰抗坦 " + MemberName(requester,roles.ice->GetGUIDLow())
                    + "，自然抗坦 " + MemberName(requester,roles.nature->GetGUIDLow())
                    + "，水元素坦 " + MemberName(requester,roles.adds->GetGUIDLow()) + "。开怪后分散，换相先等坦克接稳。");
                WhisperDuty(requester,roles.ice->GetGUIDLow(),"【海度丝】你是冰抗坦。倒数结束后接首领，每次转回冰霜形态时重新接手。");
                WhisperDuty(requester,roles.nature->GetGUIDLow(),"【海度丝】你是自然抗坦。首领变成自然形态时立即接手。");
                WhisperDuty(requester,roles.adds->GetGUIDLow(),"【海度丝】每次换相请接住新刷的水元素，聚在一起让队友清理。");
            }
            else
                RaidSay(requester,"海度丝职责未锁定。请确认三名坦克都存活并已进入场地，再发起就位确认。");
            return;
        }
        Creature* const requestedBoss=requester->GetMap()->GetCreature(requester->GetSelectionGuid());
        bool const tide=requester->GetMapId()==morogrim::Map && requestedBoss && requestedBoss->GetEntry()==morogrim::Boss;
        bool const council=requester->GetMapId()==karathress::Map && requestedBoss && requestedBoss->GetEntry()==karathress::Boss;
        bool const lady=requester->GetMapId()==vashj::MapId && requestedBoss && requestedBoss->GetEntry()==vashj::Boss;
        bool const ten=requester->GetMapId()!=565;
        bool const tenPlayerPlan=ten && !tide && !council && !lady;
        auto const expected=ExpectedReadyMembers(requester);
        if(tenPlayerPlan && expected!=10)
        {
            refreshGear();
            if(requester->GetMap()->IsRaid() && requester->GetMap()->GetMaxPlayers()==10)
                RaidSay(requester,"职责未锁定，十人团需要10名参战团员，当前" + std::to_string(expected) + "人。");
            return;
        }
        (void)spread::Profiles();
        ReadyState next;
        next.single=ten;
        next.tenPlayerPlan=tenPlayerPlan;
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
                selected=nightbane::TerraceBoss(requester);
            if(!selected && !ambiguousPending)
            {
                Creature* unique=nullptr;bool ambiguous=false;
                for(Unit* unit:partypos::ScanHostiles(requester,80.0f))
                    if(unit->GetTypeId()==TYPEID_UNIT && isBoss(unit))
                    {if(unique)ambiguous=true;else unique=static_cast<Creature*>(unit);}
                if(!ambiguous)selected=unique;
            }
        }
        std::set<uint32> entries{18831};
        for(auto const& spec:specs)entries.insert(spec.targets.begin(),spec.targets.end());
        if(ten || next.gruul){entries.clear();if(selected)entries.insert(selected->GetEntry());}
        if(!selected || !selected->IsAlive() || !entries.count(selected->GetEntry()))
            next.duties.error=ten?"无法唯一识别当前Boss，请选中Boss后再次发起就位确认。"
                :"请选择莫加尔、助手或格鲁尔，再次发起就位确认以锁定职责。";
        else if(next.roster.size()!=expected)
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
                    if (tide || council || lady)
                    {
                        auto roster=next.roster;
                        if (std::none_of(roster.begin(),roster.end(),[](auto const& r){return r.member.tank && r.mainTank;}))
                            for (auto& r:roster)
                                if (r.member.tank && r.member.classId==(council ? CLASS_PALADIN : CLASS_DRUID))
                                {r.mainTank=true;break;}
                        next.duties=BuildRaidReadyDuties(spec,roster);
                        if (next.duties.plan.valid)
                        {
                            unsigned main=next.duties.plan.owners.at(selected->GetEntry());
                            if (lady) next.lady=vashj::Bind(selected,main,roster);
                            else if (tide) next.tide=morogrim::Bind(selected,main,roster);
                            else if (!(next.council=karathress::Bind(selected,main,roster)))
                            {
                                next.duties.plan.valid=false;
                                next.duties.error="深水领主需要三名坦克和三名存活的护卫。";
                            }
                        }
                    }
                    else next.duties=BuildTenReadyDuties(spec,next.roster);
                }
                else if(next.gruul)next.duties=BuildGruulReadyDuties(next.roster);
                else next.duties=BuildReadyDuties(specs,next.roster);
            }
            // A bouncing shield can engage a guard before Karathress himself.
            // Recognize every locked GUID without changing the manual pull target.
            if(next.council)
                entries.insert({karathress::Shaman,karathress::Hunter,karathress::Priest});
            for(uint32 entry:entries)
            {
                Creature* actor=next.council?karathress::BoundActor(*next.council,requester,entry):
                    (ten || next.gruul)?selected:GetClosestCreatureWithEntry(requester,entry,120.0f);
                if(actor && actor->IsInWorld() && actor->IsAlive() && !actor->IsInCombat() && actor->IsInMap(requester))
                    next.actors.emplace(entry,actor->GetObjectGuid());
            }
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
            if(next.gruul)gruul::Bind(requester,selected,next.duties,next.roster,next.generation,true);
            PublishReady(requester,next);
            AssignMaiden(requester,selected,next);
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
        if(found==readyStates.end() || !(found->second.single || found->second.gruul))return false;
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
        if(magtheridon::Handles(boss))return magtheridon::ReadyToPull(scope,boss);
        if(scope->GetMapId()==532 && boss->GetEntry()==17225 && !nightbane::FormationReady(scope))return false;
        if(scope->GetMapId()==565 && boss->GetEntry()==19044)
        {
            Plan plan;return ReadyPlan(scope,plan,nullptr,nullptr,nullptr,true) && plan.owners.count(19044)
                && encountercombat::EntranceReady(scope,boss) && gruul::FormationReady(scope);
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto const it=readyStates.find(Scope(scope));
            if(it==readyStates.end() || !it->second.single)return true;
            auto const actor=it->second.actors.find(boss->GetEntry());
            if(it->second.duties.plan.valid && (actor==it->second.actors.end()
                || actor->second!=boss->GetObjectGuid()))return true;
        }
        Plan plan;
        return ReadyPlan(scope,plan,nullptr,nullptr,nullptr,true);
    }
    bool BeginLurkerFishing(Player* bot, Player* requester)
    {
        if (!Eligible(bot) || !Eligible(requester) || bot->GetGroup()!=requester->GetGroup()
            || !bot->IsInMap(requester) || !lurker::AtPool(requester)) return false;
        Group* group=bot->GetGroup();
        if (!group->IsLeader(requester->GetObjectGuid()) && !group->IsAssistant(requester->GetObjectGuid())) return false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto raid=readyStates.find(Scope(bot));
            if (raid==readyStates.end() || raid->second.posts.empty() || raid->second.started || raid->second.stale) return false;
            auto& state=raid->second;
            auto seat=state.posts.find(bot->GetGUIDLow());
            if (seat==state.posts.end() || Human(bot) || !bot->IsAlive() || state.fishingRequested) return true;
            // The first receiving bot owns the shared clock, even with a human main tank.
            state.fishingDriver=bot->GetGUIDLow();
            state.fishingRequested=WorldTimer::getMSTime();
        }
        RaidSay(bot,"鱼斯拉起手，整备完成后倒数，内环钓手一起抛竿。");
        return true;
    }

    bool LurkerPost(Player* bot, lurker::Post& post, Creature*& boss)
    {
        if (!Eligible(bot) || bot->GetMapId()!=lurker::MapId) return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto raid=readyStates.find(Scope(bot));
        if (raid==readyStates.end()) return false;
        auto const& state=raid->second;
        if (!state.started || state.stale || state.posts.empty()) return false;
        auto seat=state.posts.find(bot->GetGUIDLow());
        auto actor=state.actors.find(lurker::Boss);
        if (seat==state.posts.end() || actor==state.actors.end()) return false;
        boss=bot->GetMap()->GetCreature(actor->second);
        if (!boss || !boss->IsAlive() || lurker::Ended(bot)) return false;
        post=seat->second;
        return true;
    }

    static Player* GuardianOwner(Player* bot,Unit* target)
    {
        unsigned const route=lurker::GuardianRoute(target);
        if (!route || !Eligible(bot)) return nullptr;
        std::lock_guard<std::mutex> lock(mutex);
        auto raid=readyStates.find(Scope(bot));
        if (raid==readyStates.end() || !raid->second.started || raid->second.stale) return nullptr;
        auto actor=raid->second.actors.find(lurker::Boss);
        if (actor==raid->second.actors.end() || actor->second!=target->GetSpawnerGuid()) return nullptr;
        for (auto const& seat:raid->second.posts)
            if (seat.second.pickup==route)
                return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,seat.first));
        return nullptr;
    }

    std::shared_ptr<morogrim::State> TideState(Player* bot)
    {
        if (!Eligible(bot) || bot->GetMapId()!=morogrim::Map) return {};
        std::lock_guard<std::mutex> lock(mutex);
        auto it=readyStates.find(Scope(bot));
        if (it==readyStates.end() || it->second.stale || !it->second.duties.plan.valid) return {};
        return it->second.tide;
    }

    std::shared_ptr<vashj::State> VashjState(Player* bot)
    {
        if (!Eligible(bot) || bot->GetMapId()!=vashj::MapId) return {};
        std::lock_guard<std::mutex> lock(mutex);
        auto it=readyStates.find(Scope(bot));
        if (it==readyStates.end() || it->second.stale || !it->second.duties.plan.valid) return {};
        return it->second.lady;
    }

    std::shared_ptr<karathress::State> CouncilState(Player* bot)
    {
        if (!Eligible(bot) || bot->GetMapId()!=karathress::Map) return {};
        std::lock_guard<std::mutex> lock(mutex);
        auto it=readyStates.find(Scope(bot));
        if (it==readyStates.end() || it->second.stale || !it->second.duties.plan.valid) return {};
        return it->second.council;
    }

    bool MoveLurker(Player* bot)
    {
        if(!bot || bot->GetMapId()!=lurker::MapId || !Eligible(bot) || !bot->IsAlive() || Human(bot))return false;
        lurker::Post post{};
        Creature* boss=nullptr;
        uint32 requested=0, starts=0;
        bool driver=false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto it=readyStates.find(Scope(bot));
            if(it==readyStates.end() || it->second.posts.empty())return false;
            ReadyState& state=it->second;
            if(state.stale)return false;
            auto seat=state.posts.find(bot->GetGUIDLow());
            if(seat==state.posts.end())return false;
            if(state.started)
            {
                auto actor=state.actors.find(lurker::Boss);
                if(actor!=state.actors.end())boss=bot->GetMap()->GetCreature(actor->second);
                if(!boss || !boss->IsAlive() || lurker::Ended(bot)){state.stale=true;return false;}
            }
            else if(bot->GetDistance2d(38.4567f,-417.324f)>75.0f)return false;
            else if(!lurker::Ended(bot))
            {
                // The pool has summoned the boss, but its scripted aggro is
                // delayed. Do not release the posts to ordinary raid follow.
                return !bot->IsInCombat();
            }
            else if(bot->IsInCombat())return false;
            post=seat->second;
            if (boss && post.pickup == 3)
            {
                if (!boss->HasAura(28819))
                    state.westGuardian.Clear();
                else
                {
                    Unit* victim = bot->GetVictim();
                    if (lurker::GuardianRoute(victim) == post.pickup)
                        state.westGuardian = victim->GetObjectGuid();
                    // Do not mistake the spawn delay for a completed pickup.
                    if (state.westGuardian)
                    {
                        Creature* guard = bot->GetMap()->GetCreature(state.westGuardian);
                        post.returnToWater = !guard || !guard->IsAlive();
                    }
                }
            }
            driver=state.fishingDriver==bot->GetGUIDLow();
            requested=state.fishingRequested;
            starts=state.fishingStarts;
        }
        if (requested && !boss)
        {
            uint32 const now=WorldTimer::getMSTime();
            if (starts && int32(now-starts)<0) encounterpull::Tick(bot);
            if (driver && !starts && encounterpull::Begin(bot))
            {
                uint32 const end=encounterpull::EndsAt(bot);
                std::lock_guard<std::mutex> lock(mutex);
                auto raid=readyStates.find(Scope(bot));
                if (raid!=readyStates.end() && raid->second.fishingRequested==requested)
                    raid->second.fishingStarts=end;
            }
            if (starts && int32(now-starts)>=0)
            {
                if (WorldTimer::getMSTimeDiff(starts,now)<300000)
                {
                    if (lurker::Fish(bot,post)) return true;
                }
                else
                {
                    lurker::RestoreWeapons(bot);
                    if (driver)
                    {
                        RaidSay(bot,"鱼斯拉尚未出现，已停止钓鱼。请检查钓手状态后重新下达 pull。");
                        std::lock_guard<std::mutex> lock(mutex);
                        auto raid=readyStates.find(Scope(bot));
                        if (raid!=readyStates.end() && raid->second.fishingRequested==requested)
                            raid->second.fishingDriver=raid->second.fishingStarts=raid->second.fishingRequested=0;
                    }
                }
            }
        }
        else if (!requested && !boss) lurker::RestoreWeapons(bot);
        return lurker::Move(bot,post,boss);
    }

    bool PreparingPool(Player* member)
    {
        if (!Eligible(member) || member->GetMapId()!=lurker::MapId) return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto raid=readyStates.find(Scope(member));
        return raid!=readyStates.end() && !raid->second.stale && !raid->second.started
            && !raid->second.posts.empty();
    }

    std::pair<unsigned,unsigned> SolarianReceivers(Player* member)
    {
        if (!Eligible(member) || member->GetMapId() != 550) return {};
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = readyStates.find(Scope(member));
        return it == readyStates.end() ? std::pair<unsigned,unsigned>{} : it->second.solarianReceivers;
    }

    void ReserveAlarPost(Player* member)
    {
        if (!Eligible(member) || !member->GetGroup() || !member->GetGroup()->IsRaidGroup()) return;
        Creature* boss = StagingTarget(member);
        if (!boss || (boss->GetEntry() != 19514 && boss->GetEntry() != 18805)) return;
        auto& motion = *member->GetMotionMaster();
        if (!botmove::Reserve(member, MovementOwner::BossMechanic)) return;
        // A follow already running before the check can resume between ramp legs.
        if (motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE)
        {
            MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
            botmove::Stop(member);
            botmove::Reserve(member, MovementOwner::BossMechanic);
        }
    }

    bool HasPrepullPost(Player* member)
    {
        if (!Eligible(member) || member->IsInCombat() || !member->GetGroup()
            || !member->GetGroup()->IsRaidGroup()) return false;
        if (StagingTarget(member)) return true;
        if (magtheridon::HasPrepullPost(member) || karathress::HasPrepullPost(member)
            || leotheras::HasPrepullPost(member)) return true;
        if (member->GetMapId()!=lurker::MapId || Human(member)) return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto raid=readyStates.find(Scope(member));
        return raid!=readyStates.end() && !raid->second.stale && !raid->second.started
            && raid->second.posts.count(member->GetGUIDLow());
    }

    bool AtAssignedPost(Player* member, Player* requester)
    {
        if(!Eligible(member) || !Eligible(requester)
            || member->GetGroup()!=requester->GetGroup() || !member->IsInMap(requester))return false;
        if (Creature* boss = StagingTarget(member)) return AtRaidPost(member, boss, false);
        if (member->GetMapId() != lurker::MapId) return false;
        if(karathress::HasPrepullPost(member))return karathress::ReadyForCheck(member,false);
        if(leotheras::HasPrepullPost(member))return leotheras::ReadyForCheck(member);
        if(!lurker::AtPool(requester))return false;
        std::lock_guard<std::mutex> lock(mutex);
        auto raid=readyStates.find(Scope(member));
        if(raid==readyStates.end() || raid->second.stale || raid->second.started)return false;
        auto seat=raid->second.posts.find(member->GetGUIDLow());
        return seat!=raid->second.posts.end() && (Human(member) || lurker::AtPost(member,seat->second));
    }

    bool ReadyForCheck(Player* member)
    {
        if(!Eligible(member) || (Human(member) && PreparingPool(member)))return true;
        if(member->GetMapId()==magtheridon::MapId)return magtheridon::ReadyForCheck(member);
        // The ready retry already owns a 500 ms cadence on the map thread.
        if(!karathress::ReadyForCheck(member,true) || !leotheras::ReadyForCheck(member,true))return false;
        if(!playerbot::ResistanceGearReady(member))
        {
            if(!playerbot::IsFixedGearUpdateTemporarilyBlocked(member))
            {
                std::string error;
                playerbot::UpdateFixedBotGear(member,error);
            }
            if(!playerbot::ResistanceGearReady(member))return false;
        }
        if (Creature* boss = StagingTarget(member)) return AtRaidPost(member, boss, true);
        if(member->GetMapId()==lurker::MapId)
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto it=readyStates.find(Scope(member));
            if(it!=readyStates.end() && !it->second.posts.empty())
            {
                auto const seat=it->second.posts.find(member->GetGUIDLow());
                return !it->second.stale && (seat==it->second.posts.end()
                    || (!member->IsInWater() && lurker::AtPost(member,seat->second)));
            }
        }
        // Combat discovery also creates state for raids without a pre-pull plan.
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto const it=readyStates.find(Scope(member));
            if(it==readyStates.end())return true;
            // Read the ready-check decision, not every raid slot on each retry.
            if(member->GetMapId()!=565 && !it->second.tenPlayerPlan)return true;
        }
        Plan plan;
        return ReadyPlan(member,plan);
    }
    void AnnouncePreparationPoint(Player* scope,Player* member,float x,float y,float z)
    {
        if(!Eligible(scope) || !member || !Human(member))return;
        if(partypos::ReachedPoint2d(member,x,y,1.f))return;
        float const distance=member->GetDistance2d(x,y);
        float const angle=member->GetAngle(x,y)-member->GetOrientation();
        char const* directions[]={"前","左前","左","左后","后","右后","右","右前"};
        unsigned const sector=unsigned(std::lround(angle*4.f/M_PI_F)+8)%8;
        WhisperDuty(scope,member->GetGUIDLow(),std::string("【莫加尔】按你现在的朝向，往")+directions[sector]
            +"方移动约"+std::to_string(std::lround(distance))+"码是你的小组集合区。注意避开怪物，等团长指令。");
    }

    static void RecordOpening(Player* scope, Unit* target)
    {
        std::lock_guard<std::mutex> lock(mutex);
        ReadyState& state=readyStates[Scope(scope)];
        state.releasedTarget=target->GetObjectGuid();
        state.releasedOwner=scope->GetObjectGuid();
        state.releasedAt=WorldTimer::getMSTime();
    }

    static void CancelUnengagedOpening(Player* scope)
    {
        if(!Eligible(scope))return;
        std::lock_guard<std::mutex> lock(mutex);
        auto it=readyStates.find(Scope(scope));
        if(it==readyStates.end() || it->second.releasedOwner!=scope->GetObjectGuid())return;
        // PullEnd can run before the first encounter update of a proximity pull.
        Creature* boss=scope->GetMap()->GetCreature(it->second.releasedTarget);
        if(!boss || !partypos::EngagedByParty(scope,boss))
            it->second.releasedTarget.Clear();
    }

    void AnnounceCountdown(Player* scope,unsigned seconds)
    {
        if(!Eligible(scope) || !scope->GetGroup())return;
        RaidSay(scope,"开怪倒数："+std::to_string(seconds)+" 秒");
        if(seconds!=3 || scope->GetMapId()!=565)return;
        std::lock_guard<std::mutex> lock(mutex);
        auto const it=readyStates.find(Scope(scope));
        if(it==readyStates.end() || it->second.stale || it->second.temporary)return;
        auto const& state=it->second;
        if(!state.duties.plan.valid)return;
        for(auto const& md:state.duties.misdirection)
            WhisperDuty(scope,md.first,"请准备误导给"+MemberName(scope,md.second)
                +(state.gruul?"，倒数结束后射击格鲁尔。":"，等法师开怪后再射击指定目标。"));
    }

    void Update(Player* bot)
    {
        if(!Eligible(bot))return;
        EnsureCombatReady(bot);
        NotifyEyeDuties(bot);
        {
            std::lock_guard<std::mutex> lock(mutex);
            // Gruul has its own shared-boss runtime; council discovery cannot
            // supply or replace this pull's duties.
            if(GruulReady(bot))return;
            // Check the existing per-group interval before copying the full
            // profile, assignment and roster for each member of the raid.
            auto const it=states.find(Scope(bot));
            if(it!=states.end() && it->second.checked
                && WorldTimer::getMSTimeDiff(it->second.checked,WorldTimer::getMSTime())<250)return;
        }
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
        auto const nearby=partypos::ScanHostiles(bot,120.0f);
        for(auto const& item:configured)
        {
            if(item.first.first!=bot->GetMapId())continue;
            std::set<uint32> entries{item.first.second};
            for(auto const& spec:item.second)entries.insert(spec.targets.begin(),spec.targets.end());
            std::map<uint32,ObjectGuid> candidates;
            bool engaged=false;
            for(Unit* unit:nearby)
            {
                if(unit->GetTypeId()!=TYPEID_UNIT)continue;
                Creature* actor=static_cast<Creature*>(unit);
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
        if(auto const olm=state.actors.find(18834);olm!=state.actors.end())
            maulgarmovement::UpdateOffTanks(bot,state.plan,bot->GetMap()->GetCreature(olm->second));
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
        if (solarian::AssignedTank(bot, target)) return true;
        std::lock_guard<std::mutex> lock(mutex);
        Runtime const* state=Current(bot);if(!state || !target || target->GetTypeId()!=TYPEID_UNIT)return true;
        uint32 const entry=FocusEntry(state->plan,bot->GetGUIDLow());
        auto const found=state->actors.find(entry);
        return found!=state->actors.end() && found->second==target->GetObjectGuid() && target->IsInMap(bot);
    }
    bool HasAssignedOwner(Player* bot,Unit* target)
    {
        if(leotheras::Holder(bot,target) || leotheras::DemonTank(bot,target))return true;
        if(karathress::Owner(bot,target))return true;
        if(hyjal::Owner(bot,target))return true;
        if(morogrim::Owner(bot,target))return true;
        if(GuardianOwner(bot,target))return true;
        if(magtheridon::AssignedTank(bot,target))return true;
        if(solarian::AssignedTank(bot,target))return true;
        if(alar::CombatTank(bot,target))return true;
        if(the_eye_kaelthas::AdvisorTank(bot,target))return true;
        if(hydross::AssignedBossTank(bot,target))return true;
        if(nightbane::Handles(bot,target))return true;
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target && GruulReady(bot,target))return true;
        if(SingleReadyOwner(bot,target))return true;
        return state && target && target->IsInMap(bot) && state->actors.count(target->GetEntry())
            && state->actors.at(target->GetEntry())==target->GetObjectGuid() && state->plan.owners.count(target->GetEntry());
    }
    Player* Owner(Player* bot,Unit* target,bool* canAssist)
    {
        if (canAssist) *canAssist = false;
        if(Player* assigned=leotheras::Holder(bot,target))return assigned;
        if(Player* assigned=leotheras::DemonTank(bot,target))return assigned;
        if(Player* assigned=karathress::Owner(bot,target))return assigned;
        if(Player* assigned=hyjal::Owner(bot,target,canAssist))return assigned;
        if(Player* assigned=morogrim::Owner(bot,target))return assigned;
        if(Player* assigned=GuardianOwner(bot,target))return assigned;
        if(Player* assigned=magtheridon::AssignedTank(bot,target))return assigned;
        if(Player* assigned=solarian::AssignedTank(bot,target))return assigned;
        if(Player* assigned=alar::CombatTank(bot,target))return assigned;
        if(Player* assigned=the_eye_kaelthas::AdvisorTank(bot,target))return assigned;
        if(Player* assigned=hydross::AssignedBossTank(bot,target))return assigned;
        if(nightbane::Handles(bot,target))return nightbane::Owner(bot,target);
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target)if(ReadyState const* ready=GruulReady(bot,target))
        {
            auto const& tanks=ready->duties.plan.coOwners.at(19044);
            if(tanks.count(bot->GetGUIDLow()))return bot;
            return bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,ready->duties.gruulTanks[0]));
        }
        if(Player* assigned=SingleReadyOwner(bot,target,state ? nullptr : canAssist))return assigned;
        if(!state || !target || !target->IsInMap(bot))return nullptr;
        auto const found=state->actors.find(target->GetEntry());
        return found!=state->actors.end() && found->second==target->GetObjectGuid()?ResolveOwner(bot,*state,target->GetEntry()):nullptr;
    }
    bool ReleasedTank(Player* bot,Unit* assistTarget)
    {
        if (assistTarget && assistTarget->GetEntry() == zuljin::Boss)
            return zuljin::RecoveryBoss(bot) == assistTarget;
        return karathress::CanAssist(bot,assistTarget) || leotheras::AssistBoss(bot,assistTarget)
            || malacrass::CanAssist(bot,assistTarget);
    }

    bool IsOwner(Player* bot,Unit* target)
    {
        if(Player* assigned=leotheras::Holder(bot,target))return assigned==bot;
        if(Player* assigned=leotheras::DemonTank(bot,target))return assigned==bot;
        if(Player* assigned=karathress::Owner(bot,target))return assigned==bot;
        if(Player* assigned=hyjal::Owner(bot,target))return assigned==bot;
        if(Player* assigned=morogrim::Owner(bot,target))return assigned==bot;
        if(Player* assigned=GuardianOwner(bot,target))return assigned==bot;
        if(Player* assigned=magtheridon::AssignedTank(bot,target))return assigned==bot;
        if(Player* assigned=solarian::AssignedTank(bot,target))return assigned==bot;
        if(Player* assigned=alar::CombatTank(bot,target))return assigned==bot;
        if(Player* assigned=the_eye_kaelthas::AdvisorTank(bot,target))return assigned==bot;
        if(Player* assigned=hydross::AssignedBossTank(bot,target))return assigned==bot;
        if(nightbane::Handles(bot,target))return nightbane::Owner(bot,target)==bot;
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(target)if(ReadyState const* ready=GruulReady(bot,target))
            return ready->duties.plan.coOwners.at(19044).count(bot->GetGUIDLow());
        if(Player* assigned=SingleReadyOwner(bot,target))return assigned==bot;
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
        if(bot && target && bot->GetMapId()==karathress::Map)
            if(auto council=CouncilState(bot))return karathress::AllowsHealing(*council,bot,target);
        std::lock_guard<std::mutex> lock(mutex);Runtime const* state=Current(bot);
        if(!state || !target)return true;
        Player const* patient=target->GetControllingPlayer();
        return patient && patient->IsInMap(bot) && ai::encountergroup::AllowsHealing(state->plan,bot->GetGUIDLow(),patient->GetGUIDLow());
    }
    bool IsAssignedTank(Player* bot,Unit* patient)
    {
        if(nightbane::IsTank(bot,patient))return true;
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
    Player* PlannedOwner(Player* bot, Unit* target)
    {
        if (!target) return nullptr;
        if (Player* assigned = hyjal::Owner(bot, target)) return assigned;
        if (Player* assigned = alar::OpeningTank(bot, target)) return assigned;
        if (Player* assigned = karathress::Owner(bot, target)) return assigned;
        if (Player* assigned = magtheridon::AssignedTank(bot, target)) return assigned;
        if (Player* assigned = hydross::AssignedBossTank(bot, target)) return assigned;
        return PlannedOwner(bot, target->GetEntry());
    }
    // [2026-12-12 站长口径] 玩家主T：议会 18831 的职责坦克锁定为真人。真人不能执行 bot 的
    //   pull 队列（会撞死在上面的真人过滤里），但开怪也不能因此停住。这里只给"议会首领、
    //   战斗未开始"这一种情况开口：最近的 bot 坦克代持这条 pull，进入 MaulgarOpening 的
    //   统一读秒 —— 法师坦先手、猎人把误导交给真人；真人仍按锁定职责接怪，不接受自动移动/
    //   施法。其它目标、其它遭遇保持"只认职责坦克"的原有语义。
    bool HumanMainTankCouncilPull(Player* bot, Unit* target)
    {
        if (!Eligible(bot) || !target || bot->GetMapId() != 565 || target->GetEntry() != 18831
            || target->IsInCombat())
            return false;
        Player* owner = PlannedOwner(bot, 18831);
        return owner && owner->isRealPlayer() && owner->GetGroup() == bot->GetGroup();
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
        if (Player* patient=nightbane::FullHealthPatient(bot)) return patient;
        if (!bot || bot->GetMapId() != 565) return nullptr;
        if(Player* tank=encountercombat::AssignedTankPatient(bot))return tank;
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
        constexpr uint32 OpeningDurationMs = 10000;
        struct Countdown
        {
            uint32 end = 0, announced = 10;
            uint32 map = 0, instance = 0;
            ObjectGuid target, owner;
            bool waitingForResources = false;
        };
        std::mutex countdownMutex;
        std::map<uint32,Countdown> countdowns; // groupId
        Countdown* Find(Player* scope)
        {
            if(!scope || !scope->GetGroup())return nullptr;
            auto it=countdowns.find(scope->GetGroup()->GetId());
            return it==countdowns.end()?nullptr:&it->second;
        }

        bool UsesPullResources(Player* scope)
        {
            Map* map = scope ? scope->GetMap() : nullptr;
            return map && map->IsRaid() && (map->GetMaxPlayers() == 10 || map->GetMaxPlayers() == 25);
        }

        bool ResourcesReady(Player* scope, bool botsOnly = false)
        {
            for (GroupReference* ref = scope->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsInMap(scope) || member->IsGameMaster())
                    continue;
                if (botsOnly && ai::encountergroup::Human(member)) continue;
                if (PlayerbotAI* ai = member->GetPlayerbotAI(); ai && ai->IsRaidReadyPreparing())
                    return false;
                if (!member->IsAlive() || !MemberResourceReady(member))
                    return false;
            }
            return true;
        }
    }
    bool MemberManaReady(Player* member)
    {
        if (!member) return false;
        std::uint32_t const current = member->GetPower(POWER_MANA);
        std::uint32_t const maximum = member->GetMaxPower(POWER_MANA);
        if (!maximum) return true;
        bool const bear = member->getClass() == CLASS_DRUID
            && (member->GetShapeshiftForm() == FORM_BEAR || member->GetShapeshiftForm() == FORM_DIREBEAR
                || (PlayerbotAI::IsTank(member) && member->GetShapeshiftForm() != FORM_CAT));
        if (bear) return std::uint64_t(current) * 100 >= std::uint64_t(maximum) * 35;
        return ResourceReady(current, maximum);
    }
    bool MemberResourceReady(Player* member)
    {
        return member && ResourceReady(member->GetHealth(), member->GetMaxHealth())
            && MemberManaReady(member);
    }
    bool Begin(Player* scope,uint32 durationMs)
    {
        if(!scope || !scope->GetGroup())return false;
        bool const pool = ai::encountergroup::PreparingPool(scope);
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            auto& clock=countdowns[scope->GetGroup()->GetId()];
            clock = {};
            clock.map = scope->GetMapId();
            clock.instance = scope->GetInstanceId();
            clock.owner = scope->GetObjectGuid();
            if (!ResourcesReady(scope,pool))
            {
                clock.waitingForResources = true;
                return false;
            }
            clock.end = WorldTimer::getMSTime() + durationMs;
            clock.announced = (durationMs + 999) / 1000;
        }
        ai::encountergroup::AnnounceCountdown(scope,(durationMs+999)/1000);
        return true;
    }
    namespace
    {
        bool Matches(Countdown const& clock, Player* scope, Unit* target)
        {
            return clock.map == scope->GetMapId() && clock.instance == scope->GetInstanceId()
                && clock.target == target->GetObjectGuid();
        }
        // [2026-12-25 站长口径] 读条起手按读条时间预读：剩余时间 <= 施法时间时
        // 放行开怪坦克自己的 opener 施法，让读条正好在倒数结束时落地。
        uint32 PrecastMs(Player* scope, Unit* target)
        {
            if (!scope || !target || !scope->GetPlayerbotAI()) return 0;
            ai::PullStrategy* pull = ai::PullStrategy::Get(scope->GetPlayerbotAI());
            if (!pull || pull->GetTarget() != target || !pull->IsPullPendingToStart()) return 0;
            std::string const name = pull->GetSpellName();
            if (name.empty() || name == "melee") return 0;
            uint32 const id = scope->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<uint32>("spell id", name)->Get();
            SpellEntry const* info = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
            if (!info) return 0;
            Spell probe(scope, info, false);
            return GetSpellCastTime(info, scope, &probe);
        }
    }

    Unit* ResolveTarget(Player* requester, Unit* selected)
    {
        // Sharkkis stands on the approach side and shares the main tank.
        // Resolve before tank assignment; keep explicit guard selections intact.
        if (requester && selected && selected->GetEntry() == ai::karathress::Boss
            && requester->GetMapId() == ai::karathress::Map && requester->IsInMap(selected)
            && !selected->IsInCombat() && selected->IsAlive())
            if (auto council = ai::encountergroup::CouncilState(requester))
                if (ai::karathress::BoundActor(*council,requester,ai::karathress::Boss) == selected)
                    if (Creature* outer = ai::karathress::BoundActor(*council,requester,ai::karathress::Hunter);
                        outer && !outer->IsInCombat() && !outer->GetCombatManager().IsInEvadeMode()
                        && requester->CanAttack(outer))
                        return outer;
        return ai::leotheras::PullTarget(requester,selected);
    }

    bool CanOpen(Player* scope, Unit* target)
    {
        if (!scope || !target || !scope->GetGroup() || !scope->GetGroup()->IsRaidGroup()
            || !scope->IsInMap(target) || !UsesPullResources(scope)
            || ai::maulgarmovement::PreparationTarget(target))
            return true;
        if (!partypos::IsBossLike(target) && !ai::magtheridon::IsChanneler(target) && !ai::leotheras::IsBinder(target))
            return true;
        if (partypos::EngagedByParty(scope, target))
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            if (auto const clock = Find(scope); clock && Matches(*clock, scope, target))
                countdowns.erase(scope->GetGroup()->GetId());
            return true;
        }

        uint32 const now = WorldTimer::getMSTime();
        bool const resourcesOnly = scope->GetMap()->GetMaxPlayers() == 10;
        uint32 const precast = resourcesOnly ? 0 : PrecastMs(scope, target);
        bool started = false;
        bool held;
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            auto& clock = countdowns[scope->GetGroup()->GetId()];
            if (!Matches(clock, scope, target) || clock.waitingForResources)
            {
                // Only one opening can run per raid. The owner may retarget it.
                if (clock.target && clock.map == scope->GetMapId()
                    && clock.instance == scope->GetInstanceId() && clock.owner != scope->GetObjectGuid()
                    && !clock.waitingForResources && int32(clock.end - now) > 0)
                    return false;
                if (!ResourcesReady(scope))
                {
                    if (!Matches(clock, scope, target))
                        clock = {0, 0, scope->GetMapId(), scope->GetInstanceId(),
                            target->GetObjectGuid(), scope->GetObjectGuid(), true};
                    return false;
                }
                // Ten-player bosses share the readiness gate, not the clock.
                // Clear the wait so recovery yields immediately to the pull.
                if (resourcesOnly)
                {
                    countdowns.erase(scope->GetGroup()->GetId());
                    return true;
                }
                clock = {now + OpeningDurationMs, OpeningDurationMs / 1000, scope->GetMapId(),
                    scope->GetInstanceId(), target->GetObjectGuid(), scope->GetObjectGuid()};
                started = true;
            }
            held = int32(clock.end - now) > 0;
            if (held && precast && int32(clock.end - now) <= int32(precast)) held = false;
        }
        if (!held) ai::encountergroup::RecordOpening(scope, target);
        if (started) ai::encountergroup::AnnounceCountdown(scope, OpeningDurationMs / 1000);
        else Tick(scope);
        return !held;
    }

    bool WaitingForResources(Player* scope)
    {
        if (!scope || !scope->GetGroup() || !UsesPullResources(scope))
            return false;
        std::lock_guard<std::mutex> lock(countdownMutex);
        auto const clock = Find(scope);
        return clock && clock->waitingForResources && clock->map == scope->GetMapId()
            && clock->instance == scope->GetInstanceId();
    }

    bool HoldsOpening(Player* scope, Unit* target)
    {
        if (!scope || !target || !scope->GetGroup() || partypos::EngagedByParty(scope, target)) return false;
        uint32 const precast = PrecastMs(scope, target);
        bool held;
        {
            std::lock_guard<std::mutex> lock(countdownMutex);
            auto const clock = Find(scope);
            if (!clock || clock->waitingForResources || !Matches(*clock, scope, target)) return false;
            held = int32(clock->end - WorldTimer::getMSTime()) > 0;
            if (held && precast && int32(clock->end - WorldTimer::getMSTime()) <= int32(precast)) held = false;
        }
        Tick(scope);
        return held;
    }

    void CancelOpening(Player* scope)
    {
        ai::encountergroup::CancelUnengagedOpening(scope);
        std::lock_guard<std::mutex> lock(countdownMutex);
        if (auto const clock = Find(scope); clock && clock->owner == scope->GetObjectGuid())
            countdowns.erase(scope->GetGroup()->GetId());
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
