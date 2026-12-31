#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BehaviorAudit.h"
#include "playerbot/strategy/RaidDebuffPolicy.h"
#include "AI/ScriptDevAI/base/CombatAI.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/karazhan/CuratorActions.h"
#include "Spells/Spell.h"
#include "Movement/MoveSpline.h"
#include "playerbot/EncounterStateStore.h"

namespace ai::curator
{
    namespace
    {
        struct State { uint32 curatorPickAt = 0, curatorBurstLogAt = 0; ObjectGuid curatorPick; };
        encounterstate::Store<State>::Access Memory(Player* bot)
        {
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), bot->GetGUIDLow()};
            return encounterstate::SharedStore<State>().Get(key, WorldTimer::getMSTime());
        }
    }
    bool IsFlare(Unit const* unit)
    {
        if (!unit || unit->GetMapId() != MapId) return false;
        uint32 const entry = unit->GetEntry();
        return entry == 17096 || entry == 19781 || entry == 19782 || entry == 19783;
    }
    Creature* ActiveBoss(Player* bot)
    {
        return bot && bot->GetMapId() == MapId
            ? encountertactics::FindCreature(bot, Boss, 120.0f) : nullptr;
    }
    static bool Evocation(Unit* boss)
    {
        if (!boss) return false;
        if (boss->HasAura(30254)) return true;
        for (CurrentSpellTypes slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        {
            Spell* cast = boss->GetCurrentSpell(slot);
            if (cast && cast->m_spellInfo->Id == 30254 && cast->getState() != SPELL_STATE_FINISHED)
                return true;
        }
        return false;
    }
    static bool CanHitFlare(Player* bot, Unit* flare, bool melee)
    {
        if (!flare || !flare->IsAlive() || !flare->IsInWorld()
            || flare->GetTypeId() != TYPEID_UNIT || !IsFlare(flare)
            || !bot->CanAttack(flare) || !PossibleAttackTargetsValue::AllowsTarget(flare, bot)
            || !bot->IsWithinLOSInMap(flare, true)) return false;
        if (melee) return bot->CanReachWithMeleeAttack(flare);
        float const minRange = bot->getClass() == CLASS_HUNTER
            ? partypos::HunterMinimumShotCenterRange(bot, flare) : 0.0f;
        return bot->GetDistance(flare, true, DIST_CALC_NONE) >= minRange * minRange
            && bot->GetDistance(flare, true, DIST_CALC_COMBAT_REACH)
                <= partypos::UsableCombatRange(bot, flare, partypos::ROLE_RANGED);
    }
    bool BurnPhase(Player* bot, Unit* boss)
    {
        if (!IsBoss(boss) || boss->GetTypeId() != TYPEID_UNIT) return false;
        if (Evocation(boss)) return true;
        if (!boss->HasAura(30403) || !bot || !bot->GetPlayerbotAI()) return false; // Arcane Infusion
        bool const melee = PlayerbotAI::IsTank(bot) || bot->GetPlayerbotAI()->IsMelee(bot);
        float const range = melee ? bot->GetCombinedCombatReach(boss, true)
            : partypos::UsableCombatRange(bot, boss, partypos::ROLE_RANGED);
        for (Unit* unit : partypos::ScanHostiles(bot, range + 10.0f))
            if (CanHitFlare(bot, unit, melee)) return false;
        return true;
    }
    static void HoldSeat(Player* bot)
    {
        Unit* curatorTarget = FocusTarget(bot);
        bool const curatorBurnPhase = BurnPhase(bot, curatorTarget);
        bool const curatorSeat = spread::OwnsPosition(bot);
        if ((curatorBurnPhase || !curatorSeat))
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
        if (curatorSeat && !curatorBurnPhase && !PlayerbotAI::IsTank(bot))
        {
            auto& motion = *bot->GetMotionMaster();
            MotionMaster::MovementScope position(motion, MovementOwner::BossMechanic);
            if (motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && motion.CanChangeMovement())
            {
                bot->InterruptMoving(true);
                motion.Clear(false, true);
                motion.MoveIdle();
            }
            if (motion.OwnsBotMovement(MovementOwner::BossMechanic))
                motion.ReserveBotMovement(MovementOwner::BossMechanic);
            else
                motion.HoldBotPosition(MovementOwner::BossMechanic);
        }
    }
    namespace
    {
        struct DoomNotice
        {
            uint32 checked = 0;
            bool open = false;
        };

        void NotifyDoomWindow(Player* bot, Creature* boss)
        {
            if (!bot->IsAlive() || bot->isRealPlayer() || !boss->IsInCombat()) return;
            Group* group = bot->GetGroup();
            uint32 const now = WorldTimer::getMSTime();
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), group->GetId()};
            {
                auto notice = encounterstate::SharedStore<DoomNotice>().Get(key, now);
                uint32 const elapsed = now - notice->checked;
                if (notice->checked && elapsed < 500u) return;
                notice->checked = now;
                // Both ranks last 60 seconds. Keep the latch through the whole window.
                bool const wasOpen = notice->open;
                notice->open = DoomWindow(boss, 603);
                if (!notice->open || (wasOpen && elapsed < 60000u)) return;
                if (!partypos::EngagedByParty(bot, boss)) { notice->open = false; return; }
            }
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive() || !p->isRealPlayer()
                    || p->IsGameMaster() || p->getClass() != CLASS_WARLOCK
                    || (!p->HasSpell(603) && !p->HasSpell(30910))
                    || boss->GetSpellAuraHolder(603, p->GetObjectGuid())
                    || boss->GetSpellAuraHolder(30910, p->GetObjectGuid())) continue;
                bot->Whisper("【馆长】现在对馆长施放厄运诅咒，预计会在唤醒虚弱期引爆。", LANG_UNIVERSAL, p->GetObjectGuid());
            }
        }
    }

    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsInWorld() || bot->GetMapId() != MapId || !bot->GetGroup()) return false;
        auto m = Memory(bot);
        if (!bot->IsInCombat())
        { m->curatorPickAt = 0; m->curatorPick.Clear(); return false; }
        Creature* boss = ActiveBoss(bot);
        if (!boss) { m->curatorPickAt = 0; m->curatorPick.Clear(); return false; }
        NotifyDoomWindow(bot, boss);
        if (PlayerbotAI::IsHeal(bot)) { HoldSeat(bot); return true; }
        Unit* pick = boss;
        float nearest = std::numeric_limits<float>::max();
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const melee = tank || ai->IsMelee(bot);
        bool const burnPhase = BurnPhase(bot, boss);
        // Stick to the flare already being killed. Re-picking "nearest" every tick
        // abandons a flare sitting at a few hundred HP the moment the next one
        // spawns, so no flare ever dies and its chain damage keeps ticking. The
        // stickiness is dropped as soon as the flare is gone, out of reach or out
        // of line of sight, which keeps the no-chase rule intact.
        if (!tank && !burnPhase && !m->curatorPick.IsEmpty())
        {
            Unit* sticky = bot->GetMap()->GetUnit(m->curatorPick);
            if (CanHitFlare(bot, sticky, melee))
            {
                pick = sticky;
                nearest = std::sqrt(bot->GetDistance(sticky, true, DIST_CALC_NONE));
            }
        }
        if (!tank && !burnPhase && pick == boss)
        for (Unit* candidate : partypos::ScanHostiles(bot, 120.0f))
        {
            if (candidate->GetTypeId() != TYPEID_UNIT) continue;
            Creature* c = static_cast<Creature*>(candidate);
            if (!CanHitFlare(bot, c, melee)) continue;
            float const distance = std::sqrt(bot->GetDistance(c, true, DIST_CALC_NONE));
            if (distance < nearest || (distance == nearest && c->GetObjectGuid() < pick->GetObjectGuid()))
            { nearest = distance; pick = c; }
        }
        if (!tank && !burnPhase)
            if (Unit* marked = encountertactics::ManualFocus(bot)) pick = marked;
        if (std::getenv("BOT_KARA_AUDIT") && m->curatorPick != pick->GetObjectGuid())
            sLog.outError("[KARA-PICK] tick=%u guid=%u entry=%u targetGuid=%u melee=%u nearest=%.3f x=%.3f y=%.3f z=%.3f",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), pick->GetEntry(), pick->GetGUIDLow(), uint32(melee),
                pick == boss ? -1.0f : nearest, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        m->curatorPickAt = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        m->curatorPick = pick->GetObjectGuid();
        Unit* previous = bot->GetVictim();
        if (previous != pick)
        {
            // Do not finish an offensive cast at the previous target after a target switch.
            if (bot->IsNonMeleeSpellCasted(false, false, true)) bot->InterruptNonMeleeSpells(false);
            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            behavoraudit::Note(bot, behavoraudit::Kind::Target, burnPhase && pick == boss ? "curator_burn" : "curator_nearest", "in_place");
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(pick, melee);
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(pick->GetObjectGuid());
        HoldSeat(bot);
        return true;
    }
    Unit* FocusTarget(Player* bot)
    {
        if (!bot || bot->GetMapId() != MapId || !bot->IsAlive() || !bot->IsInCombat()
            || PlayerbotAI::IsHeal(bot) || !bot->GetPlayerbotAI()) return nullptr;
        auto m = Memory(bot);
        uint32 const now = WorldTimer::getMSTime();
        if (!m->curatorPickAt || WorldTimer::getMSTimeDiff(m->curatorPickAt, now) > 1000) return nullptr;
        Unit* target = bot->GetPlayerbotAI()->GetUnit(m->curatorPick);
        return target && target->IsAlive() && target->IsInMap(bot) && bot->CanAttack(target)
            && PossibleAttackTargetsValue::AllowsTarget(target, bot) ? target : nullptr;
    }
    bool DoomWindow(Unit* target, uint32 doomId)
    {
        if (!IsBoss(target)
            || target->GetHealthPercent() < 15.0f || Evocation(target) || target->HasAura(30403)) return false;
        auto* combat = dynamic_cast<CombatAI*>(static_cast<Creature*>(target)->AI());
        uint32 remaining = 0;
        if (!combat || !combat->GetCombatActionRemaining(CURATOR_ACTION_FLARE, remaining)) return false;
        uint32 cost = 0;
        for (uint32 id : {30236u, 30239u, 30240u, 30241u})
        {
            SpellEntry const* flare = sServerFacade.LookupSpellInfo(id);
            if (!flare) return false;
            uint32 const thisCost = Spell::CalculatePowerCost(flare, target);
            if (!thisCost || (cost && cost != thisCost)) return false;
            cost = thisCost;
        }
        uint32 const flares = std::max(1u, target->GetPower(POWER_MANA) / cost);
        uint32 const until = remaining + (flares - 1) * 11000u;
        SpellEntry const* doom = sServerFacade.LookupSpellInfo(doomId);
        SpellEntry const* evocation = sServerFacade.LookupSpellInfo(30254);
        return doom && evocation && ai::raiddebuff::DoomWindow(until,
            GetSpellDuration(evocation), GetSpellDuration(doom));
    }
    static bool BurstLogDue(Player* bot, uint32 now)
    {
        auto m = Memory(bot);
        return !m->curatorBurstLogAt || WorldTimer::getMSTimeDiff(m->curatorBurstLogAt, now) >= 10000;
    }
    static void NoteBurst(Player* bot, uint32 now) { Memory(bot)->curatorBurstLogAt = now ? now : 1; }
}

namespace ai::curator
{
    bossburst::Decision BurstDecision(Player* bot)
    {
        if (PlayerbotAI::IsHeal(bot)) return bossburst::Decision::Inherit;
        Creature* boss = ActiveBoss(bot);
        return boss ? bossburst::Decide(true, true, true, BurnPhase(bot, boss)) : bossburst::Decision::Inherit;
    }
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions)
    {
        if (!ai)
            return false;
        Player* bot = ai->GetBot();
        Unit* target = bot ? bot->GetVictim() : nullptr;
        if (!target || !target->IsAlive() || target->GetTypeId() != TYPEID_UNIT
            || !BurnPhase(bot, target))
            return false;
        Creature* boss = bot->GetMap()->GetCreature(target->GetObjectGuid());
        bool const engaged = boss && boss->IsInCombat() && partypos::EngagedByParty(bot, boss);
        if (!(bot->IsInCombat() && bot->IsAlive() && !PlayerbotAI::IsHeal(bot)
            && curator::IsBoss(target) && boss && boss->IsAlive() && engaged))
            return false;
        // The ordinary offensive hold still wins: a burst cast must not jump the
        // tank threat gate during Evocation.
        if (AttackAction::WaitingForTankThreat(ai, bot, target))
            return false;
        std::vector<std::string> const& names = actions();
        if (names.empty())
            return false;
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        bool const quiet = !curator::BurstLogDue(bot, now);
        bool logged = false;
        for (std::string const& name : names)
        {
            if (ai->DoSpecificAction(name, Event("curator burst"), true))
            {
                curator::NoteBurst(bot, now);
                sLog.outError("[KARA-BURST] inst=%u guid=%u class=%u evocation=1 eligible=1 spell=%s result=success",
                    bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->getClass()), name.c_str());
                return true;
            }
            if (!quiet)
            {
                logged = true;
                sLog.outError("[KARA-BURST] inst=%u guid=%u class=%u evocation=1 eligible=1 spell=%s result=blocked",
                    bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->getClass()), name.c_str());
            }
        }
        if (logged)
            curator::NoteBurst(bot, now);
        return false;
    }
}

namespace ai::curator
{
    void NoteBurstHeld(Player* bot, char const* action)
    {
        if (!ActiveBoss(bot)) return;
        uint32 const now = WorldTimer::getMSTime();
        if (!BurstLogDue(bot, now)) return;
        NoteBurst(bot, now);
        sLog.outError("[KARA-BURST] bot=%s target=%u spell=%s result=held reason=await-evocation",
            bot->GetName(), Boss, action);
    }
}
