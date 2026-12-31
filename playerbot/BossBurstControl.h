#pragma once
#include "BossBurstPolicy.h"
#include <cstdint>

class Player;
class PlayerbotAI;
class Unit;
class Item;
struct SpellEntry;

namespace ai { namespace bossburst {
    enum class Stage { Shield, GroupHaste, Personal };
    bool Tick(PlayerbotAI* ai, Stage stage, Actions const& actions);

    Decision ForEncounter(Player* bot);
    bool Held(Player* bot, char const* action);

    // Scope the override to the commanded cast, including its spell checks.
    class ManualPartyHasteCast
    {
    public:
        ManualPartyHasteCast(Player* bot, std::uint32_t spellId)
            : previousBot(activeBot), previousSpell(activeSpell)
        {
            activeBot = bot;
            activeSpell = spellId;
        }
        ~ManualPartyHasteCast()
        {
            activeBot = previousBot;
            activeSpell = previousSpell;
        }
        ManualPartyHasteCast(ManualPartyHasteCast const&) = delete;
        ManualPartyHasteCast& operator=(ManualPartyHasteCast const&) = delete;

        static bool Applies(Player* bot, SpellEntry const* spell, Unit* target, bool itemCast);

    private:
        inline static thread_local Player* activeBot = nullptr;
        inline static thread_local std::uint32_t activeSpell = 0;
        Player* const previousBot;
        std::uint32_t const previousSpell;
    };

    bool OffensiveSpell(SpellEntry const* spell, bool item, unsigned depth = 0);
    bool LongBurstAllowed(Player* bot, SpellEntry const* spell, bool item, Unit* target);
    bool CheckCast(Unit* caster, SpellEntry const* spell, Item* item, Unit* target,
        std::uint32_t itemId, bool& threatRejected);
    bool AllowCast(Unit* caster, SpellEntry const* spell, Item* item, Unit* target, std::uint32_t itemId = 0);
} }
