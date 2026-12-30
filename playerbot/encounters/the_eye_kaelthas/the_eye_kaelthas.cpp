#include "playerbot/CombatResourcePolicy.h"
#include "the_eye_kaelthas.h"
#include "Entities/Player.h"
#include "Movement/MoveSpline.h"
#include "Server/Opcodes.h"
#include "Server/WorldPacket.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/BotMovement.h"
#include "playerbot/HunterMisdirection.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/SpreadGeometry.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "Entities/Item.h"
#include "Groups/Group.h"
#include "Loot/LootMgr.h"
#include "Server/WorldSession.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/TankSplit.h"
#include <cmath>
#include <algorithm>
#include <array>
#include <iterator>
#include <atomic>
#include <map>
#include <mutex>
#include <unordered_map>

namespace ai::the_eye_kaelthas
{
    namespace
    {
        enum class Wave { Idle, Weapons, Advisors };
        struct Phase
        {
            uint32 instance, player;
            Wave wave;
            uint32 roarAt = 0;
            int gazeStep = 0;
            bool weaponsSeen = false;
            uint32 raisedAt = 0;
            bool baronShot = false;
        };

        // Identity only. Never dereference a stored AI pointer.
        std::mutex guard;
        std::unordered_map<PlayerbotAI*, Phase> phases;
    }

    void Forget(PlayerbotAI* owner)
    {
        std::lock_guard<std::mutex> lock(guard);
        phases.erase(owner);
    }

    static void EnterWave(Player* bot, PlayerbotAI* owner, Wave wave, uint32 raisedAt = 0)
    {
        if (!bot->IsInCombat()) return;
        std::lock_guard<std::mutex> lock(guard);
        phases[owner] = {bot->GetInstanceId(), bot->GetGUIDLow(), wave};
        phases[owner].raisedAt = raisedAt;
    }

    void Observe(Player* bot, WorldPacket const& packet)
    {
        auto const opcode = packet.GetOpcode();
        if (opcode != SMSG_PLAY_SOUND && opcode != SMSG_SPELL_GO && opcode != SMSG_SPELL_START)
            return;
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 550)
            return;

        auto* owner = bot->GetPlayerbotAI();
        if (!owner) return;
        if (opcode == SMSG_PLAY_SOUND)
        {
            // BroadcastText 20195 (pull), 19060 (P3), 19195 (P4).
            // P2's 11261 is spoken at cast start, before the weapons exist.
            if (packet.size() != sizeof(uint32)) return;
            auto const sound = packet.read<uint32>(0);
            if (sound == 11262)
                EnterWave(bot, owner, Wave::Advisors);
            // The prince can engage while resurrected advisors are still fighting.
            else if (sound == 11256)
                Forget(owner);
            return;
        }

        if (packet.empty() || !(packet.read<uint8>(0) & 0x80)) return;
        WorldPacket data(packet);
        data.rpos(0);
        ObjectGuid origin, caster;
        data >> origin.ReadAsPacked();
        if (!origin.IsCreature() || (origin.GetEntry()!=19622 && origin.GetEntry()!=20060)) return;
        uint32 spell;
        data >> caster.ReadAsPacked() >> spell;
        if (origin != caster) return;

        if (origin.GetEntry()==20060)
        {
            // Only a completed Bellowing Roar opens a melee window.
            if (spell==44863 && opcode==SMSG_SPELL_GO && bot->IsInCombat())
            {
                std::lock_guard<std::mutex> lock(guard);
                auto& phase = phases[owner];
                if (phase.instance!=bot->GetInstanceId() || phase.player!=bot->GetGUIDLow())
                    phase = {bot->GetInstanceId(),bot->GetGUIDLow(),Wave::Idle};
                phase.roarAt = WorldTimer::getMSTime();
            }
            return;
        }

        // Direct self-cast, no missile travel. Resurrection also ends focus
        // for observers who missed the P3 sound.
        if (spell == 36976 && opcode == SMSG_SPELL_GO)
            EnterWave(bot, owner, Wave::Weapons);
        else if (spell == 36450)
            EnterWave(bot, owner, Wave::Advisors, opcode == SMSG_SPELL_GO ? WorldTimer::getMSTime() : 0);
    }

    namespace early
    {
        constexpr uint32 Thaladred = 20064, Sanguinar = 20060, Capernian = 20062, Telonicus = 20063;

        Creature* Stored(Player* bot, uint32 entry)
        {
            if (!bot || !bot->IsInWorld() || bot->GetMapId() != 550) return nullptr;
            auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            return instance ? instance->GetSingleCreatureFromStorage(entry, true) : nullptr;
        }

        Creature* Actor(Player* bot, uint32 entry)
        {
            Creature* c = Stored(bot,entry);
            return c && c->IsAlive() && c->IsInMap(bot) && c->IsInCombat()
                && !c->GetCombatManager().IsInEvadeMode() ? c : nullptr;
        }

        Creature* Advisor(Player* bot, uint32 entry)
        {
            Creature* c = Actor(bot, entry);
            // P1 fake death keeps IsAlive(). Resurrection removes the aura before the actor wakes.
            return c && !c->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER | UNIT_FLAG_UNINTERACTIBLE)
                && !c->HasAura(29266) ? c : nullptr;
        }

        Wave CurrentWave(Player* bot)
        {
            std::lock_guard<std::mutex> lock(guard);
            auto it = phases.find(bot->GetPlayerbotAI());
            return it != phases.end() && it->second.instance == bot->GetInstanceId()
                && it->second.player == bot->GetGUIDLow() ? it->second.wave : Wave::Idle;
        }

        // Spell 44863 checks centres within 35 yd. The repeat is 30 s;
        // leave six seconds for a melee player to clear the circle.
        constexpr float RoarPost = 37.5f;
        bool RoarDue(Player* bot, bool fireOpener = false)
        {
            std::lock_guard<std::mutex> lock(guard);
            auto it = phases.find(bot->GetPlayerbotAI());
            if (it == phases.end() || it->second.instance != bot->GetInstanceId()
                || it->second.player != bot->GetGUIDLow()) return true;
            auto const now = WorldTimer::getMSTime();
            if (it->second.roarAt)
                return WorldTimer::getMSTimeDiff(it->second.roarAt,now) >= 24000;
            // A two-second wake precedes the first ten-second roar timer.
            // Reserve the first four active seconds for Searing Pain only.
            return !fireOpener || !it->second.raisedAt
                || WorldTimer::getMSTimeDiff(it->second.raisedAt,now) >= 6000;
        }

        bool InWeapons(Player* bot) { return CurrentWave(bot) == Wave::Weapons; }

        // SetInCombatWithZone links each weapon to the raid at activation.
        Unit* ActiveWeapon(Player* bot, uint32 entry)
        {
            for (auto& ref : bot->getHostileRefManager())
            {
                Unit* enemy = ref.getSource() ? ref.getSource()->getOwner() : nullptr;
                if (enemy && enemy->GetEntry() == entry && enemy->IsAlive()
                    && enemy->IsInWorld() && enemy->IsInMap(bot) && enemy->IsInCombat())
                    return enemy;
            }
            return nullptr;
        }

        // Zone combat links the whole pack, including a bow outside melee.
        // Pack order for tanks and for damage after the bow dies.
        uint32 WeaponFocus(Player* bot, bool avoidSpikes = false)
        {
            // After the shield, the remaining entries in descending order
            // are staff, sword, blades, axe, then the isolated bow.
            uint32 focus = 0;
            for (auto& ref : bot->getHostileRefManager())
            {
                Unit* enemy = ref.getSource() ? ref.getSource()->getOwner() : nullptr;
                if (!enemy || enemy->GetEntry()<21268 || enemy->GetEntry()>21274
                    || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot)
                    || !enemy->IsInCombat()) continue;
                uint32 const id = enemy->GetEntry();
                if (id == 21270) return id;
                // Fast melee swings repeatedly trigger the shield's 37016.
                // Ranged keep it as their first target after the mace.
                if (avoidSpikes)
                {
                    if (!focus || (id != 21273 && (focus == 21273 || id > focus))) focus = id;
                }
                else if (id == 21273 || (focus != 21273 && id > focus)) focus = id;
            }
            return focus;
        }

        enum class Job { Main, OtherTank, FireTank, Melee, Ranged };
        struct Team
        {
            Player* main = nullptr;
            Player* second = nullptr;
            Player* fire = nullptr;
            Player* mace = nullptr;
            Player* axe = nullptr;
            Player* pack = nullptr;

            Player* EngineerTank(Creature* engineer, bool mainBusy) const
            {
                if (!engineer) return nullptr;
                if (!mainBusy && main && engineer->GetVictim() == main) return main;
                return second ? second : mainBusy ? nullptr : main;
            }

            bool SplitWeapons() const { return mace && axe && pack; }
            Player* WeaponTank(uint32 entry) const
            {
                if (!SplitWeapons() || entry<21269 || entry>21274) return nullptr;
                return entry==21270 ? mace : entry==21269 ? axe : pack;
            }
        };

        Team Roster(Player* bot, bool coverRoar = false)
        {
            Team team;
            if (!bot || !bot->GetGroup()) return team;
            auto const mainGuid = bot->GetGroup()->GetMainTankGuid();
            std::array<Player*, MAX_RAID_SUBGROUPS> tanks{};
            std::array<bool, MAX_RAID_SUBGROUPS> tremor{};
            auto earlier = [](Player* a, Player* b) { return !b || a->GetGUIDLow() < b->GetGUIDLow(); };
            for (auto* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsAlive() || !p->IsInMap(bot) || !p->IsInWorld()
                    || p->HasCharmer() || p->IsBeingTeleported() || p->IsGameMaster()) continue;
                bool const tank = p->GetObjectGuid() == mainGuid || PlayerbotAI::IsTank(p);
                if (coverRoar && p->GetSubGroup() < tanks.size())
                {
                    auto const group = p->GetSubGroup();
                    if (tank && earlier(p, tanks[group])) tanks[group] = p;
                    if (p->getClass() == CLASS_SHAMAN && p->HasSpell(8143)) tremor[group] = true;
                }
                if (tank)
                {
                    if (p->getClass()==CLASS_DRUID)
                    {
                        if (earlier(p,team.mace))
                        {
                            team.axe = team.mace;
                            team.mace = p;
                        }
                        else if (earlier(p,team.axe)) team.axe = p;
                    }
                    if (p->getClass()==CLASS_PALADIN && earlier(p,team.pack))
                        team.pack = p;
                    if (p->GetObjectGuid() == mainGuid || ((!team.main || team.main->GetObjectGuid() != mainGuid)
                        && earlier(p, team.main)))
                    {
                        team.second = team.main;
                        team.main = p;
                    }
                    else if (earlier(p, team.second)) team.second = p;
                }
                else if (p->getClass() == CLASS_WARLOCK && p->GetPlayerbotAI() && !p->isRealPlayer()
                    && earlier(p, team.fire)) team.fire = p;
            }
            // Tremor Totem pulses only in the shaman's party. Prefer the
            // designated tank when covered, then a covered alternative.
            if (coverRoar && team.main && team.main->GetSubGroup() < tremor.size()
                && !tremor[team.main->GetSubGroup()])
            {
                Player* covered = nullptr;
                for (uint8 i = 0; i < MAX_RAID_SUBGROUPS; ++i)
                    if (tremor[i] && tanks[i] && earlier(tanks[i], covered)) covered = tanks[i];
                if (covered)
                {
                    if (covered == team.second) team.second = team.main;
                    team.main = covered;
                }
            }
            return team;
        }

        // The bow blinks and shoots. Never put it in a tank's pickup or
        // rescue list, including when a death breaks the three-tank split.
        bool WeaponPickup(Player* bot, std::vector<Unit*>& targets)
        {
            if (!InWeapons(bot)) return false;
            Team const team = Roster(bot);
            for (uint32 id : {21270u,21269u,21273u,21272u,21271u,21274u})
            {
                if (team.SplitWeapons() && team.WeaponTank(id)!=bot) continue;
                Unit* weapon = ActiveWeapon(bot,id);
                if (!weapon || !bot->CanAttack(weapon)) continue;
                if (!team.SplitWeapons() && tanksplit::HeldByPeer(bot,weapon)) continue;
                targets.push_back(weapon);
            }
            // Keep the pickup order until every assigned weapon is on the
            // paladin. Once collected, spend swings and Judgement where the
            // lead is smallest, without chasing the staff out of the pack.
            if (team.SplitWeapons() && bot == team.pack && targets.size() > 1)
            {
                auto weakest = targets.end();
                float margin = 0.f;
                for (auto it = targets.begin(); it != targets.end(); ++it)
                {
                    Unit* weapon = *it;
                    if (weapon->GetVictim() != bot) return true;
                    if (!bot->CanReachWithMeleeAttack(weapon)) continue;
                    float const lead = tanksplit::ThreatLead(*weapon, *bot);
                    if (weakest == targets.end() || lead < margin)
                    {
                        weakest = it;
                        margin = lead;
                    }
                }
                if (weakest != targets.end() && weakest != targets.begin())
                    std::rotate(targets.begin(), weakest, weakest + 1);
            }
            return true;
        }

        // Righteous Defense selects up to three of the friendly target's
        // attackers. Never take the bears' assignments or chase the bow.
        bool CoverBow(PlayerbotAI* ai, Player* bot)
        {
            constexpr uint32 defense = 31789;
            if (!PlayerbotAI::IsTank(bot) || !bot->HasSpell(defense) || !bot->IsSpellReady(defense)
                || bot->HasGCD(nullptr) || bot->IsNonMeleeSpellCasted(false) || ai->SkillIssuedThisTick())
                return false;
            Unit* bow = ActiveWeapon(bot,21268);
            Unit* ally = bow ? bow->GetVictim() : nullptr;
            if (!ally || ally==bot || !ally->IsPlayer() || !ally->IsAlive() || !ally->IsInMap(bot)
                || static_cast<Player*>(ally)->GetGroup()!=bot->GetGroup() || !bot->IsFriend(ally)
                || bow->IsInRange(bot,0.f,8.f,true,true)) return false;
            auto const& attackers = ally->getAttackers();
            if (attackers.empty() || attackers.size()>3 || !attackers.count(bow)) return false;
            for (Unit* attacker : attackers)
                if (attacker!=bow && (attacker->GetEntry()<21271 || attacker->GetEntry()>21274)) return false;
            // Keep the initial pickup of the pack ahead of ranged cover.
            for (uint32 id : {21271u,21272u,21273u,21274u})
                if (Unit* packed = ActiveWeapon(bot,id))
                    if (packed->GetVictim()!=bot) return false;
            return ai->CanCastSpell(defense,ally,0) && ai->CastSpell(defense,ally,nullptr,false);
        }

        constexpr uint32 AimedShot = 27065;
        struct Marksmen
        {
            Player* mace = nullptr;
            Player* bow = nullptr;
        };

        Marksmen Shooters(Player* bot)
        {
            Marksmen pair;
            for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p->getClass()!=CLASS_HUNTER || !p->IsAlive() || !p->IsInWorld()
                    || !p->IsInMap(bot) || p->isRealPlayer() || p->HasCharmer() || !p->HasSpell(AimedShot)) continue;
                if (!pair.mace || p->GetGUIDLow()<pair.mace->GetGUIDLow())
                {
                    pair.bow = pair.mace;
                    pair.mace = p;
                }
                else if (!pair.bow || p->GetGUIDLow()<pair.bow->GetGUIDLow()) pair.bow = p;
            }
            return pair;
        }

        // One living hunter per healing-reduction debuff. The others retain
        // their normal rotation. Never move a hunter for a special shot.
        bool WeaponAimedShot(PlayerbotAI* ai, Player* bot)
        {
            if (!bot->HasSpell(AimedShot) || !bot->IsSpellReady(AimedShot) || bot->HasGCD(nullptr)
                || ai->SkillIssuedThisTick() || bot->IsMoving() || bot->IsNonMeleeSpellCasted(false,false,true))
                return false;
            auto const pair = Shooters(bot);
            if (bot!=pair.mace && bot!=pair.bow) return false;
            Unit* target = bot==pair.mace ? ActiveWeapon(bot,21270) : ActiveWeapon(bot,21268);
            if (!target && !pair.bow) target = ActiveWeapon(bot,21268);
            if (!target || !bot->CanAttack(target)) return false;
            if (auto* debuff = target->GetSpellAuraHolder(AimedShot))
                if (debuff->GetAuraDuration()>3000) return false;
            return ai->CanCastSpell(AimedShot,target,0) && ai->CastSpell(AimedShot,target,nullptr,false);
        }


        Player* ReturningFireTank(Player* bot)
        {
            Creature* fire = Stored(bot, Capernian);
            return fire && fire->IsAlive() && fire->IsInMap(bot) ? Roster(bot).fire : nullptr;
        }

        // First phase exposes only one actor. After resurrection the tanks split
        // the two conventional threat tables, while ranged burn down the gazer.
        uint32 Focus(Job job, bool gaze, bool fear, bool fire, bool bomb)
        {
            if (job == Job::Main) return fear ? Sanguinar : bomb ? Telonicus : 0;
            if (job == Job::OtherTank) return bomb ? Telonicus : 0;
            if (job == Job::FireTank && fire) return Capernian;
            // A pickup is not a raid kill order. Never send melee into gaze
            // or Arcane Burst and never release the engineer early.
            if (gaze) return job == Job::Melee ? 0 : Thaladred;
            if (fear) return Sanguinar;
            if (fire) return job == Job::Melee ? 0 : Capernian;
            return bomb ? Telonicus : 0;
        }

        // After resurrection the back line can stay outside 37018.
        // On the first appearance use separate posts within cast range.
        bool OutsideConflagration(Player* bot, Unit* fire)
        {
            return fire->GetDistance(bot,true,DIST_CALC_COMBAT_REACH) > 30.5f;
        }

        // 37018 uses both combat reaches. A large hunter can be selected
        // at 38.55 yd even with Capernian standing still.
        float FireClearance(Player* bot, Creature* fire)
        {
            return std::max(37.f,30.5f + fire->GetCombinedCombatReach(bot,false));
        }

        bool LongShot(Player* bot)
        {
            if (!bot->GetPlayerbotAI() || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
                || bot->GetPlayerbotAI()->IsMelee(bot)) return false;
            float const range = bot->getClass() == CLASS_PRIEST
                ? partypos::MaxSpellRange(bot->GetPlayerbotAI(), {"mind blast", "shadow word: pain"}, 0.f)
                : partypos::RangedRotationRange(bot, 0.f);
            return range >= 35.f;
        }

        struct Advisors
        {
            Creature *gaze, *fear, *fire, *bomb;
            explicit Advisors(Player* bot) : gaze(Advisor(bot, Thaladred)), fear(Advisor(bot, Sanguinar)),
                fire(Advisor(bot, Capernian)), bomb(Advisor(bot, Telonicus)) {}
            bool Active() const { return gaze || fear || fire || bomb; }
            Creature* Assigned(Player* bot) const
            {
                Team const t = Roster(bot, fear != nullptr);
                auto* ai = bot->GetPlayerbotAI();
                bool const melee = ai && ai->IsMelee(bot);
                // A third tank must not inherit the melee opener on Sanguinar.
                if (fear && bot != t.main && bot != t.second && PlayerbotAI::IsTank(bot)) return nullptr;
                Job job = bot == t.main ? Job::Main : bot == t.second ? Job::OtherTank :
                    bot == t.fire ? Job::FireTank : melee ? Job::Melee : Job::Ranged;
                if (bomb && PlayerbotAI::IsTank(bot) && CurrentWave(bot)==Wave::Advisors)
                {
                    if (fear && bot==t.main) return fear;
                    return bot==t.EngineerTank(bomb, fear!=nullptr) ? bomb : nullptr;
                }
                // Match PrepareAdvisor even when a different tank got the first bomb.
                if (bomb && !fear && !fire && !gaze && PlayerbotAI::IsTank(bot) && CurrentWave(bot)==Wave::Idle)
                    return bot == (t.second ? t.second : t.main) ? bomb : nullptr;
                if (job == Job::OtherTank && !fear && (!bomb || bomb->GetVictim() != bot)) return nullptr;
                if (job == Job::Main && !fear && t.second && bomb && bomb->GetVictim() == t.second)
                    return nullptr;
                // Only melee unable to hit Thaladred can chip the secured
                // baron. Save the kill for the raid and leave before Roar.
                if (gaze && job == Job::Melee && fear && t.main && fear->GetVictim()==t.main
                    && gaze->GetVictim()!=bot && fear->GetHealthPercent()>30.f && !RoarDue(bot))
                    return fear;
                switch (Focus(job, gaze, fear, fire, bomb))
                {
                    case Thaladred: return gaze->GetVictim() == bot ? nullptr : gaze;
                    case Sanguinar: return fear;
                    case Capernian: return fire;
                    case Telonicus: return bomb;
                    default: return nullptr;
                }
            }
        };

        // Gaze can change to any player. Stay on the near side of the raid,
        // steering the chase along short chords rather than across the stack.
        using XY = pullback::Point;
        constexpr float GazeClearance = 16.f;
        struct Turn { XY end; float score; };

        // Evaluate Thaladred's approach, not the runner's destination.
        // Limit the look-ahead to one turn: a distant fixation may switch
        // before he gets anywhere near the runner.
        struct GazeLane
        {
            float nearest, outer;

            bool InRange() const { return nearest>=18.f && outer<=35.f; }
            float Loss() const
            {
                return 12.f*std::max(0.f,18.f-nearest) + 6.f*std::max(0.f,outer-32.f);
            }
        };

        GazeLane Approach(XY raid, XY boss, XY target)
        {
            float const length = std::hypot(target.x-boss.x,target.y-boss.y);
            float const scale = length>24.f ? 24.f/length : 1.f;
            XY const ahead{boss.x+scale*(target.x-boss.x),boss.y+scale*(target.y-boss.y),0.f};
            return {pullback::SegmentDistance(raid,boss,ahead),
                std::hypot(ahead.x-raid.x,ahead.y-raid.y)};
        }

        // The entrance circuit ends at X=727. The fire group and the
        // prince are on the far side of the central staging line.
        constexpr float GazeHalfX = 748.f;

        bool EntranceRoute(float startX, Movement::PointsArray const& path)
        {
            // A newly fixated player on the dais may run back or sidestep,
            // but no leg can take them farther onto the prince's half.
            for (auto const& point : path)
            {
                if (point.x > std::max(GazeHalfX,startX) + 0.05f) return false;
                startX = point.x;
            }
            return !path.empty();
        }

        std::vector<Turn> Turns(XY raid, XY boss, XY runner, std::vector<XY> const& members, bool first)
        {
            auto distance = [](XY a, XY b) { return std::hypot(a.x-b.x, a.y-b.y); };
            float const reach = distance(raid, boss);
            float const outside = distance(raid, runner);
            // When a switch already crosses the stack, a short step can
            // improve the line without clearing it completely in one tick.
            float const laneFloor = std::min(16.f,pullback::SegmentDistance(raid,boss,runner));
            float const gap = distance(runner, boss);
            float const side = (boss.x-raid.x)*(runner.y-raid.y) - (boss.y-raid.y)*(runner.x-raid.x);
            std::vector<Turn> turns;
            // At resurrection the safe part of the ring may be cut off by
            // Capernian. Rank short turns as well, before committing to the wall.
            // A far-side switch needs a wider tangent than a single
            // short step to bend the chase around the stacked casters.
            for (unsigned i = 0; i < (first ? 16u : gap > 26.f ? 48u : 32u); ++i)
            {
                float const angle = float(i % 16) * 0.392699082f;
                bool const local = i >= 16;
                XY const center = local ? runner : raid;
                float const radius = local && i < 32 ? 12.f : 24.f;
                XY const end{center.x + radius*std::cos(angle), center.y + radius*std::sin(angle), 0.f};
                // If he is already inside either margin, allow only paths
                // that open the gap. Never cut back through his melee range.
                float const lead = distance(end, boss);
                if (end.x > std::max(GazeHalfX,runner.x) || lead < (local ? std::min(21.f,gap+9.f) : 21.f)
                    || pullback::SegmentDistance(raid, boss, end) < (gap>40.f && local ? laneFloor : std::min(reach,16.f))-0.1f
                    || pullback::SegmentDistance(boss, runner, end) < std::min(gap, GazeClearance) - 0.1f) continue;
                float const turn = (boss.x-raid.x)*(end.y-raid.y) - (boss.y-raid.y)*(end.x-raid.x);
                // Approach the flank on the first gaze. On a switch, prefer
                // a tangent over spending the new runner's head start.
                float const step = distance(runner,end);
                float const closing = ((end.x-runner.x)*(boss.x-runner.x)
                    + (end.y-runner.y)*(boss.y-runner.y)) / std::max(gap,1.f);
                // A fixed ring point can send a knocked-back runner straight
                // back at the moving advisor. Allow 5.5 yd of chase per 7 yd run.
                if (lead - 0.8f*step < std::min(gap,first ? 14.f : 16.f)) continue;
                // Once clear, do not take a shortcut back through the raid.
                if (pullback::SegmentDistance(raid, runner, end) < std::min(outside,16.f)-0.1f) continue;
                float score = step + std::abs(lead-26.f)*0.65f
                    + 2.f*std::max(0.f,closing) + 2.f*std::max(0.f,26.f-lead);
                if (!first)
                {
                    // Preserve a turning lane along the north and south edges.
                    // Facing the dais, the left flank is +Y; the entrance is
                    // -X. Prefer that arc over cutting toward the caster tank.
                    score += 2.f*std::abs(distance(raid,end)-24.f)
                        + 15.f*std::max(0.f,std::abs(end.y)-44.f)
                        + 1.5f*std::max(0.f,end.x-raid.x)
                        + std::max(0.f,raid.y-end.y);
                }
                if (std::abs(side) > 4.f*reach && side*turn < 0.f) score += 30.f;
                for (XY const& member : members)
                    if (pullback::SegmentDistance(member, boss, end) < 12.f) score += 8.f;
                turns.push_back({end,score});
            }
            // On a cross-raid switch the near arc may be unreachable.
            // Sidestep the chase first, then rejoin that arc on a later frame.
            if (turns.empty() && gap > 1.f)
            {
                float const dx = (runner.x-boss.x)/gap, dy = (runner.y-boss.y)/gap;
                float const away = std::clamp(24.f-gap,0.f,12.f);
                // With little lead, keep enough outward velocity to outrun the gaze.
                float const flank = gap < GazeClearance ? 0.5f*away : std::clamp(gap-10.f,14.f,28.f);
                for (float lateral : {-flank,flank})
                {
                    XY const end{runner.x+away*dx-lateral*dy,runner.y+away*dy+lateral*dx,0.f};
                    float const clearance = pullback::SegmentDistance(raid,boss,end);
                    if (end.x > std::max(GazeHalfX,runner.x) || clearance<laneFloor-0.1f
                        || pullback::SegmentDistance(raid,runner,end)<std::min(outside,16.f)-0.1f) continue;
                    float const score = std::abs(distance(raid,end)-24.f)
                        + 3.f*std::max(0.f,16.f-clearance);
                    turns.push_back({end,score});
                }
            }
            // A new target in the stack must break out sideways first.
            // Rank the whole chase line, including emergency sidesteps.
            for (auto& turn : turns)
            {
                float const lane = pullback::SegmentDistance(raid,boss,turn.end);
                float const edge = distance(raid,turn.end);
                turn.score += 8.f*std::max(0.f,20.f-edge)
                    + 12.f*std::max(0.f,std::min(20.f,reach)-lane);
                if (lane < std::min(reach,16.f)-0.1f) turn.score += 200.f;
                if (!first) turn.score += Approach(raid,boss,turn.end).Loss();
            }
            // Bias safe turns toward the entrance flank before resurrection.
            if (first)
                for (auto& turn : turns)
                    turn.score += 0.75f * distance(turn.end,{696.f,16.f,0.f});
            std::sort(turns.begin(),turns.end(),[](Turn const& a,Turn const& b){return a.score < b.score;});
            return turns;
        }

        // A gaze switch must not carry Capernian across the raid. Her tank
        // runs around her, while everybody else stays on the outside.
        bool FireRoute(Player* bot, Creature* fire, bool holder, XY start, Movement::PointsArray const& path)
        {
            if (!fire) return true;
            if (path.empty()) return false;
            XY const center{fire->GetPositionX(),fire->GetPositionY(),0.f};
            auto range = [&](XY p) { return std::hypot(p.x-center.x,p.y-center.y); };
            float const inner = holder ? 12.f : FireClearance(bot,fire);
            float const outer = std::max(28.f,range(start));
            float const margin = std::min(inner,range(start))-0.1f;
            for (auto const& p : path)
            {
                XY const next{p.x,p.y,0.f};
                if (pullback::SegmentDistance(center,start,next)<margin
                    || (holder && range(next)>outer+0.1f)) return false;
                start=next;
            }
            return range(start)>=inner && (!holder || (range(start)<=28.f
                && fire->IsWithinLOS(start.x,start.y,path.back().z+1.5f)));
        }

        // Keep the runner visible to Thaladred and in at least one live
        // healer's working range. Emergency hazard escape remains independent.
        bool GazeCovered(Player* bot, Creature* gaze, float x, float y, float z)
        {
            if (!partypos::SlotHasLosTo(gaze,bot->GetMap(),x,y,z)) return false;
            bool hasHealer = false;
            for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p==bot || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                    || p->IsGameMaster() || p->IsBeingTeleported() || p->HasCharmer() || !PlayerbotAI::IsHeal(p)) continue;
                hasHealer = true;
                float const reach = p->GetPlayerbotAI() && !p->isRealPlayer() ? dpsfsm::HealingTargetRange(p) : 35.f;
                if (std::hypot(x-p->GetPositionX(),y-p->GetPositionY(),z-p->GetPositionZ())<=reach
                    && p->IsWithinLOS(x,y,z+bot->GetCollisionHeight())) return true;
            }
            return !hasHealer;
        }

        bool Kite(Player* bot, Creature* gaze, Creature* fire, bool holder)
        {
            auto point = [](Unit* u) { return XY{u->GetPositionX(),u->GetPositionY(),0.f}; };
            XY raid{};
            unsigned count = 0;
            std::vector<XY> members;
            for (auto* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == bot || p->IsGameMaster() || !p->IsAlive() || !p->IsInMap(bot)) continue;
                members.push_back(point(p));
                // Tank posts on the stairs and at the far walls are not
                // the centre of the caster group.
                if (PlayerbotAI::IsTank(p)) continue;
                ++count;
                raid.x += p->GetPositionX();
                raid.y += p->GetPositionY();
            }
            if (members.empty()) return false;
            if (!count) { raid = members.front(); count = 1; }
            // Do not let outlying runners drag the orbit after them.
            raid.x = 2.f * std::round(raid.x / (2.f * count));
            raid.y = 2.f * std::round(raid.y / (2.f * count));
            if (fire && holder) raid = point(fire);
            XY const boss = point(gaze), start = point(bot);
            float const gap = std::hypot(boss.x-start.x,boss.y-start.y);
            float const outside = std::hypot(raid.x-start.x,raid.y-start.y);
            // Stay on the clear flank until the chase closes. Running on
            // every update pulls a distant gaze all the way to the wall.
            Creature* fear = Advisor(bot,Sanguinar);
            bool const carryingBaron = fear && fear->GetVictim()==bot;
            float const flankClearance = std::min(outside,carryingBaron ? RoarPost : GazeClearance);
            bool const watchRoar = fear && !carryingBaron && RoarDue(bot) && !bot->HasAura(6346);
            if (start.x<=GazeHalfX && !holder && !carryingBaron && (!watchRoar || fear->GetDistance2d(start.x,start.y,DIST_CALC_NONE)>=RoarPost*RoarPost)
                && gap>26.f && outside>=20.f && pullback::SegmentDistance(raid,boss,start)>=18.f
                && (CurrentWave(bot)!=Wave::Advisors || Approach(raid,boss,start).InRange())
                && (!fire || OutsideConflagration(bot,fire))
                && partypos::SafeFromHazards(bot,start.x,start.y)
                && GazeCovered(bot,gaze,start.x,start.y,bot->GetPositionZ()))
            {
                if (!bot->movespline->Finalized()) botmove::Hold(bot,MovementOwner::BossMechanic);
                else botmove::Reserve(bot,MovementOwner::BossMechanic);
                return false;
            }
            float const margin = std::min(GazeClearance,gap) - 0.1f;
            auto safe = [&](Movement::PointsArray const& path)
            {
                for (size_t i = 1; i < path.size(); ++i)
                    if (pullback::SegmentDistance(boss,{path[i-1].x,path[i-1].y,0.f},
                        {path[i].x,path[i].y,0.f}) < margin
                        || (!holder && pullback::SegmentDistance(raid,{path[i-1].x,path[i-1].y,0.f},
                            {path[i].x,path[i].y,0.f}) < flankClearance-0.1f)) return false;
                return EntranceRoute(start.x,path) && FireRoute(bot,fire,holder,start,path)
                    && GazeCovered(bot,gaze,path.back().x,path.back().y,path.back().z);
            };
            auto& motion = *bot->GetMotionMaster();
            MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
            // Between planning frames revalidate the live route instead of
            // cancelling it for a different turn that cannot start yet.
            if (!movementplanning::Frame::Allowed() && motion.OwnsBotMovement(MovementOwner::BossMechanic)
                && !bot->movespline->Finalized())
            {
                auto const end = bot->movespline->FinalDestination();
                return encounterposition::MoveToPoint(bot,{end.x,end.y,end.z},safe,nullptr,0.7f);
            }
            auto turns = Turns(raid,boss,start,members,CurrentWave(bot)==Wave::Idle);
            if (watchRoar)
            {
                // Prefer the side outside Roar, without vetoing the only
                // remaining way out of melee after a close gaze switch.
                std::stable_partition(turns.begin(),turns.end(),[&](Turn const& t) {
                    return fear->GetDistance2d(t.end.x,t.end.y,DIST_CALC_NONE)>=RoarPost*RoarPost;
                });
            }
            for (auto const& turn : turns)
            {
                if (fire)
                {
                    float const d = fire->GetDistance2d(turn.end.x,turn.end.y,DIST_CALC_NONE);
                    float const inner = holder ? 12.f : FireClearance(bot,fire);
                    if (d<inner*inner || (holder && d>28.f*28.f)) continue;
                }
                ai::spread::Point goal{turn.end.x,turn.end.y,bot->GetPositionZ()};
                if (!partypos::TerrainOK(bot->GetMap(),goal.z+2.f,goal.x,goal.y,goal.z)
                    || !partypos::SafeFromHazards(bot,goal.x,goal.y)
                    || !GazeCovered(bot,gaze,goal.x,goal.y,goal.z)) continue;
                if (partypos::ReachedPoint2d(bot,goal.x,goal.y,1.f))
                    return botmove::Hold(bot,MovementOwner::BossMechanic);
                if (!botmove::Reserve(bot,MovementOwner::BossMechanic)) break;
                if (encounterposition::MoveToPoint(bot,goal,safe,nullptr,0.7f))
                {
                    if (!bot->movespline->Finalized() && bot->IsNonMeleeSpellCasted(false,false,true))
                        bot->InterruptNonMeleeSpells(false);
                    return true;
                }
                if (!movementplanning::Frame::Allowed()) break;
            }
            return false;
        }

        bool Evade(Player* bot, Unit* source, float radius, Creature* fire = nullptr, bool holder = false)
        {
            hazard::Hazard area;
            area.kind = hazard::HazardKind::ScriptPoint;
            area.source = source->GetObjectGuid();
            area.x = source->GetPositionX();
            area.y = source->GetPositionY();
            area.z = source->GetPositionZ();
            area.radius = radius + bot->GetObjectBoundingRadius();
            // A bystander can become the next gaze target in melee range.
            // Cover the visible approach as well as the current position.
            hazard::Hazard ahead = area;
            bool const approaching = source->GetEntry()==Thaladred && source->GetVictim()
                && source->GetVictim()!=bot && !source->movespline->Finalized();
            if (approaching)
            {
                auto const end = source->movespline->FinalDestination();
                float const dx = end.x-area.x, dy = end.y-area.y;
                float const scale = 10.f/std::max(10.f,std::hypot(dx,dy));
                ahead.x += dx*scale;
                ahead.y += dy*scale;
                ahead.radius = 16.f + bot->GetObjectBoundingRadius();
            }
            // Bystanders start later than the endpoint required of a dodge.
            // The projected lane moves with Thaladred, so reusing its edge
            // for both decisions makes the raid step every planning frame.
            bool const runner = source->GetEntry()==Thaladred && source->GetVictim()==bot;
            bool const bystander = source->GetEntry() == Thaladred && source->GetVictim()
                && source->GetVictim() != bot && !holder;
            auto blocks = [&](hazard::Hazard zone, float inset = 0.f)
            {
                zone.radius -= inset;
                return hazard::HazardBlocks(bot,zone,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            };
            // After resurrection a gaze escape can funnel the whole back
            // line into one Conflagration. Keep the escape outside the
            // caster when possible, then return to the ranged post.
            bool const escaping = bystander && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic);
            float const inset = bystander && !escaping ? 4.f : 0.f;
            if (!blocks(area,inset) && !(approaching && blocks(ahead,inset))) return false;
            // Let a running ranged cast finish before acting on a prediction.
            // Recheck each update: actual close contact, a gaze switch, fire
            // or another immediate hazard takes precedence over finishing it.
            if (bystander && !escaping && bot->IsNonMeleeSpellCasted(false,false,true)
                && !PlayerbotAI::IsTank(bot) && !bot->GetPlayerbotAI()->IsMelee(bot)
                // The route buffer is not melee reach. A pass through the
                // outer band must not cancel each new cast on the same player.
                && !source->CanReachWithMeleeAttack(bot, hazard::HAZARD_MARGIN)
                && !bot->HasAura(37018)
                && (!fire || fire->GetDistance(bot,false,DIST_CALC_NONE) >= 37.f * 37.f)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                return true;
            hazard::Hazard burn;
            if (fire)
            {
                burn.kind = hazard::HazardKind::ScriptPoint;
                burn.source = fire->GetObjectGuid();
                burn.x = fire->GetPositionX();
                burn.y = fire->GetPositionY();
                burn.z = fire->GetPositionZ();
                // A 30 yd cast selected a player 32.5 yd from her center.
                // Include combat reach without exceeding the shared dodge cap.
                burn.radius = hazard::MaxEscapeRange - hazard::HAZARD_MARGIN;
            }
            auto hazards = botmove::RouteHazards(bot);
            hazards.push_back(area);
            if (approaching) hazards.push_back(ahead);
            botmove::HazardEscapeSearch search;
            search.owner = MovementOwner::BossMechanic;
            // A short radial exit directly ahead of Thaladred remains in his
            // lane. Prefer the nearer side of that lane for other players.
            G3D::Vector3 side;
            if (fire && approaching && blocks(ahead))
            {
                float const dx = ahead.x-area.x, dy = ahead.y-area.y;
                float const sign = dx*(bot->GetPositionY()-area.y) >= dy*(bot->GetPositionX()-area.x) ? 1.f : -1.f;
                side = G3D::Vector3(area.x-sign*dy,area.y+sign*dx,area.z);
                search.towards = &side;
            }
            if (fire)
            {
                if (!holder) hazards.push_back(burn);
                // Do not use the roar circle as a landing area for a
                // bystander leaving the projected gaze lane.
                if (bystander && !bot->HasAura(6346) && RoarDue(bot))
                    if (Creature* fear = Advisor(bot,Sanguinar); fear && fear->GetVictim()!=bot)
                    {
                        hazard::Hazard roar = burn;
                        roar.source = fear->GetObjectGuid();
                        roar.x = fear->GetPositionX();
                        roar.y = fear->GetPositionY();
                        roar.z = fear->GetPositionZ();
                        hazards.push_back(roar);
                    }
                bool const healer = PlayerbotAI::IsHeal(bot);
                Team const team = healer ? Roster(bot,true) : Team{};
                auto admits = [&](Movement::PointsArray const& path)
                {
                    if (runner && !EntranceRoute(bot->GetPositionX(),path)) return false;
                    if (!FireRoute(bot,fire,holder,{bot->GetPositionX(),bot->GetPositionY(),0.f},path)) return false;
                    if (!healer) return true;
                    auto const& end = path.back();
                    for (Player* tank : {team.main, team.second, team.fire})
                        if (tank && tank->GetDistance(end.x, end.y, end.z) < 39.f
                            && tank->IsWithinLOS(end.x, end.y, end.z + bot->GetCollisionHeight()))
                            return true;
                    return false;
                };
                return botmove::EscapeFromHazards(bot,hazards,admits,search) == botmove::HazardEscape::Moving;
            }
            if (runner)
                return botmove::EscapeFromHazards(bot,hazards,[&](Movement::PointsArray const& path) {
                    return EntranceRoute(bot->GetPositionX(),path);
                },search) == botmove::HazardEscape::Moving;
            return botmove::EscapeFromHazards(bot, hazards, {}, search) == botmove::HazardEscape::Moving;
        }

        // All three introductions end in AttackClosestEnemy. The previous
        // fake death and the next advisor's immunity delimit the handoff.
        bool Waiting(Creature* c)
        {
            return c && c->IsAlive() && !c->IsInCombat() && c->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_IMMUNE_TO_PLAYER);
        }

        Creature* Next(Player* bot)
        {
            for (uint32 entry : {Thaladred,Sanguinar,Capernian,Telonicus})
            {
                Creature* c = Stored(bot,entry);
                if (!c || !c->HasAura(29266))
                    return entry != Thaladred && Waiting(c) ? c : nullptr;
            }
            return nullptr;
        }

        bool TakePost(Player* bot, spread::Point post, float tolerance,
            spread::RouteEnd end = spread::RouteEnd::Exact,
            std::function<bool(Movement::PointsArray const&)> const& admit = {})
        {
            if (partypos::ReachedPoint2d(bot,post.x,post.y,tolerance)) return false;
            if (!partypos::TerrainOK(bot->GetMap(),post.z+2.f,post.x,post.y,post.z)
                || !partypos::SafeFromHazards(bot,post.x,post.y)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            return encounterposition::MoveToPoint(bot,post,admit,nullptr,tolerance,false,nullptr,end);
        }

        // Signed one-based index: choose a direction at the gaze switch
        // and then follow adjacent floor posts until the next switch.
        constexpr XY GazeLoop[] = {
            {726,-12,0}, {722,-24,0}, {712,-31,0}, {699,-30,0},
            {689,-21,0}, {684,-8,0}, {686,6,0}, {693,18,0},
            {705,24,0}, {717,22,0}, {726,13,0}, {727,1,0}
        };
        constexpr XY Rally{708,-4,0};

        int NextPost(int step)
        {
            int const count = int(std::size(GazeLoop));
            if (step>0) return step==count ? 1 : step+1;
            return step==-1 ? -count : step+1;
        }

        // Match Turns' chase allowance (5.5 yd/s versus 7 yd/s).
        // After a knockback, a previously safe post can now be behind
        // the runner with respect to Thaladred, even across open floor.
        bool CanReachPostAhead(XY start, XY boss, XY post)
        {
            float const run = std::hypot(post.x-start.x, post.y-start.y);
            float const gap = std::hypot(boss.x-start.x, boss.y-start.y);
            return std::hypot(boss.x-post.x, boss.y-post.y) - 0.8f*run
                >= std::min(gap, GazeClearance) - 0.1f;
        }

        bool ClearOfRoar(XY start, XY post, XY const* roar)
        {
            if (!roar) return true;
            float const gap = std::hypot(start.x-roar->x,start.y-roar->y);
            return pullback::SegmentDistance(*roar,start,post) >= std::min(gap,36.f)-0.1f
                && std::hypot(post.x-roar->x,post.y-roar->y) >= 36.f;
        }

        int JoinLoop(XY start, XY boss, XY const* roar)
        {
            auto gap = [](XY a, XY b) { return std::hypot(a.x-b.x,a.y-b.y); };
            float const lead = gap(start,boss);
            float const lane = std::min(16.f,pullback::SegmentDistance(Rally,boss,start));
            int entry = 0;
            float best = 0.f;
            for (int i=1; i<=int(std::size(GazeLoop)); ++i)
            {
                XY const p = GazeLoop[i-1];
                float const run = gap(start,p);
                if (!CanReachPostAhead(start,boss,p) || !ClearOfRoar(start,p,roar)
                    || pullback::SegmentDistance(boss,start,p)<std::min(lead,14.f)-0.1f
                    || pullback::SegmentDistance(Rally,start,p)<std::min(14.f,gap(start,Rally))-0.1f
                    || pullback::SegmentDistance(Rally,boss,p)<lane-0.1f) continue;
                for (int step : {i,-i})
                {
                    XY const next = GazeLoop[std::abs(NextPost(step))-1];
                    if (!ClearOfRoar(p,next,roar)) continue;
                    // Prefer an entry that still has a lead after the turn.
                    float const room = std::min(gap(boss,p)-0.8f*run,
                        gap(boss,next)-0.8f*(run+gap(p,next)));
                    float const score = run + Approach(Rally,boss,p).Loss() + 6.f*std::max(0.f,16.f-room)
                        + 3.f*std::max(0.f,16.f-pullback::SegmentDistance(Rally,boss,p));
                    if (!entry || score<best) { best=score; entry=step; }
                }
            }
            return entry;
        }

        bool RunLoop(Player* bot, Creature* gaze, Creature* fire, bool fixated)
        {
            XY const start{bot->GetPositionX(),bot->GetPositionY(),0.f};
            XY const boss{gaze->GetPositionX(),gaze->GetPositionY(),0.f};
            // Sample outside the phase lock. A roar can become due mid-leg.
            XY center{};
            XY const* roar = nullptr;
            if (fixated && !bot->HasAura(6346) && RoarDue(bot))
                if (Creature* fear = Advisor(bot,Sanguinar))
                {
                    center = {fear->GetPositionX(),fear->GetPositionY(),0.f};
                    roar = &center;
                }
            // If his current line already runs past the firing group,
            // keep casting. Do not start a circuit just because of a gaze.
            bool const running = fixated && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic);
            bool const hold = fixated && start.x<=GazeHalfX && std::hypot(start.x-boss.x,start.y-boss.y)>(running ? 35.f : 26.f)
                && Approach(Rally,boss,start).InRange()
                && (!roar || ClearOfRoar(start,start,roar))
                && (!fire || OutsideConflagration(bot,fire))
                && partypos::SafeFromHazards(bot,start.x,start.y)
                && GazeCovered(bot,gaze,start.x,start.y,bot->GetPositionZ());
            if (hold && running)
                botmove::Hold(bot,MovementOwner::BossMechanic);
            auto allowed = [&](int n)
            {
                XY const p = GazeLoop[std::abs(n)-1];
                return CanReachPostAhead(start,boss,p) && ClearOfRoar(start,p,roar);
            };
            int step;
            {
                std::lock_guard<std::mutex> lock(guard);
                auto it = phases.find(bot->GetPlayerbotAI());
                if (it==phases.end() || it->second.instance!=bot->GetInstanceId()
                    || it->second.player!=bot->GetGUIDLow() || it->second.wave!=Wave::Advisors) return false;
                auto& route = it->second.gazeStep;
                if (!fixated || hold) { route=0; return false; }
                if (route && !allowed(route)) route=0;
                if (!route) route=JoinLoop(start,boss,roar);
                if (route)
                {
                    XY const p = GazeLoop[std::abs(route)-1];
                    if (partypos::ReachedPoint2d(bot,p.x,p.y,3.f)) route=NextPost(route);
                    if (!allowed(route)) route=0;
                }
                step=route;
            }
            // Outside the circuit use the existing flank turn until a safe
            // entry opens. Never call Kite while holding the phase mutex.
            if (!step) return Kite(bot,gaze,fire,false);
            XY const post = GazeLoop[std::abs(step)-1];
            if (!GazeCovered(bot,gaze,post.x,post.y,46.78f)) return Kite(bot,gaze,fire,false);
            float const margin = std::min(14.f,std::hypot(start.x-boss.x,start.y-boss.y))-0.1f;
            auto safe = [&](Movement::PointsArray const& path)
            {
                XY last = start;
                for (auto const& p : path)
                {
                    XY const next{p.x,p.y,0.f};
                    if (pullback::SegmentDistance(boss,last,next)<margin
                        || (roar && pullback::SegmentDistance(*roar,last,next)
                            < std::min(36.f,std::hypot(start.x-roar->x,start.y-roar->y))-0.1f)) return false;
                    last=next;
                }
                return EntranceRoute(start.x,path) && FireRoute(bot,fire,false,start,path)
                    && GazeCovered(bot,gaze,last.x,last.y,path.back().z);
            };
            if (!botmove::Reserve(bot,MovementOwner::BossMechanic)) return false;
            bool const moved = TakePost(bot,{post.x,post.y,46.78f},0.7f,spread::RouteEnd::Advance,safe);
            if (moved && !bot->movespline->Finalized() && bot->IsNonMeleeSpellCasted(false,false,true))
                bot->InterruptNonMeleeSpells(false);
            return moved;
        }

        spread::Point const PackPost{786.f,2.5f,48.73f};

        // Chasing the ranged staff drags the melee pack away from the axe.
        // Reserve movement only. At the post the tank must keep attacking,
        // casting Consecration and using ranged rescue on loose weapons.
        void KeepPackTogether(Player* bot)
        {
            if (!PlayerbotAI::IsTank(bot) || !ActiveWeapon(bot,21269)) return;
            Team const team = Roster(bot);
            if (!team.SplitWeapons() || team.pack != bot) return;
            unsigned held = 0;
            for (uint32 id : {21271u,21272u,21273u})
                if (Unit* weapon = ActiveWeapon(bot,id))
                    if (weapon->GetVictim() == bot) ++held;
            if (held < 2) return;
            if (!partypos::ReachedPoint2d(bot,PackPost.x,PackPost.y,1.5f))
                TakePost(bot,PackPost,1.5f);
            else if (partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                botmove::Hold(bot,MovementOwner::BossMechanic);
        }

        // Stay on the floor below the spawn arc. Keep the engineer's current
        // victim in place until he falls, even after a change of tanks.
        bool WeaponPost(Player* bot)
        {
            Team const team = Roster(bot);
            if (!team.main || !team.second) return false;
            spread::Point post{};
            if (team.SplitWeapons())
            {
                if (bot==team.mace) post = {778.5f,13.5f,48.73f};
                else if (bot==team.axe) post = {771.f,-1.f,48.73f};
                else if (bot==team.pack) post = PackPost;
                else return false;
            }
            else post = bot == team.second ? spread::Point{787.f,11.f,48.73f}
                                     : bot == team.main ? spread::Point{787.f,-13.f,48.73f}
                                                        : spread::Point{778.86f,2.56f,48.73f};
            return partypos::ReachedPoint2d(bot,post.x,post.y,0.7f) || TakePost(bot,post,0.7f);
        }

        spread::Point EngineerTankPost(Creature* engineer)
        {
            spread::Point post{};
            engineer->GetRespawnCoord(post.x,post.y,post.z);
            post.x -= 4.1f;
            return post;
        }

        // Telonicus switches back to ranged mode outside melee + 3 yd.
        // Face him and advance the pull only after he catches up.
        bool LeadEngineer(Player* bot, Creature* engineer)
        {
            if (!engineer || engineer->GetVictim()!=bot || !PlayerbotAI::IsTank(bot)
                || !bot->GetPlayerbotAI()->CanMove()) return false;
            Spell* cast = engineer->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && cast->m_spellInfo->Id==37036) return false;
            if (!bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))
                return false;
            constexpr float x=781.f, y=37.f;
            // After dodging a bomb the engineer can shoot indefinitely.
            // Re-enter melee on the pull side before taking another step.
            if (!engineer->CanReachWithMeleeAttack(bot))
            {
                spread::Point const center{engineer->GetPositionX(),engineer->GetPositionY(),engineer->GetPositionZ()};
                float const angle = std::atan2(y-center.y,x-center.x);
                Creature* fire = Advisor(bot,Capernian);
                Creature* fear = Advisor(bot,Sanguinar);
                bool const avoidRoar = fear && !bot->HasAura(6346) && RoarDue(bot);
                for (unsigned i : {0u,1u,7u,2u,6u,3u,5u,4u})
                {
                    auto post = spread::InnerRingPoint(center,3.f,angle,i,8);
                    if (fire)
                    {
                        float const clearance = FireClearance(bot,fire);
                        if (fire->GetDistance2d(post.x,post.y,DIST_CALC_NONE) < clearance*clearance) continue;
                    }
                    if (avoidRoar && fear->GetDistance2d(post.x,post.y,DIST_CALC_NONE) < 36.f*36.f) continue;
                    if (TakePost(bot,post,0.5f,spread::RouteEnd::Advance)) return true;
                }
                return false;
            }
            if (bot->GetVictim()!=engineer || partypos::ReachedPoint2d(bot,x,y,1.f)) return false;
            float const dx=x-bot->GetPositionX(), dy=y-bot->GetPositionY();
            float const scale=std::min(1.f,2.f/std::hypot(dx,dy));
            spread::Point goal{bot->GetPositionX()+dx*scale,bot->GetPositionY()+dy*scale,bot->GetPositionZ()};
            if (!partypos::TerrainOK(bot->GetMap(),goal.z+2.f,goal.x,goal.y,goal.z)
                || !partypos::SafeFromHazards(bot,goal.x,goal.y)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            return encounterposition::MoveToPoint(bot,goal,{},engineer,0.4f,true);
        }

        // The seven weapons initially attack the closest enemy.
        bool StageAtEngineer(Player* bot, Creature* engineer)
        {
            bool const tank = PlayerbotAI::IsTank(bot);
            Unit* victim = engineer->GetVictim();
            if (tank && victim==bot && CurrentWave(bot)==Wave::Idle) return LeadEngineer(bot,engineer);
            if (!bot->getAttackers().empty()) return false;
            if (!tank && (PlayerbotAI::IsHeal(bot) || !bot->GetPlayerbotAI()->IsMelee(bot))) return false;
            if (!victim || victim == bot || !victim->IsPlayer()) return false;
            Player* holder = static_cast<Player*>(victim);
            if (!holder->IsAlive() || holder->GetGroup() != bot->GetGroup()
                || !PlayerbotAI::IsTank(holder)) return false;

            // In P3 a dead advisor is no longer feigning death.
            Creature* fire = Stored(bot, Capernian);
            if (!fire || !fire->IsAlive() || !fire->HasAura(29266)) return false;
            // Bomb (37036) hits within five yards of the tank. A normal
            // rear attack can still be inside that circle on this small target.
            if (!tank)
            {
                if (bot->GetDistance(holder, true, DIST_CALC_NONE) >= 6.5f * 6.5f) return false;
                spread::Point const center{engineer->GetPositionX(),engineer->GetPositionY(),engineer->GetPositionZ()};
                auto const rear = spread::InnerRingPoint(center, 4.1f,
                    engineer->GetAngle(holder), 1, 2);
                return TakePost(bot, rear, 0.5f);
            }
            return WeaponPost(bot);
        }

        // Leave Capernian on her platform. The warlock is the closest
        // player at activation. Conflagration checks 30 yd plus BOTH
        // combat reaches, so a 35.6 yd caster is still a legal target.
        spread::Point const FireCorner{769.4f,-38.24f,46.78f};
        spread::Point const FireGroup{752.4f,-8.24f,46.78f};

        bool FirePost(Player* bot, bool tank)
        {
            if (tank && partypos::ReachedPoint2d(bot,FireCorner.x,FireCorner.y,0.5f)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
            {
                Creature* fire = Advisor(bot,Capernian);
                if (!fire || (bot->IsWithinDistInMap(fire,30.f) && bot->IsWithinLOSInMap(fire,true)))
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            if (bot->IsNonMeleeSpellCasted(false)) return false;
            return TakePost(bot,tank ? FireCorner : FireGroup,0.5f,spread::RouteEnd::Advance);
        }

        // Reserve the opener for the warlock. Once Capernian is active,
        // spread around her spawn, not her victim or the moving raid.
        // Preserve the slots of dead members so one death never moves a row.
        bool FirstFirePost(Player* bot, Creature* fire, Player* tank)
        {
            if (bot == tank) return FirePost(bot,true);
            enum class Lane { Ranged, Heal, Melee };
            auto lane = [](Player* p)
            {
                if (PlayerbotAI::IsHeal(p)) return Lane::Heal;
                if (PlayerbotAI::IsTank(p) || p->GetPlayerbotAI()->IsMelee(p)) return Lane::Melee;
                return Lane::Ranged;
            };
            Lane const role = lane(bot);
            if (bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            unsigned slot = 0;
            for (auto* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == tank || p == bot || !p->IsInWorld() || !p->IsInMap(bot)
                    || !p->GetPlayerbotAI() || p->isRealPlayer()) continue;
                Lane const other = lane(p);
                if (other < role || (other == role && p->GetGUIDLow() < bot->GetGUIDLow())) ++slot;
            }
            // Two damage arcs, a healing arc covering the corner, and a
            // reserve arc for melee. Adjacent posts clear the 8 yd splash.
            spread::Point center{};
            fire->GetRespawnCoord(center.x,center.y,center.z);
            constexpr unsigned healAngles[] = {102,116,130,157,171,185,201};
            float const radius = slot < 6 ? 20.f : slot < 12 ? 30.f : slot < 19 ? 42.f : 54.f;
            unsigned const angle = slot < 6 ? 70 + 30*slot : slot < 12 ? 75 + 19*(slot-6)
                : slot < 19 ? healAngles[slot-12] : 134 + 14*(slot-19);
            return TakePost(bot,spread::InnerRingPoint(center,radius,0.f,angle,360),0.5f,spread::RouteEnd::Advance);
        }

        // Use the same two healers for staging, movement and casts. Prefer
        // holy paladins, then fill vacancies from the remaining raid healers.
        bool MedicCandidate(Player* p, Player* from)
        {
            return p && p->IsAlive() && p->IsInWorld() && p->IsInMap(from)
                && !p->HasCharmer() && !p->IsBeingTeleported() && !p->IsGameMaster()
                && p->GetPlayerbotAI() && !p->isRealPlayer() && PlayerbotAI::IsHeal(p);
        }

        unsigned MedicSlot(Player* bot)
        {
            if (!MedicCandidate(bot,bot) || !bot->GetGroup()) return 2;
            // If the second paladin is missing, keep a Rebirth caster
            // within sight of the isolated engineer tank when possible.
            auto rank = [](Player* p) {
                return p->getClass()==CLASS_PALADIN ? 0 : p->getClass()==CLASS_DRUID ? 1 : 2;
            };
            unsigned slot = 0;
            for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            {
                Player* p=ref->getSource();
                if (p==bot || !MedicCandidate(p,bot)) continue;
                bool const before = rank(p)!=rank(bot) ? rank(p)<rank(bot) : p->GetGUIDLow()<bot->GetGUIDLow();
                if (before && ++slot==2) break;
            }
            return slot;
        }

        Player* ReturnPatient(Player* healer, Team const& team, bool preparing = false)
        {
            unsigned const slot = MedicSlot(healer);
            if (slot>=2) return nullptr;
            Creature* fire = Stored(healer,Capernian);
            Player* const fireTank = fire && fire->IsAlive() ? team.fire : nullptr;
            Creature* engineer = preparing ? Stored(healer,Telonicus) : Advisor(healer,Telonicus);
            if (!engineer) return (slot==0 || healer->getClass()==CLASS_PALADIN) ? fireTank : nullptr;
            Creature* prince = Actor(healer,19622);
            bool const busy = preparing || Advisor(healer,Sanguinar) || (prince && healer->CanAttack(prince));
            Player* tank = team.EngineerTank(engineer,busy);
            if (!tank) return slot==0 ? fireTank : nullptr;
            // Keep the northern medic on Telonicus when Capernian dies.
            if (!fireTank) return tank;
            return slot==0 ? fireTank : tank;
        }

        // The staff does not block Bellowing Roar. Cover the returning
        // baron tank while the priests and tanks are still together.
        bool WardBaronTank(PlayerbotAI* ai, Player* bot, bool weapons)
        {
            constexpr uint32 fearWard = 6346;
            if (bot->getClass()!=CLASS_PRIEST || PlayerbotAI::IsHeal(bot)
                || !bot->HasSpell(fearWard) || !bot->IsSpellReady(fearWard)
                || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
            if (weapons && ActiveWeapon(bot, 21270)) return false;
            Player* tank = Roster(bot, true).main;
            return tank && !tank->HasAura(fearWard) && !tank->HasAura(44863)
                && ai->CanCastSpell(fearWard, tank, 0) && ai->CastSpell(fearWard, tank);
        }

        // Summoning and clearing the pack both leave an empty focus. Only
        // the latter opens the pickup-to-resurrection positioning window.
        bool PackCleared(Player* bot, bool active)
        {
            std::lock_guard<std::mutex> lock(guard);
            auto it = phases.find(bot->GetPlayerbotAI());
            if (it==phases.end() || it->second.instance!=bot->GetInstanceId()
                || it->second.player!=bot->GetGUIDLow() || it->second.wave!=Wave::Weapons) return false;
            if (active) it->second.weaponsSeen = true;
            return !active && it->second.weaponsSeen;
        }

        // Keep one shooter in range of both the body and the tremor-covered
        // tank. An armed hunter retains the assignment after starting the CD.
        bool BaronHunter(Player* bot, Player* tank)
        {
            if (!tank || bot->getClass()!=CLASS_HUNTER) return false;
            Player* first = nullptr;
            for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            {
                Player* p=ref->getSource();
                if (!p || p->getClass()!=CLASS_HUNTER || !p->IsAlive() || !p->IsInMap(bot)
                    || !p->GetPlayerbotAI() || p->isRealPlayer() || p->HasCharmer() || !p->HasSpell(34477)) continue;
                if (p->HasAura(34477))
                {
                    if (p->getHostileRefManager().GetThreatRedirectionTarget()==tank) return p==bot;
                    continue;
                }
                if (p->IsSpellReady(34477) && (!first || p->GetGUIDLow()<first->GetGUIDLow())) first=p;
            }
            return first==bot;
        }

        bool OpenBaron(PlayerbotAI* ai, Creature* fear)
        {
            Player* bot=ai->GetBot();
            if (bot->getClass()!=CLASS_HUNTER || !bot->HasAura(34477)) return false;
            {
                std::lock_guard<std::mutex> lock(guard);
                auto it=phases.find(ai);
                if (it==phases.end() || it->second.instance!=bot->GetInstanceId()
                    || it->second.player!=bot->GetGUIDLow() || it->second.baronShot || !it->second.raisedAt
                    || WorldTimer::getMSTimeDiff(it->second.raisedAt,WorldTimer::getMSTime())>=6000) return false;
            }
            Player* tank=Roster(bot,true).main;
            if (!tank || fear->getThreatManager().getThreat(tank)>=1500.f
                || !misdirection::Shoot(ai,tank,fear)) return false;
            std::lock_guard<std::mutex> lock(guard);
            auto it=phases.find(ai);
            if (it!=phases.end()) it->second.baronShot=true;
            return true;
        }

        // Stage against the four actual bodies before resurrection. Once
        // awake, don't chase a moving gaze with the entire ranged formation.
        bool ReturnPost(Player* bot, Creature* fire, bool preparing)
        {
            Team const team = Roster(bot,preparing || Advisor(bot,Sanguinar));
            Creature* gaze = Stored(bot,Thaladred);
            Creature* fear = Stored(bot,Sanguinar);
            Creature* bomb = Stored(bot,Telonicus);
            spread::Point const opener{780.8f,-27.f,48.73f};
            if (bot == team.fire)
            {
                // The opener only wins first contact. If she walks towards
                // a healer it can end up inside her 10 yd Arcane Burst.
                if (!preparing && (fire->GetVictim()==bot
                    || fire->GetDistance2d(opener.x,opener.y,DIST_CALC_NONE)<15.f*15.f))
                {
                    float const gap = fire->GetDistance(bot,false,DIST_CALC_NONE);
                    if (gap>=15.f*15.f && gap<=30.f*30.f && bot->IsWithinLOSInMap(fire,true))
                    {
                        // Reserve even when stationary. A normal chase must not
                        // undo the firing position on the next combat tick.
                        if (partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                            botmove::Hold(bot,MovementOwner::BossMechanic);
                        return false;
                    }
                    // Leave immediate danger to Evade below. Otherwise finish
                    // the current cast and aim well inside the firing band.
                    if (gap<11.f*11.f || bot->IsNonMeleeSpellCasted(false)) return false;
                    spread::Point const center{fire->GetPositionX(),fire->GetPositionY(),fire->GetPositionZ()};
                    float const bearing = std::atan2(bot->GetPositionY()-center.y,bot->GetPositionX()-center.x);
                    for (unsigned angle : {0u,25u,335u,50u,310u})
                    {
                        auto post = spread::InnerRingPoint(center,22.f,bearing,angle,360);
                        if (gaze && gaze->IsAlive() && gaze->GetDistance2d(post.x,post.y)<20.f) continue;
                        if (TakePost(bot,post,0.5f,spread::RouteEnd::Advance)) return true;
                    }
                    return false;
                }
                // The two engineer tanks are 26 and 28 yd from her spawn.
                // Be closer at the wake-up while remaining clear of Arcane Burst.
                if (!preparing && gaze && gaze->IsAlive() && gaze->GetDistance2d(opener.x,opener.y)<20.f)
                    return false;
                if (partypos::ReachedPoint2d(bot,opener.x,opener.y,0.5f))
                {
                    // Let the warlock keep casting without following a regroup.
                    if (partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                        botmove::Hold(bot,MovementOwner::BossMechanic);
                    return preparing;
                }
                return !bot->IsNonMeleeSpellCasted(false)
                    && TakePost(bot,opener,0.5f,spread::RouteEnd::Advance);
            }
            if (PlayerbotAI::IsTank(bot))
            {
                // A gaze has no tank. The spare tank backs up the engineer
                // outside bomb range without competing for the opener.
                Creature* boss = bot == team.main ? fear : bomb;
                if (!preparing || !boss) return false;
                float const offset = bot == team.main ? -3.5f : bot == team.second ? 3.5f : -11.f;
                spread::Point post{boss->GetPositionX()+offset,boss->GetPositionY(),boss->GetPositionZ()};
                return partypos::ReachedPoint2d(bot,post.x,post.y,0.7f)
                    || TakePost(bot,post,0.7f,spread::RouteEnd::Advance);
            }

            // The warlock's healers need their own lane before the first
            // fireball. The normal rally can be over 50 yd from the opener.
            Player* patient = ReturnPatient(bot,team,preparing);
            bool const medic = patient != nullptr;
            bool const north = medic && patient != team.fire;
            // Match HealInWorkingRange, including the arrival tolerance.
            float const healReach = medic ? dpsfsm::HealingTargetRange(bot) - 1.f : 0.f;
            float const clearance = FireClearance(bot,fire);
            if (preparing && !medic)
            {
                spread::Point const entry{728.f,-12.f,46.78f};
                spread::Point const posts[] = {entry, {Rally.x,Rally.y,46.78f},
                        spread::Point{707.f,10.f,46.78f}, spread::Point{711.f,-18.f,46.78f},
                        spread::Point{719.f,-6.f,46.78f},
                        spread::Point{718.f,-14.f,46.78f}, spread::Point{717.f,5.f,46.78f},
                        spread::Point{720.f,-22.f,46.78f}, spread::Point{756.f,4.f,46.78f},
                        spread::Point{752.f,-6.f,46.78f},
                        spread::Point{755.f,-12.f,46.78f}, spread::Point{755.f,12.f,46.78f},
                        spread::Point{755.f,-18.f,46.78f}, spread::Point{755.f,18.f,46.78f},
                        spread::Point{755.f,-24.f,46.78f}, spread::Point{755.f,28.f,46.78f},
                        spread::Point{736.f,2.f,46.78f}, spread::Point{725.f,18.f,46.78f},
                        spread::Point{748.f,34.f,46.78f}, spread::Point{748.f,-34.f,46.78f},
                        spread::Point{720.f,34.f,46.78f}, spread::Point{720.f,-34.f,46.78f},
                        spread::Point{700.f,0.f,46.78f}, spread::Point{699.f,28.f,46.78f},
                        spread::Point{699.f,-28.f,46.78f}};
                // A single preferred opening can be inside the baron's
                // roar. Check the other safe posts before settling out of
                // range. Keep the firing group as close to the loop as possible.
                spread::Point const* best = nullptr;
                float bestOffset = 0.f;
                bool const redirect = fear && BaronHunter(bot,team.main);
                spread::Point const* shot = nullptr;
                for (auto const& post : posts)
                {
                    if ((gaze && gaze->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<22.f*22.f)
                        || (bomb && bomb->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<15.f*15.f)
                        || fire->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<(clearance+1.f)*(clearance+1.f)) continue;
                    float const gap2=fear ? fear->GetDistance2d(post.x,post.y,DIST_CALC_NONE) : 0.f;
                    if (fear && gap2<RoarPost*RoarPost)
                    {
                        if (redirect && !shot && gap2>=18.f*18.f && gap2<=26.f*26.f
                            && fear->IsWithinLOS(post.x,post.y,post.z+bot->GetCollisionHeight())
                            && partypos::SafeFromHazards(bot,post.x,post.y)) shot=&post;
                        continue;
                    }
                    float const offset = std::hypot(post.x-Rally.x,post.y-Rally.y);
                    float const distance = gaze ? std::sqrt(gaze->GetDistance2d(post.x,post.y,DIST_CALC_NONE)) : 0.f;
                    float const score = offset + 4.f*std::max(0.f,distance-31.f);
                    if (best && score>=bestOffset) continue;
                    if (gaze && !gaze->IsWithinLOS(post.x,post.y,post.z+bot->GetCollisionHeight())) continue;
                    best = &post;
                    bestOffset = score;
                    if (score==0.f && !redirect) break;
                }
                if (shot)
                {
                    if (!partypos::ReachedPoint2d(bot,shot->x,shot->y,1.f))
                        return TakePost(bot,*shot,1.f,spread::RouteEnd::Advance);
                    // Wait for the resurrection cast, not the last weapon.
                    if (CurrentWave(bot)==Wave::Advisors && !bot->HasAura(34477)
                        && !bot->HasGCD(nullptr) && !bot->IsNonMeleeSpellCasted(false)
                        && team.main->IsWithinDistInMap(fear,6.f) && bot->IsWithinDistInMap(team.main,30.f)
                        && bot->IsWithinLOSInMap(team.main) && !bot->GetPlayerbotAI()->SkillIssuedThisTick())
                        bot->GetPlayerbotAI()->CastSpell(34477,team.main,nullptr,false);
                    return true;
                }
                return best && (partypos::ReachedPoint2d(bot,best->x,best->y,1.f)
                    || TakePost(bot,*best,1.f,spread::RouteEnd::Advance));
            }
            if (bot->IsNonMeleeSpellCasted(false)) return false;
            // A shift during pickup can put the spawn ring inside 37018.
            spread::Point const center{fire->GetPositionX(),fire->GetPositionY(),fire->GetPositionZ()};
            // Approach the engineer from the north, with a separate southern
            // lane for the healers of the isolated warlock.
            // The northern pillar blocks the 40 yd arc to the far engineer tank.
            constexpr unsigned southPosts[] = {211, 240, 260, 280, 300, 320, 201, 185};
            constexpr unsigned northPosts[] = {124, 105, 90, 75, 60, 45, 134, 155, 60, 55};
            constexpr unsigned rangedPosts[] = {124, 134, 117, 211};
            unsigned const* posts = !medic ? rangedPosts : north ? northPosts : southPosts;
            // Both tanks can be displaced. Keep a safe healing position
            // with range and line of sight instead of chasing a moving ring.
            bool const keepMedic = medic && !preparing && bot->movespline->Finalized();
            int const count = north ? 10 : medic ? 8 : 4;
            for (int i = keepMedic ? -1 : 0; i < count; ++i)
            {
                auto post = i < 0 ? spread::Point{bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ()}
                    : spread::InnerRingPoint(center,i>=8 ? 48.f : 40.f,0.f,posts[i],360);
                if ((gaze && gaze->IsAlive() && gaze->GetDistance2d(post.x,post.y)<20.f)
                    || fire->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<(clearance+0.6f)*(clearance+0.6f)) continue;
                if (fear && (preparing || (Advisor(bot,Sanguinar) && RoarDue(bot)))
                    && fear->GetDistance2d(post.x,post.y,DIST_CALC_NONE)<RoarPost*RoarPost) continue;
                if (preparing && bomb && bomb->GetDistance2d(post.x,post.y)<15.f) continue;
                if (medic)
                {
                    auto const tank = preparing && north && bomb
                        ? spread::Point{bomb->GetPositionX()+3.5f,bomb->GetPositionY(),bomb->GetPositionZ()}
                        : preparing ? opener : spread::Point{patient->GetPositionX(),
                        patient->GetPositionY(),patient->GetPositionZ()};
                    if (!partypos::TerrainOK(bot->GetMap(),post.z+2.f,post.x,post.y,post.z)
                        || std::hypot(post.x-tank.x,post.y-tank.y,post.z-tank.z)>healReach
                        || !bot->GetMap()->IsInLineOfSight(tank.x,tank.y,tank.z+patient->GetCollisionHeight(),
                            post.x,post.y,post.z+bot->GetCollisionHeight(),true)
                        || !partypos::SafeFromHazards(bot,post.x,post.y)) continue;
                }
                if (partypos::ReachedPoint2d(bot,post.x,post.y,0.6f))
                {
                    if (medic) botmove::Hold(bot,MovementOwner::BossMechanic);
                    return preparing;
                }
                return TakePost(bot,post,0.6f,spread::RouteEnd::Advance);
            }
            return false;
        }

        // 37018 can start on any nearby player, including the other tanks.
        // The staff stops disorientation, not the initial splash or 37019.
        // Keep the baron on the stair flank. A radial exit from Capernian
        // can otherwise pull him straight into the ranged group.
        bool TankFlank(Player* bot, Advisors const& actors)
        {
            if (actors.gaze && actors.gaze->GetVictim()==bot) return false;
            spread::Point post{748.f,28.f,46.78f};
            if (actors.fear)
            {
                if (actors.fear->GetVictim()!=bot || Roster(bot,true).main!=bot) return false;
            }
            else
            {
                // Free the main tank for the prince while the off-tank
                // keeps the engineer. Approach along the outside of 37018.
                if (actors.gaze || bot!=Roster(bot).main || (actors.bomb && actors.bomb->GetVictim()==bot))
                    return false;
                post = actors.fire ? spread::Point{787.f,28.f,48.73f} : PackPost;
            }
            if (partypos::ReachedPoint2d(bot,post.x,post.y,1.f)) return false;
            XY const start{bot->GetPositionX(),bot->GetPositionY(),0.f};
            auto safe = [&](Movement::PointsArray const& path)
            {
                if (actors.gaze)
                {
                    XY const gaze{actors.gaze->GetPositionX(),actors.gaze->GetPositionY(),0.f};
                    XY last = start;
                    for (auto const& p : path)
                    {
                        XY const next{p.x,p.y,0.f};
                        if (pullback::SegmentDistance(gaze,last,next)<20.f) return false;
                        last = next;
                    }
                }
                return FireRoute(bot,actors.fire,false,start,path);
            };
            return TakePost(bot,post,1.f,spread::RouteEnd::Advance,safe);
        }

        bool ClearFireLane(Player* bot, Creature* fire, Creature* gaze)
        {
            float const clearance = FireClearance(bot,fire);
            if (fire->GetDistance(bot,false,DIST_CALC_NONE) >= clearance * clearance)
            {
                // A normal chase or regroup must not walk back into the circle.
                if (!bot->movespline->Finalized())
                {
                    auto const end = bot->movespline->FinalDestination();
                    if (fire->GetDistance2d(end.x,end.y,DIST_CALC_NONE) < clearance * clearance
                        && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                        botmove::Hold(bot,MovementOwner::BossMechanic);
                }
                return false;
            }
            // The 40-yard post is a destination. Do not interrupt a ranged
            // cast merely for crossing the buffer outside actual spell reach.
            if (OutsideConflagration(bot,fire) && bot->IsNonMeleeSpellCasted(false,false,true)
                && !PlayerbotAI::IsTank(bot) && !bot->GetPlayerbotAI()->IsMelee(bot)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                return true;
            if (!PlayerbotAI::IsHeal(bot))
            {
                if (bot->GetVictim()) bot->AttackStop();
                if (bot->IsNonMeleeSpellCasted(false,false,true))
                    bot->InterruptNonMeleeSpells(false);
            }
            // The public hazard radius is capped at 35 yd. Use a normal
            // encounter post on the outer ring, relative to the live caster.
            spread::Point const center{fire->GetPositionX(),fire->GetPositionY(),fire->GetPositionZ()};
            float const bearing = std::clamp(std::atan2(center.y-bot->GetPositionY(),
                center.x-bot->GetPositionX()),-1.f,1.f);
            for (unsigned angle : {180u,155u,205u,130u,230u})
            {
                auto post = spread::InnerRingPoint(center,40.f,bearing,angle,360);
                if (gaze && gaze->GetDistance2d(post.x,post.y)<20.f) continue;
                if (TakePost(bot,post,0.6f,spread::RouteEnd::Advance)) return true;
            }
            // Wait for the next planning frame rather than restarting DPS inside.
            return !PlayerbotAI::IsHeal(bot);
        }

        // While disorient is suppressed the burning player can still move.
        // Put the separation cost on that player, not on the entire raid.
        bool LeaveGroupWithFire(Player* bot, Creature* gaze)
        {
            auto hazards = botmove::RouteHazards(bot);
            auto avoid = [&](Unit* unit, float radius)
            {
                hazard::Hazard zone;
                zone.kind = hazard::HazardKind::ScriptPoint;
                zone.source = unit->GetObjectGuid();
                zone.x = unit->GetPositionX();
                zone.y = unit->GetPositionY();
                zone.z = unit->GetPositionZ();
                zone.radius = radius;
                hazards.push_back(zone);
            };
            if (gaze) avoid(gaze,18.f);
            for (auto* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p==bot || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive()
                    || p->IsGameMaster() || !bot->IsWithinDistInMap(p,30.f)) continue;
                avoid(p,9.f);
            }
            botmove::HazardEscapeSearch search;
            search.owner = MovementOwner::BossMechanic;
            search.localDirections = true;
            if (gaze && gaze->GetVictim()==bot)
                return botmove::EscapeFromHazards(bot,hazards,[&](Movement::PointsArray const& path) {
                    return EntranceRoute(bot->GetPositionX(),path);
                },search)==botmove::HazardEscape::Moving;
            return botmove::EscapeFromHazards(bot,hazards,{},search)==botmove::HazardEscape::Moving;
        }

        bool AvoidRoar(Player* bot, Advisors const& actors)
        {
            Creature* fear = actors.fear;
            // While burning Thaladred the ranged group never needs to
            // follow him through the baron, even between two roars.
            if (!fear || fear->GetVictim()==bot || (actors.gaze && actors.gaze->GetVictim()==bot)) return false;
            bool const holder = actors.fire && bot->getClass()==CLASS_WARLOCK && Roster(bot).fire==bot;
            bool const ranged = !holder && !PlayerbotAI::IsTank(bot)
                && !bot->GetPlayerbotAI()->IsMelee(bot) && !PlayerbotAI::IsHeal(bot);
            bool const backLine = actors.gaze && ranged;
            // Knockback can leave the last runner outside normal acquisition
            // distance. Recover to the same firing ring without forcing a pull.
            bool const rejoin = ranged && !actors.gaze && CurrentWave(bot)==Wave::Advisors
                && !bot->GetVictim() && fear->GetDistance(bot,true,DIST_CALC_COMBAT_REACH)
                    > partypos::RangedRotationRange(bot,0.f)
                && fear->GetDistance2d(bot->GetPositionX(),bot->GetPositionY(),DIST_CALC_NONE)>RoarPost*RoarPost;
            bool const due = RoarDue(bot,holder);
            if (!rejoin && (bot->HasAura(6346) || (!backLine && !due))) return false;
            if (PlayerbotAI::IsTank(bot) && Roster(bot,true).main==bot) return false;
            float const x = bot->GetPositionX(), y = bot->GetPositionY();
            float const range = fear->GetDistance2d(x,y,DIST_CALC_NONE);
            if (!rejoin && range >= 36.f*36.f)
            {
                // Allow casts, but do not resume a chase into the circle.
                if (!bot->movespline->Finalized())
                {
                    auto const end = bot->movespline->FinalDestination();
                    if (fear->GetDistance2d(end.x,end.y,DIST_CALC_NONE)<36.f*36.f
                        && partypos::SafeFromHazards(bot,x,y))
                        botmove::Hold(bot,MovementOwner::BossMechanic);
                }
                else if (range < RoarPost*RoarPost)
                    botmove::Reserve(bot,MovementOwner::BossMechanic);
                return false;
            }

            // Between roars this is only a positioning correction. Let the
            // current cast land before following the moving fear boundary.
            if ((!due || rejoin) && bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            spread::Point const center{fear->GetPositionX(),fear->GetPositionY(),fear->GetPositionZ()};
            float const angle = backLine ? std::atan2(Rally.y-center.y,Rally.x-center.x)
                : std::atan2(y-center.y,x-center.x);
            for (unsigned i : {0u,1u,15u,2u,14u,3u,13u,4u,12u})
            {
                auto const post = spread::InnerRingPoint(center,RoarPost,angle,i,16);
                if (actors.gaze && pullback::SegmentDistance(
                    {actors.gaze->GetPositionX(),actors.gaze->GetPositionY(),0.f},
                    {x,y,0.f},{post.x,post.y,0.f}) < 20.f) continue;
                if (actors.fire)
                {
                    float const d = actors.fire->GetDistance2d(post.x,post.y,DIST_CALC_NONE);
                    float const inner = holder ? 12.f : FireClearance(bot,actors.fire);
                    if (d < inner*inner || (holder && d>28.f*28.f)) continue;
                }
                if (TakePost(bot,post,0.6f,spread::RouteEnd::Advance)) return true;
            }
            return false;
        }

        spread::Point FearCenter(Player* bot)
        {
            // Keep the resurrection pickup out of Thaladred's escape lane.
            // His actual feign-death point varies with the final gaze.
            // Tank on the near side of the steps, with room for the raid
            // towards the entrance and the warlock on the opposite flank.
            spread::Point const center{753.f,10.f,46.78f};
            Creature* gaze = Stored(bot, Thaladred);
            if (!gaze || gaze->GetDistance2d(center.x, center.y) >= 32.f) return center;
            return {751.f, gaze->GetPositionY() < 0.f ? 26.f : -24.f, 46.78f};
        }

        bool PrepareAdvisor(Player* bot, Creature* next)
        {
            if (!next || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
            Team const team = Roster(bot, next->GetEntry() == Sanguinar);
            spread::Point const center{next->GetPositionX(),next->GetPositionY(),next->GetPositionZ()};
            if (next->GetEntry()!=Capernian)
            {
                Player* owner = next->GetEntry()==Telonicus && team.second ? team.second : team.main;
                // Capernian is down. Use Telonicus's introduction for both
                // idle bears, without moving the engineer's opener.
                if (next->GetEntry()==Telonicus && bot!=owner && team.SplitWeapons()
                    && (bot==team.mace || bot==team.axe) && bot->getAttackers().empty())
                    return WeaponPost(bot);
                // Keep the tremor group's tank closest, on the line to midfield.
                if (next->GetEntry()==Sanguinar)
                    return TakePost(bot,bot==owner ? spread::Point{771.f,-8.f,46.78f}
                        : spread::Point{719.f,-6.f,46.78f},1.f,spread::RouteEnd::Advance);
                if (bot!=owner) return Evade(bot,next,14.f);
                if (next->GetEntry()==Telonicus)
                    return TakePost(bot,EngineerTankPost(next),0.5f);
                return TakePost(bot,{center.x-2.5f,center.y,center.z},1.f);
            }
            return FirePost(bot,bot==team.fire);
        }
    }

    Creature* Prince(Player* bot) { return early::Actor(bot, 19622); }

    bool ScriptedOpening(Creature const* boss)
    {
        // Kael clears threat when he becomes attackable after the advisors.
        // The later transition below half health also makes him untargetable.
        return boss && boss->GetMapId() == 550 && boss->GetEntry() == 19622
            && boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)
            && boss->GetHealth() == boss->GetMaxHealth();
    }

    bool SkipHealPrediction(Creature const* boss)
    {
        if (!boss || boss->GetMapId() != 550) return false;
        // Thaladred resets threat and grants his gaze target one million
        // threat. The raid has no assigned tank building a lead on him.
        if (boss->GetEntry() == early::Thaladred) return true;

        return ScriptedOpening(boss);
    }
    Player* MainTank(Player* bot)
    {
        // A revived opener must not send the tank currently holding the prince
        // off to collect a phoenix. A target swap by the tank cannot release this duty.
        if (bot && bot->GetGroup() && bot->IsInCombat())
            if (Creature* boss = Prince(bot); boss && !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE))
                if (Unit* victim = boss->GetVictim(); victim && victim->IsPlayer())
                {
                    Player* holder = static_cast<Player*>(victim);
                    if (holder->GetGroup() == bot->GetGroup() && holder->IsAlive() && !holder->HasCharmer()
                        && !holder->IsBeingTeleported() && PlayerbotAI::IsTank(holder)) return holder;
                }
        return early::Roster(bot).main;
    }

    Player* AdvisorTank(Player* bot, Unit* target)
    {
        // Use the same assignment for the opener, tank threat and rescues.
        if (target && target->GetEntry()>=21269 && target->GetEntry()<=21274
            && bot && bot->GetMapId()==550 && target->IsInMap(bot) && target->IsAlive()
            && target->IsInCombat() && early::InWeapons(bot))
            return early::Roster(bot).WeaponTank(target->GetEntry());
        // Reserve the engineer before the first hit, just like the prep post.
        if (bot && target && target->GetEntry()==early::Telonicus && bot->GetGroup()
            && early::Advisor(bot,early::Telonicus)==target)
        {
            auto const wave = early::CurrentWave(bot);
            if (wave == Wave::Idle)
            {
                auto const team = early::Roster(bot);
                return team.second ? team.second : team.main;
            }
            if (wave != Wave::Advisors) return nullptr;
            bool const baron = early::Advisor(bot,early::Sanguinar)!=nullptr;
            Creature* prince = Prince(bot);
            bool const mainBusy = baron || (prince && bot->CanAttack(prince));
            return early::Roster(bot,baron).EngineerTank(static_cast<Creature*>(target),mainBusy);
        }
        if (!target || (target->GetEntry() != early::Capernian && target->GetEntry() != early::Sanguinar)
            || !bot || bot->GetMapId() != 550 || !bot->GetGroup()
            || early::Advisor(bot, target->GetEntry()) != target) return nullptr;
        Creature* prince = Prince(bot);
        if (!prince) return nullptr;
        // The main tank switches to the prince. Capernian keeps her own
        // threat table and her warlock until she actually dies.
        if (target->GetEntry()==early::Capernian) return early::Roster(bot).fire;
        return bot->CanAttack(prince) ? nullptr : early::Roster(bot,true).main;
    }

    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards)
    {
        // Both the first duel and the revived engineer lock the ground point
        // at cast start. The tank and nearby players must leave before GO.
        if (!bot->IsInCombat()) return;
        Creature* engineer = early::Advisor(bot, early::Telonicus);
        Spell* cast = engineer ? engineer->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!cast || cast->m_spellInfo->Id != 37036 || !(cast->m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION)) return;

        HazardPosition bomb;
        cast->m_targets.getDestination(bomb.info.x, bomb.info.y, bomb.info.z);
        bomb.first = WorldPosition(550, bomb.info.x, bomb.info.y, bomb.info.z);
        bomb.info.kind = hazard::HazardKind::GroundAoe;
        bomb.info.source = engineer->GetObjectGuid();
        bomb.info.spell = 37036;
        bomb.second = bomb.info.radius = 5.f + bot->GetObjectBoundingRadius();
        hazards.push_back(bomb);
    }

    // The marked main tank, engineer pickup and fire tank are separated
    // before the advisors rise. Keep dead candidates in this ranking for
    // Rebirth, even though active combat ownership has already moved on.
    bool PriorityRevival(Player* member)
    {
        if (!member || member->GetMapId()!=550 || !member->IsInWorld() || !member->GetGroup()
            || member->IsGameMaster() || member->HasCharmer() || member->IsBeingTeleported()) return false;
        Creature* prince = early::Stored(member,19622);
        if (!prince || !prince->IsAlive() || !member->IsWithinDistInMap(prince,105.f)) return false;
        if (member->GetGroup()->GetMainTankGuid()==member->GetObjectGuid() || PlayerbotAI::IsTank(member)) return true;
        if (member->getClass()!=CLASS_WARLOCK || !member->GetPlayerbotAI() || member->isRealPlayer()) return false;
        if (member->IsAlive()) return early::Roster(member).fire==member;
        for (auto* ref=member->GetGroup()->GetFirstMember(); ref; ref=ref->next())
        {
            Player* p=ref->getSource();
            if (p && p->getClass()==CLASS_WARLOCK && p->GetGUIDLow()<member->GetGUIDLow()
                && p->IsInWorld() && p->IsInMap(member) && p->GetPlayerbotAI() && !p->isRealPlayer()
                && !p->IsGameMaster() && !PlayerbotAI::IsTank(p)) return false;
        }
        return true;
    }

    bool FireGearFor(Player* bot)
    {
        // Gear is selected during preparation, before the prince is in combat.
        if (!bot || bot->getClass()!=CLASS_WARLOCK || !bot->IsInWorld()
            || bot->GetMapId()!=550 || !bot->GetGroup()) return false;
        Creature* prince = early::Stored(bot,19622);
        return prince && prince->IsAlive() && bot->IsWithinDistInMap(prince,105.f)
            && early::Roster(bot).fire==bot;
    }

    // Reserve the designated warlock's health from the resurrection
    // announcement until Capernian dies, including the two-second wake-up.
    bool ReserveFireTankHealth(Player* bot)
    {
        if (!bot || bot->GetMapId()!=550 || !bot->GetGroup()) return false;
        Creature* prince = Prince(bot);
        return prince && early::CurrentWave(bot)==Wave::Advisors
            && early::ReturningFireTank(bot)==bot;
    }

    Player* AdvisorPatient(Player* healer)
    {
        if (!healer || healer->GetMapId()!=550 || !healer->GetGroup()) return nullptr;
        Creature* prince = Prince(healer);
        if (!prince) return nullptr;
        Wave const wave = early::CurrentWave(healer);
        if (wave == Wave::Advisors)
            return early::ReturnPatient(healer,early::Roster(healer,early::Advisor(healer,early::Sanguinar)!=nullptr));
        if (healer->getClass()!=CLASS_PALADIN) return nullptr;
        if (healer->CanAttack(prince)) return nullptr;
        // P1 only. A fireball can still be in flight when the victim clears.
        if (early::Advisor(healer,early::Capernian)
            && early::Waiting(early::Stored(healer,early::Telonicus)))
            return early::Roster(healer).fire;

        // During the weapon wave the blades can switch tanks several times.
        // Follow their actual victim only while a friendly tank holds them.
        Unit* source = nullptr;
        if (wave == Wave::Weapons)
            source = early::ActiveWeapon(healer, 21271);
        else
        {
            source = early::Advisor(healer,early::Telonicus);
            Creature* fire = source ? early::Stored(healer,early::Capernian) : nullptr;
            if (!fire || !fire->IsAlive() || !fire->HasAura(29266)) return nullptr;
        }
        Unit* victim = source ? source->GetVictim() : nullptr;
        if (!victim || !victim->IsPlayer()) return nullptr;
        Player* tank = static_cast<Player*>(victim);
        return tank->GetGroup()==healer->GetGroup() && tank->IsAlive() && !tank->HasCharmer()
            && PlayerbotAI::IsTank(tank) ? tank : nullptr;
    }

    bool AllowsAdvisor(Player* bot, Unit* target)
    {
        if (!bot || !target || bot->GetMapId() != 550 || target->GetTypeId() != TYPEID_UNIT) return true;
        if (target->GetEntry()==21268 && PlayerbotAI::IsTank(bot) && early::InWeapons(bot))
            return early::WeaponFocus(bot)==21268;
        // Ordinary target selection can fall back to another advisor when
        // the focus is out of range. Keep that fallback on the same kill step.
        uint32 const entry = target->GetEntry();
        if ((entry == early::Thaladred || entry == early::Sanguinar
                || entry == early::Capernian || entry == early::Telonicus)
            && bot->GetPlayerbotAI() && !PlayerbotAI::IsTank(bot)
            && early::CurrentWave(bot) == Wave::Advisors
            && early::Advisors(bot).Assigned(bot) != target) return false;
        if (entry == early::Thaladred)
            return target->GetVictim() != bot && (!bot->GetPlayerbotAI()
                || (!PlayerbotAI::IsTank(bot) && !bot->GetPlayerbotAI()->IsMelee(bot)));
        if ((entry == early::Sanguinar || entry == early::Telonicus) && PlayerbotAI::IsTank(bot))
            if (Player* owner = AdvisorTank(bot, target)) return owner == bot;
        if (target->GetEntry() != early::Capernian) return true;
        if (early::Waiting(early::Stored(bot,early::Telonicus)))
            return !bot->GetPlayerbotAI() || (!PlayerbotAI::IsTank(bot)
                && !PlayerbotAI::IsHeal(bot) && !bot->GetPlayerbotAI()->IsMelee(bot));
        return !bot->GetPlayerbotAI() || (early::LongShot(bot) && early::OutsideConflagration(bot,target))
            || (bot->getClass() == CLASS_WARLOCK && early::Roster(bot).fire == bot);
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        if (!bot || bot->GetMapId() != 550 || !bot->IsInCombat() || !PlayerbotAI::IsTank(bot)) return false;
        Creature* prince = Prince(bot);
        if (!prince || bot->CanAttack(prince)) return false;
        early::Advisors const actors(bot);
        if (!actors.Active()) return early::WeaponPickup(bot, targets);
        if (Creature* assigned = actors.Assigned(bot))
            if (assigned == actors.fear || assigned == actors.bomb) targets.push_back(assigned);
        return true;
    }

    Unit* WingsPickup(Player* bot)
    {
        if (!bot || bot->GetMapId()!=550 || bot->getClass()!=CLASS_PALADIN
            || !PlayerbotAI::IsTank(bot) || !early::InWeapons(bot)) return nullptr;
        early::Team const team = early::Roster(bot);
        if (team.SplitWeapons() && team.pack != bot) return nullptr;
        Unit* weapon = early::ActiveWeapon(bot,21270);
        if (weapon && team.SplitWeapons()) weapon = early::ActiveWeapon(bot,21273);
        return weapon && bot->IsWithinDistInMap(weapon,12.f) && bot->CanAttack(weapon) ? weapon : nullptr;
    }

    bool Priority(Player* bot, Unit* target)
    {
        if (!target || !bot || !bot->IsInWorld() || bot->GetMapId() != 550 || !target->IsInMap(bot)
            || !bot->IsInCombat() || !target->IsAlive() || !target->IsInCombat()) return false;
        switch (target->GetEntry())
        {
            case 21268: case 21269: case 21270: case 21271:
            case 21272: case 21273: case 21274:
                if (!early::InWeapons(bot)) return false;
                // Keep the bow out of tank pickup even when its victim needs cover.
                if (PlayerbotAI::IsTank(bot))
                {
                    auto const team = early::Roster(bot);
                    if (!team.SplitWeapons()) return target->GetEntry()==21270;
                    return bot==team.WeaponTank(target->GetEntry());
                }
                // Single-target damage starts on the bow. The Infuser's
                // assigned hunter can still refresh Aimed Shot off target.
                if (early::ActiveWeapon(bot,21268)) return target->GetEntry()==21268;
                return target->GetEntry() == early::WeaponFocus(bot, bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot));
            case early::Thaladred:
            case early::Sanguinar:
            case early::Capernian:
            case early::Telonicus:
            {
                Creature* prince = Prince(bot);
                return prince && (!bot->CanAttack(prince) || early::CurrentWave(bot)==Wave::Advisors)
                    && (target->GetEntry()!=early::Capernian
                    || AllowsAdvisor(bot,target)) && early::Advisors(bot).Assigned(bot) == target;
            }
            default: return false;
        }
    }

    bool WeaponBurst(Player* bot, Unit* target)
    {
        return bot && target && target->GetEntry()>=21268 && target->GetEntry()<=21274
            && !PlayerbotAI::IsTank(bot) && Priority(bot,target);
    }

    bool WeaponsActive(Player* bot)
    {
        return bot && bot->GetMapId() == 550 && bot->IsInCombat() && early::InWeapons(bot);
    }

    Unit* WeaponDamageFocus(Player* bot, std::function<Unit*()> const& priority, bool& areaFirst)
    {
        if (!WeaponsActive(bot))
            return nullptr;
        Unit* focus = priority();
        if (!focus || focus->GetEntry() < 21268 || focus->GetEntry() > 21274 || !Priority(bot, focus))
            return nullptr;
        if (focus->GetEntry() != 21268)
        {
            // Restore the normal multi-DoT layer for shadow priests.
            if (bot->getClass() == CLASS_PRIEST) return nullptr;
            areaFirst = true;
            return focus;
        }

        // Keep the bow as the fallback even when an area cast fails its
        // per-target threat or range check. Never count the bow in the pack.
        areaFirst = false;
        if (bot->getClass() == CLASS_MAGE || bot->getClass() == CLASS_WARLOCK)
        {
            unsigned secured = 0;
            for (uint32 id = 21269; id <= 21274; ++id)
                if (Unit* weapon = early::ActiveWeapon(bot, id))
                    if (tanksplit::SecuredByParty(bot, weapon) && ++secured == 3)
                    {
                        areaFirst = true;
                        break;
                    }
        }
        return focus;
    }

    static bool HunterAutoShot(Player* bot)
    {
        Spell* repeat = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL);
        return bot->getClass() == CLASS_HUNTER && repeat && repeat->m_spellInfo->Id == 75;
    }

    // Only a real equipped, usable item may provide a weapon ability. Spell
    // indices are the original item slots (the staff's use is not slot zero).
    bool UseEquipped(PlayerbotAI* ai, unsigned entry, Unit* target)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || target != bot || !bot->IsAlive() || bot->GetMapId() != 550
            || !bot->GetSession() || !Prince(bot)) return false;
        bool const makeArrows = entry == 30318 && HunterAutoShot(bot);
        if (bot->IsNonMeleeSpellCasted(false, false, makeArrows)) return false;
        Item* item = bot->GetItemByEntry(entry);
        if (!item || !item->IsEquipped() || bot->CanUseItem(item) != EQUIP_ERR_OK) return false;
        auto const* proto = item->GetProto();
        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            auto const& spell = proto->Spells[i];
            if (!spell.SpellId || spell.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE) continue;
            // A nearby staff's projected field is lost on splitting up.
            // Only this wielder's own field counts as having used the item.
            auto active = [&]() {
                return entry == 30313 ? bot->GetSpellAuraHolder(spell.SpellId,bot->GetObjectGuid()) != nullptr
                                      : bot->HasAura(spell.SpellId);
            };
            if (!bot->IsSpellReady(spell.SpellId, proto) || active()) return false;
            SpellCastTargets targets;
            targets.setUnitTarget(target);
            WorldPacket packet(CMSG_USE_ITEM, 24);
            packet << item->GetBagSlot() << item->GetSlot() << i << uint8(0) << item->GetObjectGuid();
            targets.write(packet);
            if (makeArrows) bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            bot->GetSession()->HandleUseItemOpcode(packet);
            return entry == 30318 ? bot->HasItemCount(30320, 1) : active();
        }
        return false;
    }

    namespace early
    {
        struct Weapon
        {
            uint32 source, item;
        };
        constexpr Weapon weapons[] = {
            {21273, 30314},
            {21274, 30313},
            {21270, 30317},
            {21271, 30312},
            {21269, 30316},
            {21268, 30318},
            {21272, 30311}
        };

        uint8 WantedSlot(unsigned item, unsigned cls, bool tank, bool healer, bool melee, bool dual)
        {
            if (tank)
            {
                // A bear can project its own field after splitting from the casters.
                if (cls == CLASS_DRUID) return item == 30313 ? EQUIPMENT_SLOT_MAINHAND : uint8(NULL_SLOT);
                if (cls != CLASS_WARRIOR && cls != CLASS_PALADIN) return NULL_SLOT;
                if (item == 30314) return EQUIPMENT_SLOT_OFFHAND;
                return item == 30311 ? EQUIPMENT_SLOT_MAINHAND : uint8(NULL_SLOT);
            }
            if (healer) return item == 30317 ? EQUIPMENT_SLOT_MAINHAND : uint8(NULL_SLOT);
            if (cls == CLASS_HUNTER)
            {
                if (item == 30312) return EQUIPMENT_SLOT_MAINHAND;
                return item == 30318 ? EQUIPMENT_SLOT_RANGED : uint8(NULL_SLOT);
            }
            if (!melee || cls == CLASS_DRUID) return item == 30313 ? EQUIPMENT_SLOT_MAINHAND : uint8(NULL_SLOT);
            if (dual && (cls == CLASS_ROGUE || cls == CLASS_WARRIOR || cls == CLASS_SHAMAN))
            {
                if (item == 30312) return EQUIPMENT_SLOT_MAINHAND;
                if (item == 30311) return EQUIPMENT_SLOT_OFFHAND;
                return NULL_SLOT;
            }
            return item == 30316 ? EQUIPMENT_SLOT_MAINHAND : uint8(NULL_SLOT);
        }

        Item* Hand(Player* bot, uint8 slot) { return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot); }

        struct Loadout
        {
            std::array<ObjectGuid, 3> before{}, temporary{};
            uint32 ammo = 0;
        };
        std::mutex gearMutex;
        std::map<ObjectGuid, Loadout> gear;
        std::atomic<bool> pending{false};

        bool Equip(Player* bot, Item* item, uint8 slot)
        {
            if (!item || item->IsEquipped() || !Hand(bot, slot)) return false;
            uint16 dest = 0;
            if (bot->CanEquipItem(slot, dest, item, true) != EQUIP_ERR_OK) return false;
            Loadout old;
            for (uint8 i = 0; i < 3; ++i)
                if (Item* held = Hand(bot, EQUIPMENT_SLOT_MAINHAND + i)) old.before[i] = held->GetObjectGuid();
            old.ammo = bot->GetUInt32Value(PLAYER_AMMO_ID);
            ObjectGuid const id = item->GetObjectGuid();
            bot->SwapItem(item->GetPos(), dest);
            if (!Hand(bot, slot) || Hand(bot, slot)->GetObjectGuid() != id) return false;
            if (item->GetEntry() == 30317 && PlayerbotAI::PullAdmissionTraceEnabled())
                sLog.outString("[KAEL-MACE] instance=%u guid=%u regen=%u healing=%u trigger=%u",
                    bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->HasAura(36411)),
                    uint32(bot->HasAura(36387)), uint32(bot->HasAura(36488)));
            std::lock_guard<std::mutex> lock(gearMutex);
            auto& record = gear.emplace(bot->GetObjectGuid(), old).first->second;
            record.temporary[slot - EQUIPMENT_SLOT_MAINHAND] = id;
            pending.store(true);
            return true;
        }

        bool Restore(Player* bot)
        {
            if (!pending.load() || !bot->IsAlive() || bot->IsInCombat() || bot->IsNonMeleeSpellCasted(false))
                return false;
            Loadout old;
            {
                std::lock_guard<std::mutex> lock(gearMutex);
                auto it = gear.find(bot->GetObjectGuid());
                if (it == gear.end()) return false;
                old = it->second;
            }
            // A two-handed swap can also stow an offhand. Restore only our
            // replacements or empty slots, never overwrite a later manual equip.
            for (uint8 i = 0; i < 3; ++i)
            {
                if (!old.before[i]) continue;
                uint8 const slot = EQUIPMENT_SLOT_MAINHAND + i;
                Item* held = Hand(bot, slot);
                if (held && held->GetObjectGuid() != old.temporary[i]) continue;
                if (!held && !old.temporary[i] && !(i == 1 && old.temporary[0])) continue;
                Item* original = bot->GetItemByGuid(old.before[i]);
                if (!original || original->IsEquipped()) continue;
                uint16 dest = 0;
                if (bot->CanEquipItem(slot, dest, original, held != nullptr) != EQUIP_ERR_OK) return false;
                bot->SwapItem(original->GetPos(), dest);
                return Hand(bot, slot) == original;
            }
            if (old.temporary[2] && bot->GetUInt32Value(PLAYER_AMMO_ID) == 30319)
            {
                if (old.ammo && bot->HasItemCount(old.ammo, 1)) bot->SetAmmo(old.ammo);
                else bot->RemoveAmmo();
            }
            std::lock_guard<std::mutex> lock(gearMutex);
            gear.erase(bot->GetObjectGuid());
            pending.store(!gear.empty());
            return false;
        }

        bool LootSlot(Player* bot, ObjectGuid guid, uint32 item)
        {
            Loot* loot = sLootMgr.GetLoot(bot, guid);
            if (!loot || !loot->CanLoot(bot)) return false;
            LootItemList items;
            loot->GetLootItemsListFor(bot, items);
            for (auto* row : items)
            {
                if (row->itemId != item || row->isBlocked || row->lootSlot > 255) continue;
                auto const kind = row->GetSlotTypeForSharedLoot(bot, loot);
                if (kind != LOOT_SLOT_NORMAL && kind != LOOT_SLOT_OWNER) continue;
                ItemPosCountVec dest;
                if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, row->count) != EQUIP_ERR_OK) continue;
                uint8 const index = uint8(row->lootSlot);
                if (guid.IsCreature())
                {
                    WorldPacket open(CMSG_LOOT, 8);
                    open << guid;
                    bot->GetSession()->HandleLootOpcode(open);
                }
                if (bot->GetLootGuid() != guid) return false;
                WorldPacket store(CMSG_AUTOSTORE_LOOT_ITEM, 1);
                store << index;
                bot->GetSession()->HandleAutostoreLootItemOpcode(store);
                return bot->HasItemCount(item, 1);
            }
            return false;
        }

        void Release(Player* bot, ObjectGuid guid)
        {
            if (bot->GetLootGuid() != guid) return;
            WorldPacket close(CMSG_LOOT_RELEASE, 8);
            close << guid;
            bot->GetSession()->HandleLootReleaseOpcode(close);
        }

        bool Arrows(PlayerbotAI* ai, Player* bot, Item* bow)
        {
            if (Hand(bot, EQUIPMENT_SLOT_RANGED) != bow) return false;
            if (bot->GetUInt32Value(PLAYER_AMMO_ID) == 30319 && bot->HasItemCount(30319, 1)) return false;
            if (bot->HasItemCount(30319, 1))
            {
                if (bot->CanUseAmmo(30319) != EQUIP_ERR_OK) return false;
                bot->SetAmmo(30319);
                uint32 const ammo = bot->GetUInt32Value(PLAYER_AMMO_ID);
                if (ammo == 30319 && PlayerbotAI::PullAdmissionTraceEnabled())
                    sLog.outString("[KAEL-AMMO] instance=%u guid=%u bow=%u ammo=%u count=%u",
                        bot->GetInstanceId(), bot->GetGUIDLow(), bow->GetEntry(),
                        ammo, bot->GetItemCount(ammo));
                return ammo == 30319;
            }
            if (Item* bundle = bot->GetItemByEntry(30320))
            {
                ObjectGuid const guid = bundle->GetObjectGuid();
                WorldPacket open(CMSG_OPEN_ITEM, 2);
                open << bundle->GetBagSlot() << bundle->GetSlot();
                bot->GetSession()->HandleOpenItemOpcode(open);
                bool const got = LootSlot(bot, guid, 30319);
                Release(bot, guid);
                return got;
            }
            return UseEquipped(ai, 30318, bot);
        }

        bool EquipWeapons(PlayerbotAI* ai, Player* bot, bool nearbyOnly = false)
        {
            // Auto Shot can remain queued through the entire 60-second loot window.
            // Leave it running during the approach and the actual loot request.
            bool const autoShot = HunterAutoShot(bot);
            if (bot->GetLootGuid() || !bot->GetSession() || bot->IsNonMeleeSpellCasted(false, false, autoShot)
                || bot->IsStunned() || !bot->IsStandState()) return false;
            bool const tank = PlayerbotAI::IsTank(bot);
            bool const heal = PlayerbotAI::IsHeal(bot);
            bool const melee = ai->IsMelee(bot);
            bool const dual = bot->CanDualWield();
            std::vector<uint32> missing;
            for (Weapon const& w : weapons)
            {
                uint8 const slot = WantedSlot(w.item, bot->getClass(), tank, heal, melee, dual);
                if (slot == NULL_SLOT || !Hand(bot, slot)) continue;
                if (Item* item = bot->GetItemByEntry(w.item))
                {
                    if (item->IsEquipped())
                    {
                        if (w.item == 30318 && Arrows(ai, bot, item)) return true;

                    }
                    else
                    {
                        if (autoShot && w.item == 30318)
                            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                        if (Equip(bot, item, slot)) return true;
                    }
                    continue;
                }
                auto const* proto = sItemStorage.LookupEntry<ItemPrototype>(w.item);
                ItemPosCountVec dest;
                if (proto && bot->CanUseItem(proto) == EQUIP_ERR_OK
                    && bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, w.item, 1) == EQUIP_ERR_OK)
                    missing.push_back(w.source);
            }
            if (missing.empty()) return false;

            // Only P2 corpses, in this room, with an actual personal loot right.
            CreatureList bodies;
            GetCreatureListWithEntryInGrid(bodies, bot, missing, nearbyOnly ? 4.f : 80.f);
            Creature* best = nullptr;
            uint32 wanted = 0;
            for (Creature* corpse : bodies)
            {
                if (corpse->IsAlive() || !corpse->m_loot || !corpse->m_loot->CanLoot(bot)) continue;
                LootItemList items;
                corpse->m_loot->GetLootItemsListFor(bot, items);
                for (Weapon const& w : weapons)
                {
                    if (corpse->GetEntry() != w.source) continue;
                    for (LootItem const* item : items)
                        if (item->itemId == w.item && !item->isBlocked
                            && (!best || (bot->getClass()==CLASS_HUNTER && wanted!=w.item
                                ? w.item==30318 : bot->GetDistance(corpse)<bot->GetDistance(best))))
                        {
                            best = corpse;
                            wanted = w.item;
                        }
                }
            }
            if (!best) return false;
            if (bot->GetDistance(best, true, DIST_CALC_NONE) > 4.f * 4.f)
            {
                // Do not drag a tanked weapon away or interrupt ongoing healing.
                if (nearbyOnly || ((tank || heal) && !bot->getAttackers().empty())) return false;
                MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                // A weapon killed at its summon point can remain suspended.
                // Approach on the floor, then check actual 3D loot range as usual.
                float x, y, z = best->GetPositionZ();
                best->GetNearPoint2d(x, y, 2.f, best->GetAngle(bot));
                if (!bot->GetMap()->GetHeightInRange(x, y, z)
                    || best->GetDistance(x, y, z, DIST_CALC_NONE) > 4.f * 4.f) return false;
                return botmove::MoveTo(bot, x, y, z);
            }
            auto const guid = best->GetObjectGuid();
            bool const got = LootSlot(bot, guid, wanted);
            Release(bot, guid);
            return got;
        }
    }

    bool TickAdvisorsAndWeapons(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || bot->isRealPlayer() || !bot->IsAlive()) return false;
        // A combat resurrection can leave a tank out of combat until the
        // weapons engage the zone. Rejoin during the engineer handoff.
        if (!bot->IsInCombat())
        {
            if (bot->GetMapId()==550 && bot->GetGroup() && PlayerbotAI::IsTank(bot) && Prince(bot))
            {
                Creature* engineer = early::Stored(bot,early::Telonicus);
                if (engineer && engineer->IsAlive() && (engineer->HasAura(29266)
                    || early::Advisor(bot,early::Telonicus)) && early::CurrentWave(bot)==Wave::Idle)
                {
                    Creature* fire = early::Stored(bot,early::Capernian);
                    if (fire && fire->HasAura(29266)) return early::WeaponPost(bot);
                }
            }
            return early::Restore(bot);
        }
        if (bot->GetMapId() != 550 || !bot->GetGroup()) return false;
        Creature* prince = Prince(bot);
        if (!prince) return false;
        if (Item* staff = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            if (staff->GetEntry() == 30313 && UseEquipped(ai, 30313, bot)) return true;
        bool const overlap = bot->CanAttack(prince);
        if (overlap && early::CurrentWave(bot) != Wave::Advisors) return false;
        early::Advisors const actors(bot);
        if (overlap)
        {
            if (!actors.Active()) { Forget(ai); return false; }
            // Keep the main tank on the prince and leave phoenix pickup to LateTanks.
            if (PlayerbotAI::IsTank(bot)) return false;
        }
        if (!actors.Active())
        {
            Wave const wave = early::CurrentWave(bot);
            if (wave == Wave::Idle)
            {
                Creature* engineer = early::Stored(bot,early::Telonicus);
                if (engineer && engineer->HasAura(29266))
                {
                    // Recover a missed summon packet after a combat resurrection.
                    if (early::WeaponFocus(bot))
                        EnterWave(bot,ai,Wave::Weapons);
                    else if (bot->getAttackers().empty())
                    {
                        if (PlayerbotAI::IsTank(bot)) return early::WeaponPost(bot);
                        // Clear the nearest-enemy pickup lanes after Telonicus
                        // falls. Use the near side of the platform, not the stairs.
                        float const x = bot->GetPositionX(), y = bot->GetPositionY();
                        if (x>768.f && x<813.f && std::abs(y)<39.f
                            && !bot->IsNonMeleeSpellCasted(false))
                        {
                            spread::Point const post = x<791.f
                                ? spread::Point{767.5f,std::clamp(y,-12.f,12.f),48.73f}
                                : spread::Point{813.5f,std::clamp(y,-3.f,5.f),48.73f};
                            return early::TakePost(bot,post,0.6f);
                        }
                    }
                    return false;
                }
                return early::PrepareAdvisor(bot,early::Next(bot));
            }
            if (wave == Wave::Advisors)
            {
                if (early::EquipWeapons(ai, bot, true)) return true;
                if (!early::WeaponFocus(bot))
                    if (Creature* fire = early::Stored(bot,early::Capernian))
                        if (fire->IsAlive()) return early::ReturnPost(bot,fire,true);
                return false;
            }
            // The weapons are summons, so the normal boss-only trigger misses
            // this pickup. Use the first available global while the mace lives.
            constexpr uint32 wings = 31884;
            if (wave == Wave::Weapons && bot->getClass() == CLASS_PALADIN && PlayerbotAI::IsTank(bot)
                && bot->HasSpell(wings) && bot->IsSpellReady(wings) && !bot->HasAura(wings)
                && !bot->HasAura(25771) && !bot->HasGCD(nullptr) && !ai->SkillIssuedThisTick()
                && !bot->IsNonMeleeSpellCasted(false) && WingsPickup(bot)
                && ai->CastSpell(wings, bot, nullptr, false)) return true;
            // The staff normally casts from range. Only close the gap when
            // its chase cannot reach its tank, before evade regeneration.
            if (wave == Wave::Weapons && PlayerbotAI::IsTank(bot) && ai->CanMove())
                if (Unit* staff = early::ActiveWeapon(bot,21274))
                    if (staff->GetVictim() == bot && staff->GetCombatManager().GetEvadeTimer()
                        && !bot->CanReachWithMeleeAttack(staff))
                    {
                        MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                        if (botmove::MoveTo(bot, staff, 2.f)) return true;
                    }
            Unit* victim = bot->GetVictim();
            if (early::EquipWeapons(ai, bot)) return true;
            if (wave == Wave::Weapons)
            {
                bool const active = early::WeaponFocus(bot) != 0;
                bool const cleared = early::PackCleared(bot, active);
                if ((active || cleared) && early::WardBaronTank(ai, bot, true)) return true;
                if (cleared)
                    if (Creature* fire = early::Stored(bot,early::Capernian))
                        if (fire->IsAlive()) return early::ReturnPost(bot,fire,true);
                if (bot->getClass()==CLASS_PALADIN)
                {
                    early::KeepPackTogether(bot);
                    if (early::CoverBow(ai,bot)) return true;
                }
                if (bot->getClass()==CLASS_HUNTER && early::WeaponAimedShot(ai,bot)) return true;
            }

            // Shield Bash picks a nearby caster even when a tank holds the
            // Bulwark. Leave melee range before planting another Seed.
            if (bot->getClass() == CLASS_WARLOCK)
                if (Unit* shield = early::ActiveWeapon(bot, 21273))
                    if (shield->GetVictim() != bot)
                    {
                        // A ten-yard exit can still be inside the ranged
                        // rotation's minimum on the adjacent Seed target.
                        // Clear the packed weapons together, without moving
                        // an active cast just to improve its next position.
                        bool const packed = victim && victim->IsAlive()
                            && victim->GetEntry() >= 21268 && victim->GetEntry() <= 21274
                            && victim->GetDistance(shield, true, DIST_CALC_NONE) <= 5.f * 5.f
                            && !bot->IsNonMeleeSpellCasted(false);
                        return early::Evade(bot, shield, packed ? 21.f : 10.f);
                    }
            return false;
        }
        // Gaze owns movement, not the combat update. Leave the route to
        // BossMechanic and let the normal rotation handle attacks and
        // instant casts without running another advisor positioning rule.
        if (actors.gaze)
        {
            bool const fixated = actors.gaze->GetVictim() == bot;
            if (fixated && !bot->movespline->Finalized()
                && bot->movespline->FinalDestination().x > std::max(early::GazeHalfX,bot->GetPositionX()))
                botmove::Hold(bot,MovementOwner::BossMechanic);
            if (bot->GetVictim() == actors.gaze && !AllowsAdvisor(bot, actors.gaze)) bot->AttackStop();
            bool const holder = actors.fire && bot->getClass()==CLASS_WARLOCK && bot==early::Roster(bot).fire;
            // A distant gaze must not cancel the warlock's opening Searing Pain.
            // Start circling 12 yd before the 23 yd emergency escape band.
            if (!holder && early::CurrentWave(bot)==Wave::Advisors)
            {
                // A tank already holding a second advisor is outside the
                // loop. Do not run towards Thaladred or drag that advisor
                // through the raid. Use the outer flank instead.
                bool const tanking = PlayerbotAI::IsTank(bot) && ((actors.fear && actors.fear->GetVictim()==bot)
                    || (actors.bomb && actors.bomb->GetVictim()==bot));
                if (early::RunLoop(bot,actors.gaze,actors.fire,fixated && !tanking)) return false;
                // A stationary tank was moving only to the edge of the
                // emergency circle. Start a full flank turn before contact.
                if (fixated && tanking && actors.gaze->GetDistance(bot,false,DIST_CALC_NONE)<=35.f*35.f
                    && early::Kite(bot,actors.gaze,actors.fire,false)) return false;
            }
            else if (fixated && (!holder || actors.gaze->GetDistance(bot,false,DIST_CALC_NONE) <= 35.f*35.f)
                && early::Kite(bot,actors.gaze,actors.fire,holder)) return false;
            if (early::Evade(bot,actors.gaze,fixated ? 23.f : 18.f,actors.fire,holder)) return false;
            if (fixated)
            {
                // A holding runner must not inherit the next advisor's chase.
                if (bot->HasAura(37018) && early::CurrentWave(bot)==Wave::Advisors
                    && early::LeaveGroupWithFire(bot,actors.gaze)) return true;
                botmove::Reserve(bot,MovementOwner::BossMechanic);
                return false;
            }
        }
        if (bot->HasAura(37018) && early::CurrentWave(bot)==Wave::Advisors
            && early::LeaveGroupWithFire(bot,actors.gaze)) return true;
        if (!overlap && PlayerbotAI::IsTank(bot) && early::CurrentWave(bot)==Wave::Advisors
            && early::TankFlank(bot,actors)) return true;
        if (actors.fire && early::CurrentWave(bot)==Wave::Advisors
            && (bot->getClass()!=CLASS_WARLOCK || bot!=early::Roster(bot).fire)
            && early::ClearFireLane(bot,actors.fire,actors.gaze)) return true;
        // Thaladred can reverse direction on every gaze. End an old ranged
        // approach as soon as this firing position works, before it carries
        // the shooter down his return lane. Let the rotation fire this tick.
        if (actors.gaze && early::CurrentWave(bot)==Wave::Advisors
            && actors.gaze->GetVictim()!=bot && !bot->movespline->Finalized()
            && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Combat)
            && !PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot) && !ai->IsMelee(bot)
            && actors.Assigned(bot)==actors.gaze)
        {
            auto const end = bot->movespline->FinalDestination();
            float const gap = actors.gaze->GetDistance(bot,false,DIST_CALC_NONE);
            if (gap > 20.f*20.f && actors.gaze->GetDistance2d(end.x,end.y,DIST_CALC_NONE) < gap
                && bot->GetDistance(actors.gaze,true,DIST_CALC_COMBAT_REACH)
                    <= partypos::RangedRotationRange(bot,0.f)
                && bot->IsWithinLOSInMap(actors.gaze,true)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                botmove::Hold(bot,MovementOwner::BossMechanic);
        }
        if (actors.bomb && !actors.gaze && !actors.fear && !actors.fire
            && early::StageAtEngineer(bot,actors.bomb)) return true;
        if (actors.fear && !actors.gaze && !actors.bomb && early::Waiting(early::Stored(bot,early::Capernian)))
        {
            // The first fix on the nearest tank can disappear on a single
            // heal. Keep attacking until the tank has the normal opening
            // lead before pulling the baron towards his resurrection post.
            if (PlayerbotAI::IsTank(bot) && AttackAction::CollectorHasLead(bot,actors.fear)
                && early::TakePost(bot,early::FearCenter(bot),1.f,spread::RouteEnd::Advance)) return true;
            if (bot->getClass()==CLASS_WARLOCK && early::Roster(bot).fire==bot)
                return early::FirePost(bot,true);
        }
        // Late kills retain their personal loot. Once the advisors rise,
        // never pull a player away from their assigned target to fetch it.
        if (early::CurrentWave(bot) == Wave::Advisors
            && (!actors.fire || bot->getClass() != CLASS_WARLOCK || bot != early::Roster(bot).fire)
            && early::EquipWeapons(ai, bot, true)) return true;
        if (actors.fear && early::CurrentWave(bot) == Wave::Advisors
            && early::WardBaronTank(ai, bot, false)) return true;
        if (!overlap && actors.fear && actors.gaze && actors.gaze->GetVictim()!=bot
            && early::OpenBaron(ai,actors.fear)) return true;
        if (early::AvoidRoar(bot,actors)) return true;
        if (actors.bomb && !overlap && PlayerbotAI::IsTank(bot) && early::CurrentWave(bot)==Wave::Advisors
            && (!actors.gaze || actors.gaze->GetVictim()!=bot)
            && AdvisorTank(bot,actors.bomb)==bot && early::LeadEngineer(bot,actors.bomb)) return true;
        if (!actors.fire) return false;
        Player* const holder = early::Roster(bot).fire;
        bool const fireTank = bot == holder;
        bool const firstFire = early::Waiting(early::Stored(bot,early::Telonicus));
        if (!firstFire && !fireTank && !early::OutsideConflagration(bot,actors.fire))
        {
            if (bot->GetVictim()==actors.fire) bot->AttackStop();
            Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && cast->m_targets.getUnitTargetGuid()==actors.fire->GetObjectGuid())
                bot->InterruptSpell(CURRENT_GENERIC_SPELL,false);
        }
        if (firstFire)
        {
            if (early::FirstFirePost(bot,actors.fire,holder)) return true;
        }
        else if (early::CurrentWave(bot)==Wave::Advisors && (!actors.gaze || actors.gaze->GetVictim()!=bot))
        {
            // A live gaze takes precedence over returning to the group.
            if ((fireTank || (!actors.gaze && !actors.fear && early::LongShot(bot)) || early::MedicSlot(bot)<2)
                && early::ReturnPost(bot,actors.fire,false)) return true;
        }
        // 36970 hits within 10 yd. Keep the ranged tank out of the burst.
        if (early::Evade(bot, actors.fire, 10.f)) return true;
        if (!fireTank) return false;
        if (early::CurrentWave(bot) == Wave::Advisors && bot->CanAttack(actors.fire))
        {
            // Periodic combat facing uses the current target even mid-cast.
            // Do not turn back to a weapon while tanking Capernian at range.
            Unit* old = bot->GetVictim();
            if (old && old->GetEntry() >= 21268 && old->GetEntry() <= 21274)
                bot->AttackStop();
            auto* focus = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target");
            if (focus->Get() != actors.fire->GetObjectGuid())
                focus->Set(actors.fire->GetObjectGuid());
        }
        if (bot->IsNonMeleeSpellCasted(false,false,true)) return false;
        if (resources::TryTankLifeTap(ai,actors.fire)) return true;
        return ai->CastSpell("searing pain", actors.fire);
    }
}

namespace ai::the_eye_kaelthas
{
    void RestoreAfterTransition(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->isRealPlayer() || bot->IsBeingTeleported()
            || bot->IsInCombat() || !bot->IsAlive()) return;
        // Restore makes at most one swap per call. Last pass handles ammo and
        // releases the record after main hand, off hand and ranged are back.
        for (unsigned slot = 0; slot < 4 && early::Restore(bot); ++slot) {}
    }
}

#include "playerbot/EncounterCombat.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Movement/MoveSpline.h"
#include <cmath>

namespace ai::the_eye_kaelthas
{
    bool Barrier(Unit const* target)
    {
        return target && target->GetMapId() == 550 && target->GetEntry() == 19622 && target->HasAura(36815);
    }

    bool GravityFlight(Player const* bot)
    {
        return bot && bot->GetMapId() == 550 && bot->IsAlive() && bot->HasAura(39432);
    }

    namespace late
    {
        constexpr uint32 Bird = 21362, Egg = 21364, Vapor = 21002;

        bool Member(Player* bot, Player* p)
        {
            return p && p->IsInWorld() && p->IsAlive() && p->IsInMap(bot)
                && !p->IsGameMaster() && !p->IsBeingTeleported();
        }

        Creature* Active(Player* bot)
        {
            if (!bot || !bot->IsAlive() || !bot->IsInCombat() || !bot->GetGroup()
                || bot->HasCharmer() || bot->IsBeingTeleported()) return nullptr;
            Creature* boss = Prince(bot);
            // The opening, weapon and advisor stages leave the prince
            // unselectable at full health. Retain eggs across the 50% ascent.
            return boss && (boss->GetHealthPercent() < 50.f
                || !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)) ? boss : nullptr;
        }

        bool Exposed(Player* bot, Creature* boss)
        {
            return !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER)
                && bot->CanAttack(boss);
        }

        Spell* Pyro(Creature* boss)
        {
            Spell* s = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            return s && s->m_spellInfo->Id == 36819 && s->getState() == SPELL_STATE_CASTING
                && s->GetCastedTime() ? s : nullptr;
        }

        bool Armed(Player* p)
        {
            if (!p->GetPlayerbotAI() || !p->IsInCombat() || p->isRealPlayer() || p->HasCharmer() || !p->CanReactInCombat()
                || PlayerbotAI::IsTank(p) || PlayerbotAI::IsHeal(p)) return false;
            Item* weapon = p->GetWeaponForAttack(BASE_ATTACK, true, true);
            return weapon && weapon->GetEntry() == 30312;
        }

        // One real wielder per charm. 30312 procs 36478 on a weapon hit,
        // dispel type 8 removes 36797. Never cast the proc or target 36798 alone.
        Player* Rescue(Player* bot, Creature* boss)
        {
            if (!Armed(bot)) return nullptr;
            std::vector<Player*> victims, armed;
            for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
            {
                Player* p = r->getSource();
                if (!Member(bot, p)) continue;
                if (p->HasAura(36797) && p->HasCharmer(boss->GetObjectGuid()))
                    victims.push_back(p);
                else if (Armed(p)) armed.push_back(p);
            }
            std::sort(victims.begin(), victims.end(), [](Player* a, Player* b) {
                return a->GetGUIDLow() < b->GetGUIDLow();
            });
            for (Player* victim : victims)
            {
                // The core resolves every swing as an evade in this state.
                // Leave the wielder available for the next controlled ally.
                if (victim->GetCombatManager().IsInEvadeMode()) continue;
                Player* pick = nullptr;
                for (Player* p : armed)
                {
                    if (!p->CanAttack(victim) || !p->IsWithinDistInMap(victim, 45.f)
                        || !p->IsWithinLOSInMap(victim, true)) continue;
                    // Leave a margin for a critical hit from both weapons.
                    float const margin = 2.f * (p->GetFloatValue(UNIT_FIELD_MAXDAMAGE)
                        + p->GetFloatValue(UNIT_FIELD_MAXOFFHANDDAMAGE));
                    if (victim->GetHealth() <= margin) continue;
                    auto distance = [victim](Player* who) { return who->GetDistance(victim, true, DIST_CALC_NONE); };
                    if (!pick || distance(p) < distance(pick)
                        || (distance(p) == distance(pick) && p->GetGUIDLow() < pick->GetGUIDLow()))
                        pick = p;
                }
                if (pick == bot) return victim;
                if (pick) armed.erase(std::find(armed.begin(), armed.end(), pick));
            }
            return nullptr;
        }

        bool FreeAlly(PlayerbotAI* ai, Player* bot, Player* ally)
        {
            Unit* previous = bot->GetVictim();
            if (previous && previous->IsPlayer() && bot->IsInGroup(previous, false, true)
                && previous != ally) bot->AttackStop();
            if (!ally) return false;
            if (HunterAutoShot(bot)) bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            auto& motion = *bot->GetMotionMaster();
            MotionMaster::MovementScope scope(motion, MovementOwner::BossMechanic);
            if (!bot->CanReachWithMeleeAttack(ally))
                return ai->CanMove() && botmove::MoveTo(bot, ally, 2.f);
            if (!botmove::Hold(bot, MovementOwner::BossMechanic)) return false;
            botmove::Face(bot, ally);
            // Do not put this player in the ordinary rotation, pet or focus.
            if (Spell* queued = bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
            {
                if (!queued->CanBeInterrupted()) return false;
                bot->InterruptSpell(CURRENT_MELEE_SPELL);
            }
            return (bot->GetVictim() == ally && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                || bot->Attack(ally, true);
        }

        // The phoenix remains alive while feigning death. Its passive egg
        // belongs to it, not directly to the prince, and need not be in combat.
        std::vector<Creature*> Summons(Player* bot, Creature* boss, bool includeEggs, bool hazardsOnly = false)
        {
            CreatureList nearBoss;
            GetCreatureListWithEntryInGrid(nearBoss, boss, {Bird, Egg}, 90.f);
            std::vector<Creature*> result;
            for (Creature* c : nearBoss)
            {
                if (!c->IsAlive() || c->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)) continue;
                if (c->GetEntry() == Egg)
                {
                    if (!includeEggs) continue;
                    Creature* owner = bot->GetMap()->GetCreature(c->GetSpawnerGuid());
                    if (!owner || owner->GetEntry() != Bird || owner->GetSpawnerGuid() != boss->GetObjectGuid()) continue;
                }
                else if (!c->IsInCombat() || c->GetSpawnerGuid() != boss->GetObjectGuid()) continue;
                if (hazardsOnly || (bot->CanAttack(c) && PossibleAttackTargetsValue::AllowsDamageTarget(c, bot)))
                    result.push_back(c);
            }
            std::sort(result.begin(), result.end(), [](Creature* a, Creature* b) {
                if (a->GetEntry() != b->GetEntry()) return a->GetEntry() == Egg;
                return a->GetGUIDLow() < b->GetGUIDLow();
            });
            return result;
        }

        Creature* Pickup(Player* bot, Creature* boss, Player* main)
        {
            if (bot == main || !main || !PlayerbotAI::IsTank(bot)) return nullptr;
            Player* engineerTank = early::CurrentWave(bot)==Wave::Advisors && early::Advisor(bot,early::Telonicus)
                ? early::Roster(bot).second : nullptr;
            if (bot == engineerTank) return nullptr;
            unsigned rank = 0;
            for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
            {
                Player* p = r->getSource();
                if (Member(bot, p) && p != main && p != engineerTank && p->GetGUIDLow() < bot->GetGUIDLow()
                    && !p->HasCharmer() && PlayerbotAI::IsTank(p)) ++rank;
            }
            auto birds = Summons(bot, boss, false);
            return rank < birds.size() ? birds[rank] : nullptr;
        }

        // Meet the assigned collector instead of dragging a loose phoenix
        // away from the pickup. Do not restart movement inside the outer
        // radius, take over an escape spline or cancel a heal for regrouping.
        bool MeetCollector(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            if (bot->getAttackers().empty() || !PlayerbotAI::IsHeal(bot)
                || bot->IsNonMeleeSpellCasted(false) || !bot->movespline->Finalized()
                || !ai->CanMove()) return false;
            for (Unit* attacker : bot->getAttackers())
            {
                if (attacker->GetEntry() != Bird || attacker->GetVictim() != bot) continue;
                Player* main = MainTank(bot);
                for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
                {
                    Player* tank = r->getSource();
                    if (!Member(bot,tank) || tank->HasCharmer() || !PlayerbotAI::IsTank(tank)
                        || Pickup(tank,boss,main) != attacker) continue;
                    if (bot->IsWithinDistInMap(tank, 22.f)) return false;
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    return botmove::MoveTo(bot, tank, 12.f);
                }
            }
            return false;
        }
    }

    // Check both Attack() and the actual swing. The charm, weapon, health
    // margin or assigned wielder can change while the attack timer runs.
    bool AssignedDaggerSwing(Player* bot, Unit* target)
    {
        if (!target || !target->IsPlayer() || !target->HasAura(36797)) return false;
        Creature* boss = late::Active(bot);
        return boss && target->HasCharmer(boss->GetObjectGuid()) && !GravityFlight(bot)
            && bot->CanReachWithMeleeAttack(target) && !bot->GetCurrentSpell(CURRENT_MELEE_SPELL)
            && late::Rescue(bot, boss) == target;
    }

    bool AllowsLateDamage(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetMapId() != 550) return true;
        if (target->IsPlayer()) return !target->HasAura(36797);
        if (target->GetEntry() != late::Bird && target->GetEntry() != late::Egg) return true;
        if (PlayerbotAI::IsTank(bot)) return bot != MainTank(bot);
        return target->GetEntry() == late::Egg;
    }

    bool LateTanks(Player* bot, std::vector<Unit*>& targets)
    {
        Creature* boss = late::Active(bot);
        if (!boss || !PlayerbotAI::IsTank(bot) || GravityFlight(bot)) return false;
        Player* main = MainTank(bot);
        Creature* engineer = bot != main && early::CurrentWave(bot)==Wave::Advisors
            ? early::Advisor(bot,early::Telonicus) : nullptr;
        // Keep ownership even while the prince is airborne. A generic
        // pickup here chases the dying phoenix and its knockback moves
        // the landing tank (and then the whole gravity phase) to a wall.
        if (main == bot)
        {
            if (late::Exposed(bot, boss) && PossibleAttackTargetsValue::AllowsDamageTarget(boss, bot))
                targets.push_back(boss);
            return true;
        }
        else if (engineer && AdvisorTank(bot,engineer)==bot) targets.push_back(engineer);
        else if (Creature* bird = late::Pickup(bot, boss, main)) targets.push_back(bird);
        else return false;
        return true;
    }

    bool IdleRebirth(Player* bot)
    {
        if (!bot || bot->GetMapId()!=550 || bot->getClass()!=CLASS_DRUID || !bot->GetGroup()
            || !bot->IsAlive() || !bot->IsInCombat() || !PlayerbotAI::IsTank(bot)
            || bot->HasCharmer() || bot->IsBeingTeleported() || !bot->getAttackers().empty()
            || GravityFlight(bot) || bot->HasAura(37018) || early::InWeapons(bot)) return false;
        Creature* boss = Prince(bot);
        if (!boss || !boss->IsAlive() || !boss->IsInCombat() || boss->GetVictim()==bot) return false;
        early::Advisors const actors(bot);
        if ((actors.gaze && actors.gaze->GetVictim()==bot)
            || (actors.fear && AdvisorTank(bot,actors.fear)==bot)
            || (actors.bomb && AdvisorTank(bot,actors.bomb)==bot)) return false;
        if (late::Active(bot))
        {
            Player* main = MainTank(bot);
            return main && bot!=main && !late::Pickup(bot,boss,main);
        }
        // No form changes during the openings or weapon/landing handoffs.
        return actors.Active() && bot!=early::Roster(bot).main;
    }

    Unit* LateDamage(Player* bot)
    {
        Creature* boss = late::Active(bot);
        if (!boss) return nullptr;
        bool const melee = bot->GetPlayerbotAI() && !PlayerbotAI::IsTank(bot)
            && !PlayerbotAI::IsHeal(bot) && bot->GetPlayerbotAI()->IsMelee(bot);
        if (late::Exposed(bot, boss) && (melee || Barrier(boss) || late::Pyro(boss))
            && PossibleAttackTargetsValue::AllowsDamageTarget(boss, bot)) return boss;
        // The collector keeps the phoenix. Only an exposed egg warrants a swap.
        if (PlayerbotAI::IsTank(bot)) return nullptr;
        for (Creature* add : late::Summons(bot, boss, true))
            if (add->GetEntry() == late::Egg) return add;
        if (early::CurrentWave(bot) == Wave::Advisors)
            if (Creature* target = early::Advisors(bot).Assigned(bot))
                if (PossibleAttackTargetsValue::AllowsDamageTarget(target,bot)) return target;
        if (late::Exposed(bot,boss)
            && PossibleAttackTargetsValue::AllowsDamageTarget(boss,bot)) return boss;
        return nullptr;
    }

    void DescribeDuties(Player* scope, Creature* boss, std::map<unsigned, std::string>& duties)
    {
        auto tell = [&](Player* p, char const* text)
        {
            if (p) duties[p->GetGUIDLow()] += text;
        };
        bool const fighting = boss->IsInCombat();
        auto const team = early::Roster(scope, !fighting || early::CurrentWave(scope)==Wave::Idle || early::Advisor(scope, early::Sanguinar));
        if (fighting && !ScriptedOpening(boss))
        {
            Player* main = MainTank(scope);
            tell(main, "中路接王子，别追凤凰，打断火球。");
            for (auto r = scope->GetGroup()->GetFirstMember(); r; r = r->next())
                if (Player* p = r->getSource(); p && p != main && late::Member(scope, p)
                    && PlayerbotAI::IsTank(p) && !p->HasCharmer())
                {
                    if (auto* engineer = early::Advisor(scope,early::Telonicus);
                        engineer && AdvisorTank(scope,engineer) == p)
                        tell(p, "继续接工程师。");
                    else tell(p, "在中场接凤凰，带离主坦。");
                }
            return;
        }
        bool const weapons = fighting && early::InWeapons(scope);
        if (fighting && early::CurrentWave(scope)==Wave::Advisors)
        {
            if (early::Advisor(scope,early::Sanguinar))
                tell(team.main, "接萨古纳尔，注意恐惧。");
            if (auto* engineer=early::Advisor(scope,early::Telonicus))
                tell(AdvisorTank(scope,engineer), "负责接工程师。");
            return;
        }
        if (team.SplitWeapons())
        {
            tell(team.mace, "武器阶段接锤。");
            tell(team.axe, "武器阶段单拉斧子。");
            tell(team.pack, "武器阶段接剑、盾、匕首和法杖。");
        }
        if (!weapons)
        {
            auto const opening=early::Roster(scope);
            tell(team.main, "接萨古纳尔，注意恐惧。");
            tell(opening.second ? opening.second : opening.main, "负责接工程师。");
            tell(opening.main, "王子进场时在中路接住。");
        }
    }

    bool TickLate(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        Creature* boss = late::Active(bot);
        if (!boss || GravityFlight(bot) || !bot->CanReactInCombat()) return false;
        Spell* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (cast && cast->m_spellInfo->Id == 36805 && cast->getState() == SPELL_STATE_CASTING
            && late::Exposed(bot, boss) && !Barrier(boss))
        {
            std::vector<Unit*> casts{boss};
            if (dpsfsm::TickInterrupt(ai, &casts)) return true;
        }
        if (Spell* pyro = late::Pyro(boss))
        {
            // 36481 lasts four seconds. The gravity barrier alone is not a pyro.
            if (boss->GetVictim() == bot && pyro->GetCastedTime() <= 3000
                && !bot->HasAura(36481) && UseEquipped(ai, 30314, bot)) return true;
            if (!Barrier(boss))
            {
                std::vector<Unit*> casts{boss};
                if (dpsfsm::TickInterrupt(ai, &casts)) return true;
            }
        }
        if (late::FreeAlly(ai, bot, late::Rescue(bot, boss))) return true;
        if (late::MeetCollector(ai, bot, boss)) return true;
        if (PlayerbotAI::IsTank(bot) && ai->CanMove())
        {
            Player* main = MainTank(bot);
            if (bot == main && boss->GetVictim() == bot && late::Exposed(bot,boss)
                && !bot->IsFalling() && !ai->IsJumping() && (!boss->AI() || !boss->AI()->GetCombatScriptStatus()))
            {
                // Keep the fight near the phase transition centre. Recover
                // after displacement without consuming the tank's combat tick.
                constexpr spread::Point centre{796.641f,-0.588817f,48.73f};
                if (!partypos::ReachedPoint2d(bot,centre.x,centre.y,6.f))
                    early::TakePost(bot,centre,3.f,spread::RouteEnd::Advance);
                else if (bot->CanReachWithMeleeAttack(boss)
                    && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY()))
                    botmove::Hold(bot,MovementOwner::Mechanic);
                return false;
            }
            if (bot == main && boss->GetHealthPercent() < 50.f && boss->AI() && boss->AI()->GetCombatScriptStatus())
            {
                // Even though the tank never targets this bird, its blast
                // still matters while staging for the prince's landing.
                for (Creature* bird : late::Summons(bot, boss, false, true))
                {
                    if (bird->IsWithinDistInMap(bot, 9.f))
                        return early::Evade(bot, bird, 12.f);
                    if (bird->GetDistance2d(early::PackPost.x, early::PackPost.y, DIST_CALC_NONE) < 12.f * 12.f)
                        return false;
                }
                return early::TakePost(bot, early::PackPost, 5.f, spread::RouteEnd::Advance);
            }
            if (Creature* bird = late::Pickup(bot, boss, main))
            {
                if (bird->GetVictim() == bot && bot->CanReachWithMeleeAttack(bird))
                    return early::Evade(bot, boss, 14.f);
            }
            // Return from the engineer corner or a charm before the next
            // phoenix spawns. Keep the main tank and active pickups in place.
            else if (main && bot != main && boss->GetHealthPercent() > 50.f
                && boss->GetVictim() != bot && bot->getAttackers().empty()
                && !early::Advisor(bot, early::Telonicus)
                && !bot->IsNonMeleeSpellCasted(false) && bot->movespline->Finalized()
                && !partypos::ReachedPoint2d(bot, early::PackPost.x, early::PackPost.y, 20.f))
                return early::TakePost(bot, early::PackPost, 10.f, spread::RouteEnd::Advance);
        }
        return false;
    }

    namespace late
    {
        struct Post { float x, y; };

        // 35873 can chain ten yards. Leave a centre post for the main tank
        // and spread the other 24 across two rings within ranged reach.
        Post AirPost(float cx, float cy, unsigned rank)
        {
            if (!rank) return {cx, cy};
            bool const inner = rank <= 8;
            float const angle = inner ? (rank - 1 + 0.5f) * 0.7853981634f : (rank - 9) * 0.3926990817f;
            float const radius = inner ? 14.f : 27.5f;
            return {cx + radius * std::cos(angle), cy + radius * std::sin(angle)};
        }

        unsigned Slot(Player* bot)
        {
            Player* main = MainTank(bot);
            if (bot == main) return 0;
            unsigned index = main ? 1 : 0;
            for (GroupReference* r = bot->GetGroup()->GetFirstMember(); r; r = r->next())
                if (Player* p = r->getSource(); Member(bot, p) && p != main && p->GetGUIDLow() < bot->GetGUIDLow())
                    ++index;
            return index;
        }

        // 35859 has an 8-yard radius, 35861..4 spawn five yards up. Climb
        // above that layer before travelling across it. Refresh from the
        // actual moving vapor positions, never from a predicted boss timer.
        float CloudTop(Creature* boss)
        {
            float top = boss->GetPositionZ() + 8.f;
            CreatureList clouds;
            GetCreatureListWithEntryInGrid(clouds, boss, Vapor, 45.f);
            for (Creature* cloud : clouds)
                if (cloud->IsAlive() && cloud->GetSpawnerGuid() == boss->GetObjectGuid())
                    top = std::max(top, cloud->GetPositionZ() + 10.f);
            return top;
        }
    }

    bool TickGravity(PlayerbotAI* ai, encountercombat::FlightState& state, bool& moving)
    {
        Player* bot = ai->GetBot();
        if (!GravityFlight(bot)) return false;
        state.active = true;
        moving = true;
        Creature* boss = Prince(bot);
        if (!boss || !bot->GetGroup() || !ai->CanMove() || bot->IsBeingTeleported()
            || !botmove::Reserve(bot, MovementOwner::Mechanic)) return true;
        MotionMaster& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::Mechanic);
        // TickFlight's common inactive branch releases only flags we added
        // and lets native fall/knockback handling resume after 39432 expires.
        if (!bot->IsFlying())
        {
            uint32 const flags = MOVEFLAG_FLYING | MOVEFLAG_LEVITATING;
            state.addedFlags |= flags & ~uint32(bot->m_movementInfo.GetMovementFlags());
            bot->m_movementInfo.AddMovementFlag(MovementFlags(flags));
            WorldPacket packet(SMSG_SPLINE_MOVE_SET_FLYING, 9);
            packet << bot->GetPackGUID();
            bot->SendMessageToSet(packet, true);
        }
        float const x = bot->GetPositionX(), y = bot->GetPositionY(), z = bot->GetPositionZ();
        float const ceiling = late::CloudTop(boss);
        // This is hazard clearance, independent of horizontal post arrival.
        bool const climb = !bot->IsAboveGround(5.f) || z < ceiling - 1.f;
        late::Post const post = late::AirPost(boss->GetPositionX(), boss->GetPositionY(), late::Slot(bot));
        if (!climb && partypos::ReachedPoint2d(bot, post.x, post.y, 0.25f))
        {
            botmove::Hold(bot, MovementOwner::Mechanic);
            moving = false;
            return true;
        }
        if (motion.OwnsBotMovement(MovementOwner::Mechanic) && motion.GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE
            && !bot->movespline->Finalized()
            && bot->movespline->FinalDestination().z >= ceiling - 1.f) return true;
        float const dx = climb ? x : post.x, dy = climb ? y : post.y;
        float const ground = bot->GetMap()->GetHeight(dx, dy, ceiling);
        if (ground <= INVALID_HEIGHT) { moving = climb; return true; }
        float const dz = std::max(ground + 6.f, ceiling);
        if (!bot->GetMap()->IsInLineOfSight(x, y, z + 0.5f, dx, dy, dz + 0.5f, true))
        { moving = climb; return true; }
        bot->InterruptNonMeleeSpells(false);
        botmove::MovePointTo(bot, Position(dx, dy, dz, bot->GetOrientation()),
            FORCED_MOVEMENT_FLIGHT, false, bot->GetSpeed(MOVE_FLIGHT), 550);
        return true;
    }
}
