#include "playerbot/NalorakkTactics.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ServerFacade.h"
#include "AI/ScriptDevAI/base/CombatAI.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "Server/WorldPacket.h"
#include "Server/Opcodes.h"
#include "Server/WorldSession.h"
#include "Spells/SpellAuras.h"
#include "Spells/Spell.h"
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <mutex>

namespace ai::nalorakk
{
    static bool InBearForm(Player* bot)
    {
        return bot->GetShapeshiftForm() == FORM_BEAR || bot->GetShapeshiftForm() == FORM_DIREBEAR;
    }

    static bool TankDamageReady(Player* bot, Creature* boss, Player* assigned)
    {
        struct Handoff
        {
            uint64 boss = 0, assigned = 0;
            uint32 instance = 0, at = 0;
            bool released = false;
        };
        static std::mutex mutex;
        static std::map<uint32, Handoff> handoffs;
        if (!bot) return false;
        uint32 const guid = bot->GetGUIDLow();
        std::lock_guard<std::mutex> lock(mutex);
        if (!boss || assigned == bot)
        {
            handoffs.erase(guid);
            return boss && assigned == bot;
        }

        bool normal = false, taunted = false;
        if (assigned)
        {
            for (HostileReference const* ref : boss->getThreatManager().getThreatList())
                if (ref->getUnitGuid() == assigned->GetObjectGuid())
                { normal = ref->isOnline() && ref->GetHostileState() == STATE_NORMAL; break; }
            for (Aura const* aura : boss->GetAurasByType(SPELL_AURA_MOD_TAUNT))
                if (aura->GetCasterGuid() == assigned->GetObjectGuid()) { taunted = true; break; }
        }
        float const ownThreat = boss->getThreatManager().getThreat(bot);
        float const tankThreat = assigned ? boss->getThreatManager().getThreat(assigned) : 0.0f;
        bool const stable = assigned && boss->GetVictim() == assigned && normal
            && !boss->IsSuppressedTarget(assigned) && !taunted
            && ownThreat * 1.1f + 1000.0f < tankThreat;
        uint32 const now = WorldTimer::getMSTime();
        Handoff& state = handoffs[guid];
        uint64 const assignedGuid = assigned ? assigned->GetObjectGuid().GetRawValue() : 0;
        bool const changed = state.boss != boss->GetObjectGuid().GetRawValue()
            || state.instance != boss->GetInstanceId() || state.assigned != assignedGuid;
        if (changed)
            state = {boss->GetObjectGuid().GetRawValue(), assignedGuid, boss->GetInstanceId(), now, false};
        // Wait at least three seconds after a handoff or observed instability.
        // Recheck the real victim and native threat state before resuming.
        if (!stable) state.at = now;
        uint32 const heldMs = WorldTimer::getMSTimeDiff(state.at, now);
        bool const released = stable && heldMs >= 3000;
        if ((changed || released != state.released) && std::getenv("BOT_NALORAKK_TRACE"))
            sLog.outError("[NALORAKK-TANK-HOLD] tick=%u inst=%u bot=%u assigned=%u stage=%s heldMs=%u victim=%u normal=%u taunted=%u ownThreat=%.1f tankThreat=%.1f",
                now, boss->GetInstanceId(), guid, assigned ? assigned->GetGUIDLow() : 0,
                released ? "resume" : "hold", heldMs,
                boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0,
                uint32(normal), uint32(taunted), ownThreat, tankThreat);
        state.released = released;
        return released;
    }

    Creature* ActiveBoss(Player* bot)
    {
        Creature* boss = nullptr;
        if (bot && bot->IsInWorld() && bot->GetMapId() == 568 && bot->GetGroup())
            if (auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
                instance && instance->GetData(TYPE_NALORAKK) == IN_PROGRESS)
                boss = instance->GetSingleCreatureFromStorage(NPC_NALORAKK, true);
        if (boss && boss->IsAlive() && boss->IsInCombat()) return boss;
        TankDamageReady(bot, nullptr, nullptr);
        return nullptr;
    }

    Player* AssignedTank(Player* bot, Creature* boss)
    {
        std::vector<Player*> tanks;
        Group* group = bot->GetGroup();
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && !member->IsGameMaster() && member->IsInWorld() && member->IsAlive() && member->IsInMap(bot)
                && PlayerbotAI::IsTank(member)) tanks.push_back(member);
        }
        std::sort(tanks.begin(), tanks.end(), [group](Player* a, Player* b)
        {
            bool const al = group->IsLeader(a->GetObjectGuid()), bl = group->IsLeader(b->GetObjectGuid());
            if (al != bl) return al;
            bool const ap = a->getClass() == CLASS_PALADIN, bp = b->getClass() == CLASS_PALADIN;
            if (ap != bp) return !ap;
            return a->GetGUIDLow() < b->GetGUIDLow();
        });
        if (tanks.empty()) return nullptr;
        if (tanks.size() == 1) return tanks.front();
        auto debuffs = [](Player* tank)
        {
            return TankDebuffs{tank->HasAura(MangleAura), tank->HasAura(ai::nalorakk::LaceratingSlashAura) || tank->HasAura(ai::nalorakk::RendFleshAura)};
        };
        // Fix each cycle's jobs before troll Mangle is applied. The first two
        // bear cycles use external protection; the third gives paladin bubble.
        bool const firstPal = tanks[0]->getClass() == CLASS_PALADIN;
        bool const secondPal = tanks[1]->getClass() == CLASS_PALADIN;
        auto* instance = static_cast<instance_zulaman*>(boss->GetInstanceData());
        int const preferredBear = firstPal != secondPal
            ? PreferredBearTank(instance->GetNalorakkBearCycle(), firstPal ? 0 : 1) : -1;
        int const chosen = SelectTank(boss->HasAura(ai::nalorakk::BearFormAura), debuffs(tanks[0]), debuffs(tanks[1]), preferredBear);
        return chosen < 0 ? nullptr : tanks[chosen];
    }

    bool SurgeReturning(Creature* boss)
    {
        if (boss->HasAura(ai::nalorakk::BearFormAura)) return false;
        auto* instance = static_cast<instance_zulaman*>(boss->GetInstanceData());
        auto const& charge = instance->GetBearCharge();
        if (charge.path.size() < 2) return boss->HasAura(44960);
        struct ReturnState { uint32 started = 0; bool returned = false; };
        static std::mutex mutex;
        static std::map<uint32, ReturnState> states;
        std::lock_guard<std::mutex> lock(mutex);
        auto& state = states[boss->GetInstanceId()];
        if (state.started != charge.started) state = {charge.started, false};
        if (state.returned) return false;
        if (boss->HasAura(44960)
            || WorldTimer::getMSTimeDiff(charge.started, WorldTimer::getMSTime()) <= charge.duration)
            return true;
        // Native chase stops at melee reach, not at the charge's old origin.
        // Latch the completed return so that the old charge cannot block the
        // next form's tank swap.
        Unit* victim = boss->GetVictim();
        if (!victim || victim->GetTypeId() != TYPEID_PLAYER
            || !PlayerbotAI::IsTank(static_cast<Player*>(victim))
            || !boss->CanReachWithMeleeAttack(victim))
            return true;
        state.returned = true;
        return false;
    }

    bool DeferPickup(Player* bot, Unit* target)
    {
        if (!target || target->GetEntry() != NPC_NALORAKK || target->GetMapId() != 568) return false;
        Creature* boss = ActiveBoss(bot);
        if (boss != target) return false;
        bool const returning = SurgeReturning(boss);
        Player* assigned = AssignedTank(bot, boss);
        if (PlayerbotAI::IsTank(bot)) TankDamageReady(bot, boss, assigned);
        if (std::getenv("BOT_NALORAKK_TRACE") && PlayerbotAI::IsTank(bot))
        {
            static std::mutex mutex;
            static std::map<uint32, uint32> sampled;
            std::lock_guard<std::mutex> lock(mutex);
            uint32 const now = WorldTimer::getMSTime();
            auto& last = sampled[bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, now) >= 500)
            {
                last = now;
                sLog.outError("[NALORAKK-STATE] inst=%u tick=%u bot=%u assigned=%u bear=%u mangle=%u bleed=%u returning=%u victim=%u cycle=%u slash=%u rend=%u psMs=%d shieldwall=%u form=%u x=%.3f y=%.3f bossX=%.3f bossY=%.3f",
                    bot->GetInstanceId(), now, bot->GetGUIDLow(), assigned ? assigned->GetGUIDLow() : 0,
                    uint32(boss->HasAura(ai::nalorakk::BearFormAura)), uint32(bot->HasAura(MangleAura)),
                    uint32(bot->HasAura(ai::nalorakk::LaceratingSlashAura) || bot->HasAura(ai::nalorakk::RendFleshAura)), uint32(returning),
                    boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0,
                    static_cast<instance_zulaman*>(boss->GetInstanceData())->GetNalorakkBearCycle(),
                    uint32(bot->HasAura(ai::nalorakk::LaceratingSlashAura)), uint32(bot->HasAura(ai::nalorakk::RendFleshAura)),
                    bot->GetSpellAuraHolder(33206) ? bot->GetSpellAuraHolder(33206)->GetAuraDuration() : 0,
                    uint32(bot->HasAura(871)), uint32(bot->GetShapeshiftForm()),
                    bot->GetPositionX(), bot->GetPositionY(), boss->GetPositionX(), boss->GetPositionY());
            }
        }
        return returning || assigned != bot;
    }

    bool AllowsDamage(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != 568 || target->GetEntry() != NPC_NALORAKK
            || !PlayerbotAI::IsTank(bot)) return true;
        Creature* boss = ActiveBoss(bot);
        if (boss != target) return true;
        return TankDamageReady(bot, boss, AssignedTank(bot, boss));
    }

    uint32 BearCycle(Creature* boss)
    {
        auto* instance = boss ? static_cast<instance_zulaman*>(boss->GetInstanceData()) : nullptr;
        return instance ? instance->GetNalorakkBearCycle() : 0;
    }

    Player* DoubleBleedTank(Creature* boss)
    {
        Unit* victim = boss ? boss->GetVictim() : nullptr;
        if (!boss || !boss->HasAura(ai::nalorakk::BearFormAura) || !victim || victim->GetTypeId() != TYPEID_PLAYER)
            return nullptr;
        Player* tank = static_cast<Player*>(victim);
        return tank->IsAlive() && PlayerbotAI::IsTank(tank)
            && tank->HasAura(ai::nalorakk::LaceratingSlashAura) && tank->HasAura(ai::nalorakk::RendFleshAura) ? tank : nullptr;
    }

    uint32 RoarRemaining(Creature* boss)
    {
        auto* combat = boss ? dynamic_cast<CombatAI*>(boss->AI()) : nullptr;
        uint32 remaining;
        return combat && combat->GetCombatActionRemaining(NALORAKK_ACTION_ROAR, remaining)
            ? remaining : std::numeric_limits<uint32>::max();
    }

    bool HasBleedProtection(Player* tank)
    {
        // Do not count permanent stance/talent damage modifiers as cooldowns.
        return tank && (tank->HasAura(33206) || tank->HasAura(871)
            || tank->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL));
    }

    bool BleedProtectionDue(Creature* boss, Player* tank)
    {
        // Eight-second PS must span the native two-second silence. Avoid
        // spending it on the form change, before either bleed has landed.
        return tank && (RoarRemaining(boss) <= 3000 || tank->GetHealthPercent() <= 55.0f);
    }

    static bool NativeReady(Player* caster, uint32 id, Unit* target)
    {
        PlayerbotAI* ai = caster ? caster->GetPlayerbotAI() : nullptr;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (!ai || ai->IsRealPlayer() || !caster->IsAlive() || !caster->IsInWorld()
            || !target || !caster->IsInMap(target) || !entry || !caster->HasSpell(id)
            || !caster->IsSpellReady(id) || caster->HasGCD(entry) || ai->SkillIssuedThisTick()) return false;
        for (auto slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* current = caster->GetCurrentSpell(slot); current && !current->CanBeInterrupted()) return false;
        Spell probe(caster, entry, TRIGGERED_NONE);
        probe.m_targets.setUnitTarget(target);
        return probe.CheckCast(true) == SPELL_CAST_OK;
    }

    static bool CanProtectBear(Creature* boss, Player* tank)
    {
        SpellEntry const* growl = sServerFacade.LookupSpellInfo(6795);
        PlayerbotAI* tankAi = tank ? tank->GetPlayerbotAI() : nullptr;
        return tank && tank->getClass() == CLASS_DRUID && InBearForm(tank)
            && tankAi && !tankAi->IsRealPlayer() && !tank->HasAura(25771)
            && AssignedTank(tank, boss) == tank && growl && tank->CanReachWithMeleeAttack(boss)
            && !boss->IsImmuneToSpell(growl, false, EFFECT_MASK_ALL, tank);
    }

    static bool HasReadyCleanse(Creature* boss, Player* tank)
    {
        if (!tank->GetGroup() || tank->HasAura(25771)) return false;
        if (CanProtectBear(boss, tank) && NativeReady(tank, 6795, boss))
            for (GroupReference* ref = tank->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* paladin = ref->getSource();
                if (paladin && paladin->getClass() == CLASS_PALADIN)
                    for (uint32 id : {10278u, 5599u, 1022u})
                        if (NativeReady(paladin, id, tank)) return true;
            }
        if (tank->getClass() != CLASS_PALADIN || !tank->IsSelfMover() || tank->HasCharmer()
            || tank->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_POSSESSED) || tank->IsNonMeleeSpellCasted(false, false, true)
            || (!NativeReady(tank, 1020, tank) && !NativeReady(tank, 642, tank))) return false;
        SpellEntry const* taunt = sServerFacade.LookupSpellInfo(31790);
        if (!taunt || boss->IsImmuneToSpell(taunt, false, EFFECT_MASK_ALL, tank)
            || boss->IsImmuneToSpellEffect(taunt, EFFECT_INDEX_0, false)
            || boss->IsImmuneToSpellEffect(taunt, EFFECT_INDEX_1, false)) return false;
        for (GroupReference* ref = tank->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member != tank && NativeReady(tank, 31789, member)) return true;
        return false;
    }

    bool AllowsPainSuppression(Player* caster, Unit* target)
    {
        Creature* boss = ActiveBoss(caster);
        if (!boss) return true;
        Player* tank = DoubleBleedTank(boss);
        return tank && target == tank && !HasBleedProtection(tank)
            && !HasReadyCleanse(boss, tank) && BleedProtectionDue(boss, tank);
    }

    bool TryProtection(PlayerbotAI* ai, BopRecovery& recovery, SpellReady const& ready,
        InstantCast const& cast, BubbleRecovery const& bubble)
    {
        Player* bot = ai->GetBot();
        Creature* boss = ActiveBoss(bot);
        uint32 spell = 0;
        if (!boss)
        {
            recovery.at = 0;
            recovery.boss = 0;
            return false;
        }
        // External BoP purges physical bleeds, then the bear cancels only the
        // positive protection aura through the same native handler as a player.
        // Growl is off GCD; keep bear form and normal threat skills throughout.
        if (PlayerbotAI::IsTank(bot) && bot->getClass() == CLASS_DRUID && InBearForm(bot))
        {
            for (uint32 id : {10278u, 5599u, 1022u})
                if (SpellAuraHolder* protection = bot->GetSpellAuraHolder(id))
                {
                    if (!bot->GetSession()) return false;
                    uint32 const caster = protection->GetCasterGuid().GetCounter();
                    WorldPacket packet(CMSG_CANCEL_AURA, 4);
                    packet << id;
                    bot->GetSession()->HandleCancelAuraOpcode(packet);
                    bool const remains = bot->HasAura(id);
                    sLog.outError("[NALORAKK-BOP] tick=%u inst=%u bot=%u caster=%u stage=cancel spell=%u remains=%u slash=%u rend=%u form=%u victim=%u",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), caster, id, uint32(remains),
                        uint32(bot->HasAura(ai::nalorakk::LaceratingSlashAura)), uint32(bot->HasAura(ai::nalorakk::RendFleshAura)), uint32(bot->GetShapeshiftForm()),
                        boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0);
                    if (remains) return true;
                    recovery.at = WorldTimer::getMSTime();
                    recovery.boss = boss->GetObjectGuid().GetRawValue();
                    break;
                }
            if (recovery.at)
            {
                Player* assigned = ai::nalorakk::AssignedTank(bot, boss);
                bool const valid = recovery.boss == boss->GetObjectGuid().GetRawValue() && assigned == bot;
                if (!valid || WorldTimer::getMSTimeDiff(recovery.at, WorldTimer::getMSTime()) >= 3000)
                {
                    sLog.outError("[NALORAKK-BOP] tick=%u inst=%u bot=%u stage=finish assigned=%u victim=%u",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), assigned ? assigned->GetGUIDLow() : 0,
                        boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0);
                    recovery.at = 0;
                }
                else if (boss->GetVictim() == bot && boss->GetSpellAuraHolder(6795, bot->GetObjectGuid()))
                {
                    sLog.outError("[NALORAKK-BOP] tick=%u inst=%u bot=%u stage=taunt-landed form=%u",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->GetShapeshiftForm()));
                    recovery.at = 0;
                }
                else if ((spell = cast("growl", boss)) != 0)
                {
                    sLog.outError("[NALORAKK-BOP] tick=%u inst=%u bot=%u stage=taunt-accepted spell=%u form=%u",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), spell,
                        uint32(bot->GetShapeshiftForm()));
                    return true;
                }
            }
        }
        Player* tank = DoubleBleedTank(boss);
        if (!tank) return false;
        if (bot->getClass() == CLASS_PALADIN && CanProtectBear(boss, tank))
        {
            if (ready(tank, 6795, boss) && (spell = cast("blessing of protection", tank)) != 0)
            {
                sLog.outError("[NALORAKK-BOP] tick=%u inst=%u caster=%u tank=%u stage=cast-accepted spell=%u slash=%u rend=%u form=%u cycle=%u",
                    WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), tank->GetGUIDLow(), spell,
                    uint32(tank->HasAura(ai::nalorakk::LaceratingSlashAura)), uint32(tank->HasAura(ai::nalorakk::RendFleshAura)), uint32(tank->GetShapeshiftForm()),
                    BearCycle(boss));
                return true;
            }
        }
        // Cleansing takes priority immediately; PS covers damage only when a
        // native cleanse is unavailable. Never postpone removal for the roar.
        if (tank == bot && bot->getClass() == CLASS_PALADIN && (spell = bubble(boss)) != 0)
        {
            sLog.outError("[NALORAKK-MITIGATION] tick=%u inst=%u caster=%u tank=%u action=cleanse-double-bleed spell=%u hp=%.1f roarMs=%u",
                WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), tank->GetGUIDLow(),
                spell, tank->GetHealthPercent(), RoarRemaining(boss));
            return true;
        }
        if (HasBleedProtection(tank)) return false;
        bool const due = ai::nalorakk::BleedProtectionDue(boss, tank);
        char const* action = nullptr;
        if (due && tank == bot && bot->getClass() == CLASS_WARRIOR)
            action = "shield wall";
        if (due && bot->getClass() == CLASS_PRIEST)
        {
            PlayerbotAI* tankAi = tank->GetPlayerbotAI();
            bool const selfWall = tank->getClass() == CLASS_WARRIOR && tankAi && !tankAi->IsRealPlayer()
                && ready(tank, 871, tank);
            if (!selfWall) action = "pain suppression";
        }
        if (action && (spell = cast(action, tank)) != 0)
        {
            sLog.outError("[NALORAKK-MITIGATION] tick=%u inst=%u caster=%u tank=%u action=%s spell=%u hp=%.1f mangle=%u roarMs=%u threat=%.0f",
                WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), tank->GetGUIDLow(), action,
                spell, tank->GetHealthPercent(), uint32(tank->HasAura(ai::nalorakk::MangleAura)),
                ai::nalorakk::RoarRemaining(boss), boss->getThreatManager().getThreat(tank));
            return true;
        }
        return false;
    }

}
