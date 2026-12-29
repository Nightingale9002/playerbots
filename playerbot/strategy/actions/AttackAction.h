#pragma once

#include "playerbot/strategy/Action.h"
#include "MovementActions.h"

namespace ai
{
	class AttackAction : public MovementAction
	{
	public:
		AttackAction(PlayerbotAI* ai, std::string name) : MovementAction(ai, name) {}

    public:
        virtual bool Execute(Event& event) override;
        virtual bool isPossible() override { return !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CLIENT_CONTROL_LOST); }; //Override movement stay.
        bool AttackOrdered(Player* requester, Unit* target);

    protected:
        bool Attack(Player* requester, Unit* target, bool ordered = false);
        bool PetAttack(Player* requester, Unit* target);
        bool IsTargetValid(Player* requester, Unit* target);

        // [threat 2026-10-17 站长口径] 副本/团本专用门禁：非坦克不许打"坦克还没建立仇恨"的目标。
        // 返回 true = 现在还不该打这个目标。野外恒为 false（不限制）。
    public:
        bool IsWaitingForTankThreat(Unit* target) { return WaitingForTankThreat(ai, bot, target); }

        // [2026-10-29] 同一道门的可复用入口：DPS 状态机在副本里也必须守它（否则状态机会 OT）。
        // 参数名故意与成员同名，函数体一行不用改。
        static bool ShouldControlThreat(PlayerbotAI* ai, Player* bot, Unit* target = nullptr, bool strictEliteArea = false);
        static bool IsEliteThreatTarget(Unit const* target);
        static bool CollectorHasLead(Player* collector, Unit* target);
        static bool RedirectingThreatToTank(Player* bot);
        // Requires opening lead even when no additional headroom is requested.
        static bool HasTankThreatRoom(Player* bot, Unit* target, unsigned extra);
        static double ThreatMultiplier(Player* bot);
        static double ThreatCeiling(Player* bot, double tankThreat);
        static bool WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target);
        static bool WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell, unsigned seedExplosions = 1);
        static bool WaitingForCastThreat(Player* bot, Unit* target, SpellEntry const* spell);
        // Damage-bearing area/chain effects, including triggered damage branches.
        static bool IsDamageArea(SpellEntry const* spell);
        // Static full damage / max(cast occupancy, GCD); unknown damage returns zero.
        static float AreaDamageWeight(SpellEntry const* spell);
        // Expected remaining-HP fraction for this candidate, by skill group and head count.
        static float AreaDamageShare(Player* bot, Unit* target, SpellEntry const* candidate);
        static bool AreaCastCanHit(Player* caster, Unit* target, Spell* cast);
        // Full-cast damage threat preview; unsupported damage returns NaN.
        static float AreaDamageThreat(Player* bot, Unit* target, SpellEntry const* spell, unsigned seedExplosions = 1);
        static bool UsesRankedTankCeiling(Unit* target, Player* bot);
        // Damage-only tail window; elite AOE and encounter ceilings never use it.
        // A supplied spell bounds only that cast and its triggered damage, never white hits.
        static bool CanFinishWithinTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell = nullptr);
        // Core damage threat without consuming finite spell modifiers; nullptr is white damage.
        static float DamageThreat(Player* bot, Unit* target, SpellEntry const* spell, float damage, bool critical = false);

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "attack"; }
        virtual std::string GetHelpDescription()
        {
            return "This action makes the bot attack a specified target.\n"
                   "The bot will engage the enemy if it's within range and not friendly or already dead.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {"current target", "old target", "available loot"}; }
#endif 
    };

    class AttackMyTargetAction : public AttackAction
    {
    public:
        AttackMyTargetAction(PlayerbotAI* ai, std::string name = "attack my target") : AttackAction(ai, name) { MakeVerbose(true); }

    public:
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "attack my target"; }
        virtual std::string GetHelpDescription()
        {
            return "This action directs the bot to attack the target you currently have selected.\n"
                   "Useful for coordinating attacks with the bot on a specific enemy.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {"attack target"}; }
#endif 
    };

    class AttackRTITargetAction : public AttackAction
    {
    public:
        AttackRTITargetAction(PlayerbotAI* ai, std::string name = "attack rti target") : AttackAction(ai, name) { MakeVerbose(true); }

    public:
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "attack rti target"; }
        virtual std::string GetHelpDescription()
        {
            return "This action makes the bot attack a target marked with a Raid Target Icon (RTI).\n"
                   "This is useful in group scenarios where specific enemies are marked for focus.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {"rti target", "attack target"}; }
#endif 
    };

    class AttackDuelOpponentAction : public AttackAction
    {
    public:
        AttackDuelOpponentAction(PlayerbotAI* ai, std::string name = "attack duel opponent") : AttackAction(ai, name) {}

    public:
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "attack duel opponent"; }
        virtual std::string GetHelpDescription()
        {
            return "This action makes the bot attack its opponent during a duel.\n"
                   "Use this to have the bot engage in combat when dueling another player.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {"duel target"}; }
#endif 
    };
}
