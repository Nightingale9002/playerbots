#include "playerbot/CombatResourcePolicy.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "Movement/MoveSpline.h"
#include "Entities/Pet.h"
#include "AI/BaseAI/UnitAI.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/FrostRescue.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/CombatControl.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "Combat/ThreatManager.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/AiFactory.h"
#include "playerbot/strategy/paladin/PaladinAuraPolicy.h"
#include "playerbot/HealingStrategy.h"
#include "playerbot/HunterMisdirection.h"
#include "playerbot/encounters/gruul/gruul.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/TargetRulePolicy.h"
#include "Spells/SpellMgr.h"
#include "Spells/Spell.h"
#include <cmath>
#include "Server/DBCStores.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "Entities/Creature.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/ikiss/ikiss.h"
#include "playerbot/encounters/illhoof/illhoof.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/NalorakkTactics.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "Spells/SpellAuras.h"
#include "Groups/Group.h"
#include <algorithm>

bool ai::paladinaura::AllowsProtection(Player* target)
{
    if (zuljin::RoutineRush(target)) return false;
    // Only the marked player can kill their demon. Protection disarms
    // weapon attacks, including ranged attacks, for the duration.
    if (!encountercombat::Isolated(target)) return true;
    switch (target->getClass())
    {
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
        case CLASS_HUNTER:
            return false;
        case CLASS_PALADIN:
            return AiFactory::GetPlayerSpecTab(target)==0; // Holy
        case CLASS_DRUID:
            if (target->GetShapeshiftForm()==FORM_CAT || target->GetShapeshiftForm()==FORM_BEAR
                || target->GetShapeshiftForm()==FORM_DIREBEAR) return false;
            return AiFactory::GetPlayerSpecTab(target)!=1; // Feral
        case CLASS_SHAMAN:
            return AiFactory::GetPlayerSpecTab(target)!=1; // Enhancement
        default:
            return true;
    }
}

namespace ai::resources
{
    bool TryTankLifeTap(PlayerbotAI* ai, Unit* enemy)
    {
        Player* bot = ai->GetBot();
        if (bot->getClass() != CLASS_WARLOCK || !enemy) return false;
        // Wand auto-repeat must yield to both Life Tap and Searing Pain.
        if (bot->IsNonMeleeSpellCasted(false,false,true)) return false;
        // Prefer the pickup when affordable. Losing aggro must never prevent
        // the tap needed to pay for the next Searing Pain.
        if (bot->GetPowerPercent(POWER_MANA) < 25.f && bot->GetHealthPercent() >= 90.f
            && !bot->HasGCD(nullptr) && !ai->SkillIssuedThisTick())
        {
            bool refill = enemy->GetVictim() == bot;
            if (!refill)
            {
                uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id","searing pain")->Get();
                auto const* pain = id ? sSpellTemplate.LookupEntry<SpellEntry>(id) : nullptr;
                refill = pain && bot->GetPower(POWER_MANA) < Spell::CalculatePowerCost(pain,bot);
            }
            if (refill && ai->CastSpell("life tap",bot)) return true;
        }
        return false;
    }
}

namespace ai::encountercombat
{
    bool waves::CollectorRecovering(Player* bot)
    {
        // A live hatcher reserves the pickup lane before the first hatchling.
        return janalai::CollectorRecovering(bot);
    }

    bool TankReadyForRebirth(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_DRUID || !bot->IsAlive() || !bot->IsInWorld()
            || !bot->GetGroup() || bot->HasCharmer() || bot->IsBeingTeleported()
            || !bot->getAttackers().empty()) return false;

        // AttackStop during a targeted cast does not release the threat victim.
        for (auto& ref : bot->getHostileRefManager())
            if (auto* threat = ref.getSource(); threat && threat->getCurrentVictim() == &ref)
                return false;

        // These encounters also define when resurrection is possible between waves.
        if (hyjal::HoldingGate(bot)) return hyjal::IdleRebirth(bot);
        if (the_eye_kaelthas::Prince(bot)) return the_eye_kaelthas::IdleRebirth(bot);
        if (!dpsfsm::InBossFight(bot) || bot->GetGroup()->GetMainTankGuid() == bot->GetObjectGuid()
            || encountergroup::IsAssignedTank(bot, bot)) return false;

        // Reserve future handoffs even when the add or the next boss form is absent.
        if (hydross::HasTankDuty(bot) || alar::HasTankDuty(bot) || vashj::HasTankDuty(bot)
            || solarian::OwnsPost(bot) || void_reaver::SharedBoss(bot)) return false;
        lurker::Post post{};
        Creature* boss = nullptr;
        if (lurker::SubmergedPost(bot, post, boss) && post.pickup) return false;
        if (janalai::ActiveInstance(bot))
        {
            auto const tanks = janalai::AssignTanks(bot);
            if (bot == tanks.main || bot == tanks.adds) return false;
        }
        if (bot->GetMapId() == malacrass::MapId)
        {
            auto const plan = malacrass::Current(bot);
            if (plan.active && (bot->GetObjectGuid() == plan.bossTank || bot->GetObjectGuid() == plan.coverTank))
                return false;
        }

        // Include live pickup orders and dynamically assigned owners, not assist targets.
        for (auto& ref : bot->getHostileRefManager())
        {
            Unit* enemy = ref.getSource() ? ref.getSource()->getOwner() : nullptr;
            if (enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                && enemy->IsInCombat() && encountergroup::IsOwner(bot, enemy)) return false;
        }
        return true;
    }

    bool OwnsMisdirection(Player* bot)
    {
        return hyjal::ReserveRedirect(bot) || vashj::Shielded(bot) || karathress::OwnsRedirect(bot) || gruul::OwnsMisdirection(bot)
            || council::OwnsRedirect(bot) || magtheridon::HasPrepullPost(bot);
    }

    bool UsesWorkingPositionSweep(Player const* bot)
    {
        return gruul::EncounterInProgress(bot);
    }

    static float SlowLeft(Unit* add, int32 slow)
    {
        float left = 0.f;
        if (slow < 0)
            for (Aura* aura : add->GetAurasByType(SPELL_AURA_MOD_DECREASE_SPEED))
                if (aura && aura->GetModifier()->m_amount == slow)
                {
                    int32 const ms = aura->GetAuraDuration();
                    if (ms < 0) return 6.f; // Longest modeled travel including the margin.
                    left = std::max(left, ms * .001f);
                }
        return left;
    }

    // Place rank one ahead of a loose melee mob, before the next pulse is late.
    // Keep the mob inside the radius and retain all normal cast/impact checks.
    bool TryChaseSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds)
    {
        Player* bot = ai->GetBot();
        Creature* first = nullptr;
        float nearest = 0.f;
        for (Creature* add : adds)
        {
            Unit* victim = add->GetVictim();
            if (!victim || !victim->IsPlayer() || !victim->IsAlive() || !add->IsMoving()
                || add->hasUnitState(UNIT_STAT_ROOT) || add->GetCombatManager().IsInEvadeMode()
                || targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))) continue;
            Player* player = static_cast<Player*>(victim);
            if (player->GetGroup() != bot->GetGroup() || PlayerbotAI::IsTank(player)
                || (!PlayerbotAI::IsHeal(player) && !ai->IsRanged(player))) continue;
            float const gap = add->GetDistance(player, false, DIST_CALC_COMBAT_REACH_WITH_MELEE);
            if (gap > 10.f || (first && gap >= nearest)
                || SlowLeft(add, add->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED)) > 1.5f) continue;
            first = add;
            nearest = gap;
        }
        if (!first || (bot->GetMapId() != 534 && PackSlowMage(bot, first) != bot)) return false;
        Unit* player = first->GetVictim();
        float const dx = player->GetPositionX() - first->GetPositionX();
        float const dy = player->GetPositionY() - first->GetPositionY();
        float const advance = std::min(.5f, 5.f / std::max(1.f, std::hypot(dx, dy)));
        float const x = first->GetPositionX() + advance * dx;
        float const y = first->GetPositionY() + advance * dy;
        float const z = first->GetPositionZ() + advance * (player->GetPositionZ() - first->GetPositionZ());
        return TryBlizzardSlow(ai, {first}, x, y, z, true, true);
    }

    unsigned CountUnslowed(std::vector<Creature*> const& adds, float x, float y, float z, float radius)
    {
        unsigned count = 0;
        for (Creature* add : adds)
            if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))
                && add->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) == 0
                && add->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius)
                ++count;
        return count;
    }

    Creature* IncomingBlizzardTarget(Player* bot,float x,float y,float z,float radius)
    {
        return vashj::IncomingSnow(bot,x,y,z,radius);
    }

    bool HasImprovedBlizzard(Player* bot)
    {
        return bot->HasOverrideScript(836) || bot->HasOverrideScript(988) || bot->HasOverrideScript(989);
    }

    bool TryBlizzardSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds, float x, float y, float z, bool rankOne, bool refreshChase)
    {
        Player* bot = ai->GetBot();
        uint32 spellId = rankOne ? 10u : ai->GetAiObjectContext()->GetValue<uint32>("spell id", "blizzard")->Get();
        SpellEntry const* spell = nullptr;
        // Let native cast checks choose the highest learned rank we can use now.
        for (; spellId; spellId = sSpellMgr.GetPrevSpellInChain(spellId))
        {
            spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
            if (spell && bot->HasSpell(spellId) && bot->IsSpellReady(*spell)
                && ai->CanCastSpell(spellId, x, y, z, 0))
                break;
        }
        if (!spellId) return false;

        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(spellId, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.0f)
            return false;

        // An assigned mage can refresh on the chase line before chill expires.
        unsigned count = CountUnslowed(adds, x, y, z, radius);
        if (!count && rankOne && refreshChase && adds.size() == 1
            && adds.front()->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius)
            count = 1;
        if (!count && rankOne && adds.size() == 1 && vashj::AssignedBlizzardSlow(bot, adds.front())
            && !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(adds.front()))
            && (adds.front()->GetDistance(x, y, z, DIST_CALC_NONE) <= radius * radius
                || IncomingBlizzardTarget(bot,x,y,z,radius)==adds.front()))
            count = 1;
        if (!count
            || !dpsfsm::CanStartDamageArea(bot, spell, x, y, z)
            || !ai->CastSpell(spellId, x, y, z))
            return false;

        PlayerbotAI::RecordSpellCast(bot->GetObjectGuid(), spellId);
        sLog.outDebug("[AREA-SLOW] Blizzard bot=%s spell=%u pickup=%.2f/%.2f/%.2f targets=%u",
            bot->GetName(), spellId, x, y, z, count);
        return true;
    }

    bool PreferFlamestrike(Player* bot)
    {
        return the_eye_kaelthas::WeaponsActive(bot);
    }

    bool ManagesPackSlow(Player* bot)
    {
        return bot && bot->getClass() == CLASS_MAGE && (waves::Active(bot) || morogrim::Engaged(bot));
    }

    bool IncomingToTank(Unit* add)
    {
        Unit* victim = add->GetVictim();
        return victim && victim->IsPlayer() && PlayerbotAI::IsTank(static_cast<Player*>(victim))
            && waves::Incoming(static_cast<Player*>(victim), add);
    }

    // Reuse the current wave observation for both casts and the damage roster.
    static bool PackNeedsSlow(Player* member)
    {
        if (waves::Active(member)) return janalai::NeedsPackSlow(member);
        return morogrim::Engaged(member) && morogrim::NeedsPackSlow(member);
    }

    Player* PackSlowMage(Player* member, Unit* center)
    {
        Group* group = member ? member->GetGroup() : nullptr;
        if (!group || !PackNeedsSlow(member)) return nullptr;
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(10);
        if (!spell) return nullptr;
        Player* chosen = nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* mage = ref->getSource();
            if (!mage || mage->getClass() != CLASS_MAGE || !mage->IsInWorld() || !mage->IsInMap(member)
                || !mage->IsAlive() || mage->IsGameMaster() || mage->isRealPlayer() || !mage->GetPlayerbotAI()
                || !mage->HasSpell(10) || !HasImprovedBlizzard(mage)) continue;
            // Keep a live channel. Do not rotate the assignment on its GCD.
            Spell* cast = mage->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (cast && cast->m_spellInfo && sSpellMgr.GetFirstSpellInChain(cast->m_spellInfo->Id) == 10)
                return mage;
            if (mage->IsFalling() || mage->HasAura(45438)
                || mage->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)) continue;
            // Roster estimates must not gain a damage mage during a normal GCD.
            if (center && (mage->GetPlayerbotAI()->SkillIssuedThisTick() || mage->IsMoving()
                || mage->HasGCD(nullptr) || !mage->IsSpellReady(*spell)
                || mage->IsNonMeleeSpellCasted(false, false, true))) continue;
            uint32 cost = Spell::CalculatePowerCost(spell, mage);
            if (SpellEntry const* nova = sSpellTemplate.LookupEntry<SpellEntry>(122); nova && mage->HasSpell(122))
                cost += Spell::CalculatePowerCost(nova, mage);
            if (mage->GetPower(POWER_MANA) < cost || (chosen && chosen->GetGUIDLow() < mage->GetGUIDLow()))
                continue;
            if (center && !mage->GetPlayerbotAI()->CanCastSpell(spell->Id, center->GetPositionX(),
                center->GetPositionY(), center->GetPositionZ(), 0)) continue;
            chosen = mage;
        }
        return chosen;
    }

    bool TryPackSlow(PlayerbotAI* ai, std::vector<Creature*> const& adds,
        waves::Pickups const& collected)
    {
        Player* bot = ai->GetBot();
        if (adds.empty() || !HasImprovedBlizzard(bot) || !bot->HasSpell(10)) return false;
        if (!PackNeedsSlow(bot)) return false;
        if (Spell* cast = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            return cast->m_spellInfo && cast->m_spellInfo->Id == 10;
        if (ai->SkillIssuedThisTick() || bot->IsMoving() || bot->HasGCD(nullptr)
            || bot->IsNonMeleeSpellCasted(false, false, true)) return false;

        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(10);
        if (!spell) return false;
        if (TryChaseSlow(ai, adds)) return true;
        std::vector<Creature*> incoming, eligible, leaks;
        for (Creature* add : adds)
        {
            if (IncomingToTank(add)) { incoming.push_back(add); continue; }
            Unit* victim = add->GetVictim();
            if (!victim || !victim->IsPlayer() || !victim->IsAlive()
                || add->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) != 0
                || add->hasUnitState(UNIT_STAT_ROOT)
                || targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(add))) continue;
            Player* player = static_cast<Player*>(victim);
            bool const tank = PlayerbotAI::IsTank(player);
            bool const rear = !tank && (PlayerbotAI::IsHeal(player)
                || (player->GetPlayerbotAI() && player->GetPlayerbotAI()->IsRanged(player)));
            // A fresh leak needs rescue even before the damage gate admits it.
            // Do not slow distant spawn targets before they reach the pickup.
            if (rear && add->IsWithinDistInMap(player, 10.f)) leaks.push_back(add);
            else if (!collected.count(add->GetObjectGuid())) continue;
            eligible.push_back(add);
        }
        if (eligible.empty()) return false;
        float radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[EFFECT_INDEX_0]));
        bot->ApplySpellMod(spell->Id, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.f) return false;

        Creature* best = nullptr;
        unsigned bestLeaks = 0, bestCount = 0;
        for (Creature* center : eligible)
        {
            float const x = center->GetPositionX(), y = center->GetPositionY(), z = center->GetPositionZ();
            if (std::any_of(incoming.begin(), incoming.end(), [&](Creature* other)
            {
                float const reach = radius + other->GetCombatReach();
                return other->GetDistance(center, true, DIST_CALC_NONE) <= reach * reach;
            })) continue;
            unsigned const count = CountUnslowed(eligible, x, y, z, radius);
            if (!count) continue;
            unsigned const danger = CountUnslowed(leaks, x, y, z, radius);
            if (best && (danger < bestLeaks || (danger == bestLeaks && (count < bestCount
                || (count == bestCount && !(center->GetObjectGuid() < best->GetObjectGuid())))))) continue;
            if (!ai->CanCastSpell(spell->Id, x, y, z, 0)
                || !dpsfsm::CanStartDamageArea(bot, spell, x, y, z)) continue;
            best = center;
            bestLeaks = danger;
            bestCount = count;
        }
        if (!best) return false;
        if (PackSlowMage(bot, best) != bot) return false;
        return TryBlizzardSlow(ai, eligible, best->GetPositionX(), best->GetPositionY(), best->GetPositionZ(), true);
    }



    bool HealDuringPickup(Player* member, Creature* enemy)
    {
        return enemy && enemy->GetMapId() == vashj::MapId && vashj::HealDuringPickup(member, enemy);
    }

    // Only these pickup mechanics may pause unrelated casts across the raid.
    // This is separate from opening ownership and per-target threat limits.
    bool RaidPickupTarget(Player* member, Creature* enemy)
    {
        if (!member || !enemy || !enemy->IsInMap(member)) return false;
        switch (enemy->GetMapId())
        {
            case 548:
                return leotheras::IsBoss(enemy) || enemy->GetEntry() == 21216 // Hydross resets
                    || lurker::GuardianRoute(enemy) != 0;
            case 568:
                return zuljin::HoldForThreatReset(member, enemy);
            case 544:
                return enemy->GetEntry() == 17257; // Magtheridon, not his channelers
            default:
                return false;
        }
    }

    Pickup PickupFor(Player* member, Creature* enemy)
    {
        if (malacrass::Reserved(member, enemy)) return Pickup::Proceed;
        // Hatchers follow their egg route, not tank threat. Hatchlings have
        // their own per-target pickup gate; neither should freeze the raid.
        if (enemy && (janalai::IsHatcher(enemy) || enemy->GetEntry() == NPC_HATCHLING)
            && janalai::ActiveInstance(member)) return Pickup::Proceed;
        // Pack AoE is gated separately. A random fixate also needs no tank.
        if ((enemy && enemy->GetMapId() == karathress::Map &&
            (enemy->GetEntry() == karathress::Fire || enemy->GetEntry() == karathress::Cyclone))
            || morogrim::ManagesSummon(member, enemy) || leotheras::Whirling(enemy))
            return Pickup::Proceed;
        Player* tank = leotheras::DemonTank(member, enemy);
        if (!tank) return Pickup::Default;
        return AssignedPickup(enemy->getThreatManager().getThreat(tank));
    }

    Redirect RedirectThreat(PlayerbotAI* ai)
    {
        bool handled = false;
        bool const cast = leotheras::TryRedirect(ai, handled);
        return RedirectResult(handled, cast);
    }

    bool CanRebuffAsOffTank(Player* bot, Unit* target)
    {
        if (!leotheras::IsBoss(target)) return false;
        Unit* victim = target->GetVictim();
        return victim && victim != bot && victim->IsPlayer()
            && (PlayerbotAI::IsTank(static_cast<Player*>(victim))
                || leotheras::DemonTank(bot, target) == victim);
    }

    Unit* SharedTankFocus(Player* bot)
    {
        Unit* target = curator::FocusTarget(bot);
        return curator::IsBoss(target) ? target : nullptr;
    }

    bool UsesPeriodicTriage(Player* bot)
    {
        return bot->GetMapId() == 548 || bot->GetMapId() == 550 || bot->GetMapId() == 568;
    }

    bool FireResistanceTankTarget(Unit const* target)
    {
        if (!target || !target->IsAlive() || !target->IsCreature()) return false;
        switch (target->GetEntry())
        {
            case 17225: // Nightbane
            case 19514: // Al'ar
            case 20062: // Capernian
            case 21215: // Leotheras
            case 22997: // Flame of Azzinoth
                return true;
            default:
                return false;
        }
    }

    bool HoldSpellForMana(Player* bot, Unit* target, SpellEntry const* spell)
    {
        return leotheras::ReserveMana(bot, target, spell);
    }

    resources::Window ManaWindow(Player* bot, Unit* target, dpsfsm::Spec spec)
    {
        using resources::Role;
        using resources::Window;
        if (!bot || !bot->IsInCombat()) return Window::Ordinary;
        if (target && (target->GetTypeId() != TYPEID_UNIT || !target->IsAlive() || !bot->IsInMap(target)))
            target = nullptr;

        // Resolve role only for participating encounters. A healer may have no victim.
        auto actor = [bot, spec]()
        {
            Role const role = PlayerbotAI::IsTank(bot) ? Role::Tank
                : PlayerbotAI::IsHeal(bot) ? Role::Healer : Role::Damage;
            return resources::Actor{role, bot->getClass(), spec};
        };
        if (target && curator::IsBoss(target))
        {
            if (curator::BurnPhase(bot, target)) return Window::Burn;
            return actor().Matches(Role::Damage) ? Window::Conserve : Window::Ordinary;
        }
        if (bot->GetMapId() == vashj::MapId)
        {
            Window const window = vashj::ManaWindow(bot, target, actor());
            if (window != Window::Ordinary) return window;
        }
        if (target && (QuickKillAdd(target) || UrgentFocus(target))) return Window::Urgent;
        return Window::Ordinary;
    }

    unsigned ManaReserve(Player* bot)
    {
        return leotheras::InnerManaReserve(bot);
    }

    bool RecallPet(Player* bot, Unit* target)
    {
        if (leotheras::RecallPet(bot, target) || zuljin::RecallPet(bot, target) || alar::RecallPet(bot, target)) return true;
        if (!bot || !bot->IsInCombat()) return false;
        Pet* pet = bot->GetPet();
        if (!pet || !pet->IsAlive() || !pet->IsInWorld() || !pet->IsInMap(bot)) return false;

        // The FSM recall and PetAI's immediate defensive assist must agree.
        if (!partypos::SafeFromHazards(bot, pet->GetPositionX(), pet->GetPositionY())) return true;

        // Once clear, do not order a melee pet back onto Malacrass while
        // his floor is still unsafe. A safe existing attack can continue.
        Unit* const enemy = target ? target : bot->GetVictim();
        return bot->GetMapId() == malacrass::MapId && enemy && enemy->GetEntry() == malacrass::Boss
            && enemy->IsInMap(bot) && !pet->GetVictim() && pet->AI() && pet->AI()->IsMeleeEnabled()
            && !partypos::SafeFromHazards(bot, enemy->GetPositionX(), enemy->GetPositionY());
    }

    bool SuspendOrdinaryFormation(Player* leader)
    {
        // The fixate window is raid-wide, even if the planner currently
        // selected the demon instead of the spinning humanoid.
        return leotheras::WhirlwindActive(leader);
    }

    bool HoldThreatRelief(Player* bot)
    {
        return leotheras::HoldThreatRelief(bot);
    }

    bool SoulstoneReserved(Player* bot)
    {
        return leotheras::SoulstoneReserved(bot);
    }

    bool HasFireResistanceDuty(Player* bot)
    {
        return leotheras::FireGearFor(bot) || the_eye_kaelthas::FireGearFor(bot) || hyjal::FireGearFor(bot);
    }

    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank)
    {
        return leotheras::PreloadDot(bot, boss, firstRank);
    }

    bool PreferDirectDamage(Unit* target, unsigned lifetimeMs)
    {
        return leotheras::ReserveDirectDamage(target, lifetimeMs)
            || zuljin::ReserveDirectDamage(target, lifetimeMs);
    }

    bool QuickKillPack(Unit* target)
    {
        return malacrass::TrapSnake(target);
    }

    bool QuickKillAdd(Unit* target)
    {
        if (!target || target->GetTypeId() != TYPEID_UNIT || !target->IsAlive()) return false;
        Creature* add = static_cast<Creature*>(target);
        if (add->IsTotem() || QuickKillPack(add)) return true;
        // Vashj elementals have 6,986 HP. Curator flares were observed at 13,273.
        // Use maximum health so a wounded elite never changes its rotation.
        if (add->GetMaxHealth() > 14000 || add->GetEntry() == morogrim::Lurker
            || waves::IsHatchling(add)) return false;
        if (vashj::IsElemental(add) || curator::IsFlare(add)) return true;
        return add->IsTemporarySummon() && !bosshealing::IsBoss(add)
            && PossibleAttackTargetsValue::PriorityRankOf(add) == 5;
    }

    bool UsesTimedDoom(Unit const* target)
    {
        return curator::IsBoss(target);
    }

    bool DoomWindow(Unit* target, unsigned spell)
    {
        return curator::DoomWindow(target, spell);
    }

    Creature* TimedDoomTarget(Player* bot)
    {
        return curator::ActiveBoss(bot);
    }

    bool KeepWisdomSeal(Player* bot)
    {
        // Overlapping Thrall waves leave no drinking window. Do not spend
        // Wisdom on each new target while the gate tank needs Consecration.
        return bot && ((bot->GetMapId() == 550 && alar::WisdomCollector(bot))
            || (bot->getClass() == CLASS_PALADIN && PlayerbotAI::IsTank(bot) && hyjal::HordeWave(bot)));
    }

    bool HoldConsecration(Player* bot)
    {
        if (bot && bot->GetMapId() == 550 && alar::HoldConsecration(bot)) return true;
        return janalai::HoldConsecration(bot) || malacrass::HoldConsecration(bot)
            || hydross::HoldConsecration(bot) || morogrim::HoldConsecration(bot) || leotheras::HoldConsecration(bot);
    }

    bool PreferAgony(Unit* target)
    {
        return hydross::HasFormation(target) || leotheras::IsBoss(target);
    }

    bool HoldManaPet(Unit* target, unsigned lifetimeMs)
    {
        return leotheras::IsBoss(target) && target->GetHealthPercent() > 15.f
            && leotheras::ReserveDirectDamage(target, lifetimeMs);
    }

    bool PreferVengeance(Unit const* target)
    {
        return leotheras::Humanoid(target);
    }

    Player* SpecialHealingAnchor(Player* bot)
    {
        if (Player* kite=vashj::Kiter(bot)) return kite;
        return leotheras::HealingAnchor(bot);
    }

    bool MaintainHealerSalvation(Player* bot)
    {
        return leotheras::InEncounterArea(bot);
    }

    bool NeedsDirectPrecast(Unit* patient, bool* opening)
    {
        if (patient && patient->GetMapId() == 550)
        {
            // The short missile channel needs the fast direct heal on every pulse.
            if (opening) *opening = false;
            return solarian::MissilePulse(patient) != nullptr;
        }
        Aura* pulse = zuljin::ClawPulse(patient);
        if (opening)
            *opening = pulse && pulse->GetAuraDuration() > 0
                && pulse->GetAuraMaxDuration() - pulse->GetAuraDuration() < 1500;
        return pulse != nullptr;
    }

    bool NeedsPeriodicHealing(Unit* patient)
    {
        if (patient && patient->GetMapId() == 568)
            return NeedsDirectPrecast(patient) || zuljin::RushBleed(patient);
        return leotheras::BleedingPlayer(patient)
            || (patient && patient->GetMapId() == 550
                && (solarian::MissilePulse(patient) || void_reaver::Pounding(patient, 1000)));
    }

    bool PeriodicDamageDue(Unit* patient, unsigned withinMs)
    {
        if (patient && patient->GetMapId() == 568)
        {
            for (auto* aura : {zuljin::ClawPulse(patient), zuljin::RushBleed(patient)})
                if (aura && PeriodicTickDue(aura->GetPeriodicTimer(), aura->GetAuraDuration(), withinMs))
                    return true;
            return false;
        }
        if (patient && patient->GetMapId() == 550)
            if (Aura* pulse = solarian::MissilePulse(patient))
                return PeriodicTickDue(pulse->GetPeriodicTimer(), pulse->GetAuraDuration(), withinMs);
        return leotheras::BleedDue(patient, withinMs)
            || (patient && patient->GetMapId() == 550 && void_reaver::Pounding(patient, withinMs));
    }

    bool Isolated(Player* bot)
    {
        return leotheras::Whispered(bot);
    }

    bool TickIsolated(PlayerbotAI* ai)
    {
        return leotheras::Tick(ai);
    }

    bool PersonalTarget(Player* bot, Unit* target)
    {
        return leotheras::PersonalTarget(bot, target);
    }

    Player* ControlledTarget(Player* bot)
    {
        return leotheras::MadnessTarget(bot);
    }

    bool IsControlledTarget(Player* bot, Unit* target)
    {
        return leotheras::Madness(bot, target);
    }

    Creature* ReleasedBoss(Player* bot)
    {
        return leotheras::TankPickupBoss(bot);
    }

    bool UsesStationaryAttack(Unit const* target)
    {
        return curator::IsFlare(target);
    }

    bool BurnFocus(Player* bot)
    {
        return curator::BurnPhase(bot, curator::FocusTarget(bot));
    }

    bool AllowAddRescore(Unit* target)
    {
        return illhoof::IsBoss(target);
    }

    bool UrgentFocus(Unit* target)
    {
        return illhoof::IsChain(target);
    }

    bool TickCastCover(PlayerbotAI* ai)
    {
        return ikiss::Tick(ai);
    }

    DamagePlan DamageTargets(PlayerbotAI* ai, bool melee, std::function<Unit*()> const& priority)
    {
        Player* bot = ai->GetBot();
        if (bot && bot->GetMapId() == 534 && !melee)
            if (Unit* add = hyjal::InfernalFocus(ai))
                return {add, hyjal::HordeWave(bot) && bot->getClass() != CLASS_HUNTER
                    ? FocusMode::AreaFirst : FocusMode::Single};
        if (bot && bot->GetMapId() == 550)
        {
            if (Unit* ember = alar::EmberFocus(bot))
                return {ember, FocusMode::Single};
            if (Unit* late = the_eye_kaelthas::LateDamage(bot))
            {
                Unit* marked = priority();
                if (marked && PossibleAttackTargetsValue::IsPlayerSkullMarked(marked, bot)
                    && PossibleAttackTargetsValue::AllowsDamageTarget(marked, bot))
                    return {marked, FocusMode::Single};
                return {late, FocusMode::Single};
            }
            bool areaFirst = false;
            if (Unit* weapon = the_eye_kaelthas::WeaponDamageFocus(bot, priority, areaFirst))
                if (!PossibleAttackTargetsValue::IsPlayerSkullMarked(weapon, bot)
                    && PossibleAttackTargetsValue::AllowsDamageTarget(weapon, bot))
                    return {weapon, areaFirst ? FocusMode::AreaFirst : FocusMode::Single};
            if (Unit* agent = solarian::DamageFocus(bot))
            {
                // Keep the priest as the single-target fallback while agents remain.
                // A player's skull or any unrelated priority still takes precedence.
                if (Unit* marked = priority())
                    if (PossibleAttackTargetsValue::AllowsDamageTarget(marked, bot))
                        return {marked, solarian::IsWave(marked) && !PossibleAttackTargetsValue::IsPlayerSkullMarked(marked, bot)
                            ? FocusMode::AreaFirst : FocusMode::Single};
                return {agent, FocusMode::AreaFirst};
            }
        }
        if (Unit* helper = malacrass::HelperFocus(bot))
        {
            // Preserve player skull and priority-five summons (Fire Nova Totem).
            Unit* marked = priority();
            return {marked && PossibleAttackTargetsValue::AllowsDamageTarget(marked, bot)
                ? marked : helper, FocusMode::Single};
        }
        bool ready = false;
        if (Unit* focus = vashj::Focus(bot,melee))
        {
            if (Unit* elite = vashj::NearbyElite(bot, focus))
                return {focus, FocusMode::AreaPair, elite};
            return {focus, vashj::BurnElites(bot, focus) ? FocusMode::AreaPair : FocusMode::Single};
        }
        if (vashj::Shielded(bot)) return {nullptr,FocusMode::Hold};
        if (Unit* focus = karathress::Focus(bot,melee))
            return {focus, FocusMode::Single};
        if (Creature* boss = morogrim::DamageFocus(bot, ready))
            return {boss, DamageMode(true, false, ready)};

        bool submerged = false;
        Unit* target = lurker::DamageFocus(ai, melee, priority, submerged);
        return {target, DamageMode(target != nullptr, submerged, false)};
    }

    bool HoldAutomaticFocus(Player* bot)
    {
        lurker::Post post{};
        Creature* boss = nullptr;
        return lurker::SubmergedPost(bot, post, boss);
    }

    bool PackReady(Player* bot)
    {
        bool ready = false;
        return morogrim::DamageFocus(bot, ready) && ready;
    }

    TankAssignment TankTargets(Player* bot, Unit* current, std::vector<Unit*>& targets)
    {
        if (bot && bot->GetMapId() == 550)
        {
            Unit* handoff = nullptr;
            if (alar::TankTargets(bot, targets, handoff)
                || the_eye_kaelthas::LateTanks(bot, targets)
                || the_eye_kaelthas::TankTargets(bot, targets)
                || solarian::TankTargets(bot, targets))
            {
                bool const restart = current && current->GetEntry() == 18805
                    && !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING);
                return {true, targets.empty() || (targets.front() == current && bot->GetVictim() == current && !restart)
                    ? nullptr : targets.front(), handoff};
            }
            if (Unit* boss = void_reaver::SharedBoss(bot))
            {
                targets.assign(1, boss);
                return {true, current != boss || bot->GetVictim() != boss ? boss : nullptr};
            }
        }
        if (hyjal::TankTargets(bot, targets) || malacrass::TankTargets(bot, targets) || vashj::TankTargets(bot, targets) || karathress::TankTargets(bot, targets)
            || leotheras::TankTargets(bot, targets))
        {
            if (targets.empty()) return {true, nullptr};
            Unit* const first = targets.front();
            // Reclaim a boss or infernal from another tank as well as from
            // a non-tank. Keep the ordinary taunt immunity and spell checks.
            Unit* transfer = bot->GetMapId() == 534 && first->GetVictim() && first->GetVictim() != bot
                && hyjal::Owner(bot, first) == bot ? first : nullptr;
            if (first != current) return {true, first, transfer};
            // A tank can taunt Vashj after its assigned elite dies while the
            // snapshot already names Vashj. Re-arm the actual melee attack.
            bool const checkAttack = bot->GetMapId() == 534 || leotheras::IsBoss(current)
                || (current && current->GetEntry() == vashj::Boss && bot->GetMapId() == vashj::MapId);
            bool const restart = checkAttack && (bot->GetVictim() != current || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING));
            return {true, restart ? first : nullptr, transfer};
        }
        if (morogrim::TankTargets(bot, targets))
        {
            if (targets.empty()) return {true, nullptr};
            Unit* first = targets.front();
            bool const change = std::find(targets.begin(), targets.end(), current) == targets.end()
                || (current != first && first == morogrim::LooseTarget(bot));
            return {true, change ? first : nullptr};
        }

        lurker::Post post{};
        Creature* boss = nullptr;
        if (!lurker::SubmergedPost(bot, post, boss)) return {};
        if (!post.pickup) return {true, nullptr};
        Creature* guardian = lurker::AddFocus(bot, boss, post,
            [bot](Creature* add) { return PossibleAttackTargetsValue::AllowsTarget(add, bot); });
        if (!guardian) return {true, nullptr};
        targets.push_back(guardian);
        return {true, (current != guardian || bot->GetVictim() != guardian) ? guardian : nullptr};
    }

    Recovery CollectorRecovery(Player* bot)
    {
        if (Creature* boss = zuljin::RecoveryBoss(bot))
            return {boss, "zuljin-wisdom", true};
        if (bot->getClass() == CLASS_PALADIN)
            if (Creature* boss = morogrim::RecoveryBoss(bot))
                return {boss, "morogrim-collector-recovery"};
        if (Creature* boss = hydross::CollectorRecoveryBoss(bot))
            return {boss, "hydross-collector-recovery"};
        return {};
    }

    bool UsesTankRotation(Unit const* target)
    {
        return hydross::HasFormation(target);
    }

    bool HasResistanceGear(Player* tank)
    {
        return hydross::GearFor(tank) != hydross::ResistanceGear::None;
    }

    Player* NatureResistanceAnchor(Player* hunter)
    {
        return hydross::ResistanceTank(hunter, false);
    }

    bool MaintainTremor(Player* bot)
    {
        return vashj::Shielded(bot) || (bot && bot->GetMapId() == 550 && solarian::VoidPhase(bot));
    }

    Player* FrostTotemAnchor(Player* bot)
    {
        return hydross::FrostTotemAnchor(bot);
    }

    Player* GroundingAnchor(Player* bot)
    {
        return vashj::GroundingAnchor(bot);
    }

    Player* FrostCoverageAnchor(Player* bot)
    {
        return morogrim::Engaged(bot) && !bot->HasAura(27152) ? bot : hydross::FrostTotemAnchor(bot);
    }

    bool NeedsFrostAura(Player* bot)
    {
        return hydross::IsCollector(bot) || morogrim::Engaged(bot);
    }

    Player* RotationHealingAnchor(Player* bot)
    {
        return hydross::HealingAnchor(bot);
    }

    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled)
    {
        if (target && target->GetMapId() == 550)
            return alar::OpeningTank(bot, target);
        // TankFocus keeps the boss on its current tank and sends the other
        // tank to the unreserved helper. The opener can be that other tank.
        if (target && target->GetMapId() == malacrass::MapId && target->GetEntry() == malacrass::Boss
            && target->IsInCombat() && bot && bot->GetGroup() && target->IsInMap(bot))
        {
            Unit* victim = target->GetVictim();
            if (!victim || !victim->IsPlayer()) return nullptr;
            Player* holder = static_cast<Player*>(victim);
            return holder->GetGroup() == bot->GetGroup() && holder->IsAlive() && !holder->HasCharmer()
                && PlayerbotAI::IsTank(holder) ? holder : nullptr;
        }
        return hydross::AssignedBossTank(bot, target, scheduled);
    }

    bool RotationReady(Player* bot, Unit* target)
    {
        return hydross::ReadyForPull(bot, target);
    }

    bool CollectorWave(Player* bot)
    {
        return hydross::CollectorWave(bot);
    }

    Player* SpawnRescueTarget(Player* bot)
    {
        return hydross::SpawnRescueTarget(bot);
    }

    float RescueNovaRadius(Player* bot)
    {
        SpellEntry const* nova = sSpellTemplate.LookupEntry<SpellEntry>(122);
        if (!nova) return 0.0f;
        float radius = 0.0f;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(nova->EffectRadiusIndex[i])));
        bot->ApplySpellMod(nova->Id, SPELLMOD_RADIUS, radius, false);
        return radius;
    }

    bool RescueNova(Player* bot, Unit* target)
    {
        return morogrim::RescueNova(bot, target) || janalai::RescueNova(bot, target);
    }

    Creature* LooseTarget(Player* bot)
    {
        return morogrim::LooseTarget(bot);
    }

    bool CollectingPack(Player* bot)
    {
        return morogrim::Collecting(bot);
    }

    bool DefendWave(PlayerbotAI* ai, WavePost& post)
    {
        return hyjal::Defend(ai, post);
    }

    bool CommittedWaveTarget(Player* bot, Unit* enemy)
    {
        return hyjal::Invader(bot, enemy);
    }

    bool PreparingPack(Player* bot)
    {
        return karathress::Collecting(bot) || hydross::CollectorWave(bot) || morogrim::Collecting(bot)
            || hyjal::Preparing(bot);
    }

    bool UsesCollectedPack(Player* bot)
    {
        return morogrim::Engaged(bot);
    }

    bool HasRecoveryApproach(Player* bot)
    {
        return morogrim::Engaged(bot);
    }

    Creature* HealerRecoveryAdd(Player* bot, bool& inPosition)
    {
        return vashj::RecoveryElite(bot, inPosition);
    }

    bool ApproachRecoveryAdd(Player* bot, Creature* add)
    {
        return vashj::ApproachRecoveryElite(bot, add);
    }

    bool RequiresIndividualPickup(Unit* enemy)
    {
        return lurker::GuardianRoute(enemy) != 0;
    }

    bool HasCollectorRecovery(Player* bot)
    {
        return zuljin::RecoveryBoss(bot) || hydross::CollectorRecoveryBoss(bot) || morogrim::RecoveryBoss(bot);
    }

    bool IsRecoveryTarget(Player* bot, Unit* victim)
    {
        return victim == zuljin::RecoveryBoss(bot) || victim == hydross::CollectorRecoveryBoss(bot)
            || victim == morogrim::RecoveryBoss(bot);
    }

    bool HoldCollectorCharge(Player* bot, Unit* target)
    {
        if (vashj::HoldCharge(bot, target)) return true;
        return target && target->GetEntry() == morogrim::Lurker && morogrim::Owner(bot, target)
            && morogrim::LooseTarget(bot) != target;
    }

    uint64 FlameWave(Player* bot)
    {
        return bot->GetMapId() == 548 ? morogrim::WaveStart(bot) : nightbane::AirWave(bot);
    }

    bool IsPackSeedTarget(Player* bot, Unit* target)
    {
        return target && target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == morogrim::Lurker
            && morogrim::ManagesSummon(bot, static_cast<Creature*>(target));
    }

    namespace
    {
        // Cache caster eligibility only for this map update. A different pack
        // can be in a different lane, out of range, or immune to a school.
        waves::ClearRoster const& DamageRoster(Player* member, Unit* enemy)
        {
            enum class Source { Unused, Seed, Fire, Arcane, BeastMastery, Fury };
            struct Cache
            {
                Map* map = nullptr;
                uint32 group = 0, tick = 0;
                struct Actor { ObjectGuid guid; Source source; unsigned castMs; };
                std::vector<Actor> actors;
                std::map<ObjectGuid, waves::ClearRoster> packs;
            };
            static thread_local Cache cache;
            Map* map = member->GetMap();
            Group* group = member->GetGroup();
            uint32 const tick = map->GetCurrentMSTime();
            if (cache.map != map || cache.group != group->GetId() || cache.tick != tick)
            {
                cache.map = map;
                cache.group = group->GetId();
                cache.tick = tick;
                cache.actors.clear();
                cache.packs.clear();
                Player* slow = member->GetMapId() == 534 ? hyjal::SlowMage(member) : PackSlowMage(member);
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* p = ref->getSource();
                    if (!p || p == slow || !p->IsInWorld() || !p->IsAlive() || !p->IsInMap(member)
                        || p->IsGameMaster() || p->IsBeingTeleported() || p->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                        || PlayerbotAI::IsTank(p) || PlayerbotAI::IsHeal(p)) continue;
                    PlayerbotAI* ai = p->GetPlayerbotAI();
                    if (!p->isRealPlayer() && (!ai || !ai->HasStrategy("aoe", BotState::BOT_STATE_COMBAT))) continue;
                    Source spec = Source::Unused;
                    auto const hasSpec = [&](char const* strategy, int tab)
                    {
                        return ai ? ai->HasStrategy(strategy, BotState::BOT_STATE_COMBAT)
                                  : AiFactory::GetPlayerSpecTab(p) == tab;
                    };
                    switch (p->getClass())
                    {
                        case CLASS_WARLOCK:
                            if (p->HasSpell(27243)) spec = Source::Seed; // Seed is shared by all three specs.
                            break;
                        case CLASS_MAGE:
                            if (p->HasSpell(27086) || p->HasSpell(10216) || p->HasSpell(27082))
                            {
                                if (hasSpec("arcane", 0))
                                    spec = Source::Arcane;
                                else if (hasSpec("fire", 1))
                                    spec = Source::Fire;
                            }
                            break;
                        case CLASS_HUNTER:
                            if (p->HasSpell(27021)
                                && hasSpec("beast mastery", 0))
                                spec = Source::BeastMastery;
                            break;
                        case CLASS_WARRIOR:
                            if ((p->HasSpell(1680) || p->HasSpell(25231))
                                && hasSpec("fury", 1))
                                spec = Source::Fury;
                            break;
                    }
                    if (spec == Source::Unused) continue;
                    unsigned castMs = 0;
                    if (spec == Source::Seed)
                    {
                        auto const* info = sSpellTemplate.LookupEntry<SpellEntry>(27243);
                        if (!info) continue;
                        Spell probe(p, info, false);
                        castMs = GetSpellCastTime(info, p, &probe, false);
                    }
                    cache.actors.push_back({p->GetObjectGuid(), spec, castMs});
                }
            }
            auto const entry = cache.packs.try_emplace(enemy->GetObjectGuid());
            auto& roster = entry.first->second;
            if (!entry.second) return roster;
            for (auto const& actor : cache.actors)
            {
                Player* p = map->GetPlayer(actor.guid);
                if (!p || !p->IsAlive() || !p->IsWithinDistInMap(enemy, 35.f)) continue;
                switch (actor.source)
                {
                    case Source::Seed:
                        if (!enemy->IsImmuneToDamage(SPELL_SCHOOL_MASK_SHADOW))
                            roster.AddSeed(actor.castMs, enemy->GetSpellAuraHolder(27243, actor.guid) != nullptr);
                        break;
                    case Source::Fire:
                        if (!enemy->IsImmuneToDamage(SPELL_SCHOOL_MASK_FIRE)) ++roster.fire;
                        break;
                    case Source::Arcane:
                        if (!enemy->IsImmuneToDamage(SPELL_SCHOOL_MASK_ARCANE)) ++roster.arcane;
                        break;
                    case Source::BeastMastery:
                        if (!enemy->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL) && !p->CanReachWithMeleeAttack(enemy))
                            ++roster.beast;
                        break;
                    case Source::Fury:
                        if (!enemy->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL) && p->IsWithinDistInMap(enemy, 8.f))
                            ++roster.fury;
                        break;
                    default: break;
                }
            }
            return roster;
        }

        bool ReadyToClear(Player* bot, Unit* enemy)
        {
            if (!bot->GetGroup() || !bot->GetPlayerbotAI() || !bot->IsInWorld() || !enemy->IsInWorld()
                || !enemy->IsInMap(bot) || !enemy->IsAlive() || !enemy->IsInCombat()
                || enemy->GetCombatManager().IsInEvadeMode() || PlayerbotAI::IsTank(bot)
                || !enemy->GetHealth() || enemy->GetHealth() >= enemy->GetMaxHealth()
                || targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(enemy))) return false;
            Unit* victim = enemy->GetVictim();
            if (!victim || !victim->IsPlayer()) return false;
            Player* tank = static_cast<Player*>(victim);
            if (tank->GetGroup() != bot->GetGroup() || !PlayerbotAI::IsTank(tank)
                || !AttackAction::CollectorHasLead(tank, enemy)) return false;

            // Unit::UpdateSpeed applies the strongest slow multiplicatively.
            // Never credit the next Blizzard until its aura is actually present.
            float const speed = enemy->GetSpeed(MOVE_RUN);
            int32 const slow = enemy->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED);
            if (slow <= -100) return false;
            float const gap = enemy->GetDistance(bot, false, DIST_CALC_COMBAT_REACH_WITH_MELEE);
            unsigned const ticks = waves::ChaseTicks(gap, speed, speed * 100.f / (100 + slow), SlowLeft(enemy, slow));
            if (!ticks) return false;
            auto const window = DamageRoster(bot, enemy).Window(ticks);
            unsigned const hp = enemy->GetHealth();
            return window.Covers(hp) && AttackAction::HasTankThreatRoom(bot, enemy, window.RequiredLead(hp));
        }
    }

    void waves::ObservePickup(Pickups& history, Unit* add, Player* collector)
    {
        auto const guid = add->GetObjectGuid();
        auto it = history.find(guid);
        if (it == history.end())
        {
            if (!AttackAction::CollectorHasLead(collector, add)) return;
            it = history.emplace(guid, CollectedAdd{collector->GetGUIDLow()}).first;
        }
        CollectedAdd& pickup = it->second;
        if (pickup.clear) return;
        // Only a verified threat switch is sticky. Recompute the HP window per caster.
        Unit* victim = add->GetVictim();
        if (!victim || !victim->IsPlayer() || !victim->IsAlive()
            || add->HasAuraType(SPELL_AURA_MOD_TAUNT) || add->hasUnitState(UNIT_STAT_ROOT)) return;
        Player* player = static_cast<Player*>(victim);
        if (PlayerbotAI::IsTank(player))
        {
            if (player == collector && AttackAction::CollectorHasLead(collector, add))
                pickup.tank = player->GetGUIDLow();
            return;
        }
        // A random initial victim, forced fixate or a rooted melee retarget
        // is not evidence that a damage dealer took the collector's lead.
        auto& threat = add->getThreatManager();
        auto* current = threat.getCurrentVictim();
        Player* tank = add->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, pickup.tank));
        if (tank && tank->GetGroup() && player->GetGroup() == tank->GetGroup()
            && current && current->getTarget() == player && current->GetTauntState() == STATE_NONE
            && threat.getThreat(player) > threat.getThreat(tank)) pickup.clear = true;
    }

    bool waves::Collected(Player* bot, Unit* target)
    {
        auto const decision = PackThreat(bot, target);
        return decision.control && !decision.Holds();
    }

    ThreatDecision waves::PackThreat(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetTypeId() != TYPEID_UNIT) return {};
        if (PossibleAttackTargetsValue::IgnoresThreat(target)) return {ThreatAction::Allow, false};
        // Explicit wave targets only. Leave the boss, priests, patrols and
        // other encounters on their normal threat paths.
        if (hyjal::Invader(bot, target) || solarian::ClearAgent(bot, target)
            || (hydross::PriorityAdd(bot, target) && hydross::AllowsTarget(bot, target)))
            return ReadyToClear(bot, target) ? ThreatDecision{ThreatAction::Allow, false} : ThreatDecision{};
        bool const fish = target->GetEntry() == morogrim::Lurker && bot->GetMapId() == morogrim::Map;
        bool const bird = IsHatchling(target) && bot->GetMapId() == 568;
        if ((!fish && !bird) || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || !target->IsInCombat() || target->GetCombatManager().IsInEvadeMode()
            || PlayerbotAI::IsTank(bot) || combatcontrol::IsImmuneToTaunt(target)) return {};
        if (bird && (!Active(bot) || !static_cast<Creature*>(target)->IsTemporarySummon())) return {};
        auto decision = fish ? morogrim::PackThreat(bot, target) : janalai::PackThreat(bot, target);
        if (decision.control && !decision.Applies() && ReadyToClear(bot, target))
            decision.action = ThreatAction::Allow;
        return decision;
    }

    bool InPackExplosionRange(Player* bot, Unit* target)
    {
        return target->GetEntry() == morogrim::Lurker && bot->IsWithinDistInMap(target, 10.f);
    }

    bool InterruptShielded(Unit const* target)
    {
        return target && ((target->GetMapId() == 565 && target->GetEntry() == 18836 && target->HasAura(33147))
            || the_eye_kaelthas::Barrier(target));
    }

    bool GravityFlight(Player const* bot)
    {
        return kaelthas::GravityFlight(bot) || the_eye_kaelthas::GravityFlight(bot);
    }

    bool MovingForCast(Player const* bot)
    {
        if (the_eye_kaelthas::GravityFlight(bot))
            return bot->IsMovingIgnoreFlying() || !bot->movespline->Finalized();
        return kaelthas::MovingForCast(bot);
    }
    bool TickFlight(PlayerbotAI* ai, FlightState& state, bool& moving)
    {
        if (the_eye_kaelthas::GravityFlight(ai->GetBot()))
            return the_eye_kaelthas::TickGravity(ai, state, moving);
        return kaelthas::TickGravity(ai, state, moving);
    }

    Creature* DedicatedTankAdd(Player* bot) { return kaelthas::TankPhoenix(bot); }
    bool RequiresDirectPickup(Unit const* enemy) { return kaelthas::PhoenixBoss(enemy) != nullptr; }
    bool IsDedicatedAdd(Unit const* enemy) { return kaelthas::IsPhoenix(enemy); }
    bool ReservedAdd(Player* bot, Unit const* target) { return !kaelthas::MayFocusPhoenix(bot, target); }
    bool AllowsFocus(Player* bot, Unit const* target) { return kaelthas::AllowsTarget(bot, target); }
    bool AllowsDamageCast(Player* bot, Unit const* target)
    {
        return AllowsFocus(bot, target) && !ReservedAdd(bot, target);
    }

    VolleyWindow VolleyFor(Player* bot, std::vector<partycontrol::ControlTask>* controls)
    {
        auto plan = malacrass::Current(bot);
        if (controls) controls->swap(plan.controls);
        return {plan.active, plan.bolts, plan.nextBolts, plan.boltsEnd};
    }

    bool PullPreparationReady(Player* bot, Unit* target)
    {
        return target->GetMapId() != malacrass::MapId || target->GetEntry() != malacrass::Boss
            || malacrass::PreparationReady(bot);
    }

    unsigned ControlRenewal(Player* bot, partycontrol::ControlTask const& task, unsigned castMs)
    {
        return malacrass::RenewBefore(bot, task, castMs);
    }

    bool HasUncontrolledAttacker(Player* bot)
    {
        Unit* boss = malacrass::ActiveBoss(bot);
        auto active = [&](Player* member)
        {
            for (Unit* enemy : member->getAttackers())
                if (enemy && enemy != boss && enemy->IsAlive() && enemy->IsInMap(bot)
                    && enemy->GetVictim() && !enemy->IsCrowdControlled()
                    && !enemy->hasUnitState(UNIT_STAT_ISOLATED)
                    && !enemy->HasBreakableByDamageCrowdControlAura()) return true;
            return false;
        };
        if (active(bot)) return true;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (member != bot && member->IsAlive() && member->IsInWorld()
                        && member->IsInMap(bot) && active(member)) return true;
        return false;
    }

    bool RankedTankCeiling(Unit* target, Player* bot)
    {
        if (!target || target->GetTypeId() != TYPEID_UNIT) return false;
        if (target->GetMapId() == 550 && void_reaver::IsReaver(target)) return true;
        if (target->GetMapId()==565 && target->GetEntry()==19044)
            return bot && target->CanReachWithMeleeAttack(bot);
        if (!curator::IsBoss(target))
            return creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry()).tankRank > 1;

        // Hateful Bolt targets the runner-up on Curator's threat list.
        Group* group = bot ? bot->GetGroup() : nullptr;
        if (!group) return false;
        unsigned tankCount = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsInWorld() && member->IsAlive() && !member->IsBeingTeleported()
                && member->IsInMap(target) && PlayerbotAI::IsTank(member) && ++tankCount == 2)
                return true;
        }
        return false;
    }

    bool MaintainFocusDots(Player* bot, Unit* focus, Unit* other)
    {
        return focus && focus->GetMapId()==vashj::MapId && vashj::MaintainFocusDots(bot,focus,other);
    }

    bool UseVictimThreatCeiling(Player* bot, Unit* target)
    {
        return target && target->GetMapId()==vashj::MapId && vashj::SnowCaster(bot,target);
    }

    bool PreferLightningBolt(Player* bot, Unit* target)
    {
        return target && target->GetMapId()==vashj::MapId && vashj::FreeStriderDamage(bot,target);
    }

    bool BypassesThreatControl(Player* bot, Unit* target)
    {
        if (target && target->GetMapId()==vashj::MapId && vashj::FreeStriderDamage(bot,target)) return true;
        if (waves::ReleasedHatcher(bot, target)) return true;
        if (leotheras::Whirling(target) || leotheras::PersonalTarget(bot,target)) return true;
        if (akilzon::GauntletBurstTarget(bot, target) || nightbane::IgnoresThreat(bot, target)
            || encountertactics::IgnoresThreat(target)) return true;
        return false;
    }

    bool BurnWithoutThreatCap(Player* bot, Unit* target)
    {
        if (target && target->GetMapId() == 550
            && (alar::FreeRangedDamage(bot, target) || solarian::FreeDamage(bot, target))) return true;
        return curator::IsBoss(target) && curator::BurnPhase(bot, target);
    }

    bool WaiveOpeningLead(Player* bot, Unit* target)
    {
        return leotheras::IsBoss(target) && target->GetHealthPercent()<15.f
            && leotheras::Holder(bot,target);
    }

    Unit* ForcedAttackTarget(Player* bot)
    {
        return curator::FocusTarget(bot);
    }

    bool AllowsFacingTarget(Player* bot, Unit* target)
    {
        return kargath::AllowsTarget(bot, target);
    }
}

namespace ai::targetadmission
{
    static bool AllowsMaulgarTarget(Player* bot, Unit* caster, Unit* target)
    {
        return !bot || !target || maulgartarget::Allows(target->GetMapId(), target->GetEntry(),
            bot->GetPlayerbotAI()->IsMelee(bot), caster == bot->GetPet() && bot->getClass() == CLASS_HUNTER);
    }
    bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return delrissa::AssignedControl(bot, caster, spell, target)
            || malacrass::AssignedControl(bot, caster, spell, target)
            || maulgarcontrol::AssignedControl(bot, caster, spell, target)
            || magtheridon::AssignedBanish(bot, caster, target, spell)
            || magtheridon::AssignedAbyssalFear(bot, caster, target, spell);
    }

    bool AllowsDirectSpell(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, uint8 mask)
    {
        // Overload is a damage race. Apply before both CheckCast and emission,
        // including recovery probes waiting for the next ordinary GCD.
        if (bot && spell && caster == bot && spell->Id == 45438 && vexallus::OverloadBoss(bot)) return false;
        if (!bot || !spell || caster != bot || PlayerbotAI::IsTank(bot)
            || !vexallus::EnergyThreatIrrelevant(target) || IsAutoRepeatRangedSpell(spell)) return true;
        if (GetSpellCastTime(spell, bot) != 0 || IsChanneledSpell(spell)) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if ((mask & (1 << i)) && !spell->EffectApplyAuraName[i]
                && IsSpellEffectDamage(*spell, SpellEffectIndex(i))) return true;
        return false;
    }

    bool AllowsEncounterAttack(Player* bot, Unit* caster, Unit* target)
    {
        if (!leotheras::AllowsTarget(bot, caster, target)) return false;
        if (vashj::HoldBoss(bot,target) || !karathress::AllowsDamage(bot,target)) return false;
        if (zuljin::HoldForThreatReset(bot, target)) return false;
        if (!hydross::AllowsAttack(bot, target)) return false;
        if (!AllowsMaulgarTarget(bot, caster, target)) return false;
        if(bot && !maulgaropening::AllowsAttack(bot,caster,target))return false;
        return true;
    }

    bool AllowsIdleAttack(Player* bot, Unit* target)
    {
        return kaelthas::MayFocusPhoenix(bot, target)
            && !wizardofoz::ReservedLion(bot, target) && operalovers::AllowsDamage(bot, target)
            && delrissa::AllowsDamage(bot, target) && malacrass::AllowsDamage(bot, target);
    }

    bool AssignedFear(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return wizardofoz::AssignedFear(bot, caster, spell, target);
    }

    // A targeted cast is not a reservation. Count only direct, earlier
    // impacts from live casts and launched missiles, never a selected victim.
    static uint32 PendingDirectHit(Player* member, Unit* target, Spell* cast, uint32 deadline)
    {
        if (!cast || cast->getState()!=SPELL_STATE_CASTING || cast->GetCaster()!=member
            || cast->m_targets.getUnitTargetGuid()!=target->GetObjectGuid()) return 0;
        SpellEntry const* info=cast->m_spellInfo;
        if (!info || info->Effect[0]!=SPELL_EFFECT_SCHOOL_DAMAGE || IsChanneledSpell(info)
            || !cast->GetCastedTime() || cast->GetCastedTime()>=deadline) return 0;
        float const speed=cast->GetSpellSpeed();
        float const distance=std::sqrt(member->GetDistance(target->GetPositionX(),target->GetPositionY(),
            target->GetPositionZ(),DIST_CALC_NONE));
        if (speed>0.f && cast->GetCastedTime()+1000.f*std::max(5.f,distance)/speed>=deadline) return 0;
        if (!member->IsWithinLOSInMap(target)) return 0;

        // Lower end of the noncritical direct roll. No crit, ticks, procs,
        // daze bonus, RNG or charge consumption in this admission probe.
        SpellSchoolMask const school=GetSpellSchoolMask(info);
        if (target->IsImmuneToDamage(school) || target->IsImmuneToSpell(info,false,EFFECT_MASK_ALL,member)) return 0;
        int32 const base=member->CalculateSpellEffectValue(target,info,EFFECT_INDEX_0,nullptr,true,false)
            -std::max(0,int(info->EffectDieSides[0])-int(info->EffectBaseDice[0]));
        uint32 amount=uint32(std::max(0,base));
        if (info->DmgClass==SPELL_DAMAGE_CLASS_RANGED)
        {
            if (info->Id!=34120 || !member->GetAttackTime(RANGED_ATTACK)) return 0;
            amount+=uint32(member->GetBaseWeaponDamage(RANGED_ATTACK,MINDAMAGE)*2800.f/member->GetAttackTime(RANGED_ATTACK));
            amount=member->MeleeDamageBonusDone(target,amount,RANGED_ATTACK,school,info,EFFECT_INDEX_0,SPELL_DIRECT_DAMAGE,1,true,false);
            amount=target->MeleeDamageBonusTaken(member,amount,RANGED_ATTACK,school,info,EFFECT_INDEX_0,SPELL_DIRECT_DAMAGE);
            return uint32(Unit::CalcArmorReducedDamage(member,target,float(amount)));
        }
        if (info->DmgClass!=SPELL_DAMAGE_CLASS_MAGIC) return 0;
        amount=member->SpellDamageBonusDone(target,school,info,EFFECT_INDEX_0,amount,SPELL_DIRECT_DAMAGE,1,false);
        return target->SpellDamageBonusTaken(member,school,info,EFFECT_INDEX_0,amount,SPELL_DIRECT_DAMAGE,1,false);
    }

    static bool ElementalFlay(Unit* target, SpellEntry const* info)
    {
        return IsChanneledSpell(info) && sSpellMgr.GetFirstSpellInChain(info->Id)==15407
            && vashj::IsElemental(target);
    }

    static bool CoveredBeforeCast(Player* bot, Unit* target, SpellEntry const* info)
    {
        Group* group=bot->GetGroup();
        if (!group || !target->IsAlive() || !target->IsInMap(bot)) return false;
        // Compare pending hits with the first damage tick, not channel end.
        uint32 deadline=0;
        if (ElementalFlay(target,info))
            deadline=info->EffectAmplitude[0];
        else if (sSpellMgr.GetFirstSpellInChain(info->Id)==172)
        {
            // An assigned water guard's Corruption lands on the first tick.
            Spell probe(bot,info,false);
            deadline=GetSpellCastTime(info,bot,&probe,false)+info->EffectAmplitude[0];
        }
        else
        {
            if (info->Effect[0]!=SPELL_EFFECT_SCHOOL_DAMAGE || IsChanneledSpell(info)
                || IsAutoRepeatRangedSpell(info) || AttackAction::IsDamageArea(info)) return false;
            // Native hunter cast time includes a 500 ms ranged animation even on
            // instant shots. Do not suppress an instant or interrupt a started cast.
            auto const* times=sSpellCastTimesStore.LookupEntry(info->CastingTimeIndex);
            if (!times || times->CastTime<=0 || bot->GetCurrentSpell(CURRENT_GENERIC_SPELL)) return false;
            Spell probe(bot,info,false);
            deadline=GetSpellCastTime(info,bot,&probe,false);
        }
        if (!deadline) return false;
        uint64 pending=0;
        for (GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
        {
            Player* p=ref->getSource();
            if (!p || p==bot || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                || !p->IsVisibleForOrDetect(bot,bot->GetCamera().GetBody(),true)) continue;
            pending+=PendingDirectHit(p,target,p->GetCurrentSpell(CURRENT_GENERIC_SPELL),deadline);
            if (pending>=target->GetHealth()) return true;
            uint64 const now=p->m_events.CalculateTime(0);
            for (auto const& queued:p->m_events.GetEvents())
            {
                auto* event=dynamic_cast<SpellEvent*>(queued.second);
                Spell* cast=event ? event->GetSpell() : nullptr;
                if (!cast || cast->getState()!=SPELL_STATE_TRAVELING || cast->GetCaster()!=p
                    || cast->m_targets.getUnitTargetGuid()!=target->GetObjectGuid()) continue;
                for (auto const& hit:cast->GetTargetList())
                {
                    if (hit.targetGUID!=target->GetObjectGuid() || hit.processed || !hit.damage
                        || hit.missCondition!=SPELL_MISS_NONE || !hit.effectHitMask) continue;
                    uint64 const start=cast->GetDelayStart() ? cast->GetDelayStart() : now;
                    if (start+hit.timeDelay<=now || start+hit.timeDelay>=now+deadline) continue;
                    // Use the pre-crit launch amount, discounted for armor.
                    pending+=(GetSpellSchoolMask(cast->m_spellInfo)&SPELL_SCHOOL_MASK_NORMAL)
                        ? uint32(Unit::CalcArmorReducedDamage(p,target,float(hit.damage))) : hit.damage;
                    if (pending>=target->GetHealth()) return true;
                    break;
                }
            }
        }
        return false;
    }

    bool EncounterSpell::AllowsStart() const
    {
        // Apply to the chosen target only. A mixed direct + periodic spell
        // still spends a cast on a DoT. Leave unrelated area hits alone.
        if (direct && caster == bot && target->GetTypeId() == TYPEID_UNIT
            && SpellHasPeriodicDamage(spell) && encountercombat::QuickKillAdd(target)
            && !PlayerbotAI::IsTank(bot) && !ElementalFlay(target,spell)
            && !(sSpellMgr.GetFirstSpellInChain(spell->Id)==172 && vashj::GuardCorruption(bot,target))) return false;
        if (direct && caster==bot && target->GetTypeId()==TYPEID_UNIT && vashj::IsElemental(target)
            && (AttackAction::IsDamageArea(spell)
                || ((mask & (1u<<EFFECT_INDEX_0)) && CoveredBeforeCast(bot,target,spell)))) return false;
        // A DoT applied before the stand-down can still own the first hit
        // after a shape change. Channels stop with the caster and have no tail.
        if (direct && caster == bot && target->GetEntry() == zuljin::Boss
            && !PlayerbotAI::IsTank(bot) && !IsChanneledSpell(spell) && SpellHasPeriodicDamage(spell)
            && zuljin::ReserveDirectDamage(target, uint32(std::max<int32>(0, GetSpellDuration(spell)))
                + GetSpellCastTime(spell, bot))) return false;
        if (caster==bot && target->IsPlayer() && (spell->Id==1022 || spell->Id==5599 || spell->Id==10278)
            && !paladinaura::AllowsProtection(static_cast<Player*>(target))) return false;
        bool const preload=caster==bot && bot->getClass()==CLASS_WARLOCK && leotheras::IsBoss(target)
            && leotheras::PreloadDot(bot,target,sSpellMgr.GetFirstSpellInChain(spell->Id));
        if (!preload && !leotheras::AllowsTarget(bot, caster, target)) return false;
        if (!hydross::AllowsSpell(bot, caster, target, spell, mask)) return false;
        if (caster == bot)
        {
            // Life Tap and Shadow Word: Death spend health through spell effects.
            bool healthCost = spell->powerType == POWER_HEALTH && (spell->manaCost || spell->manaCostPerlevel || spell->ManaCostPercentage);
            if (spell->SpellFamilyName == SPELLFAMILY_WARLOCK || spell->SpellFamilyName == SPELLFAMILY_PRIEST)
            {
                uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
                uint32 const base = first ? first : spell->Id;
                healthCost |= base == 1454 || base == 32379;
            }
            if (healthCost && !healing::RaidHealth(bot).AllowsHealthCost(bot->GetHealthPercent())) return false;
        }
        if (!preload && leotheras::IsBoss(target) && !PlayerbotAI::IsTank(bot)
            && SpellHasPeriodicDamage(spell) && leotheras::ReserveDirectDamage(target,
                uint32(std::max<int32>(0,GetSpellDuration(spell)))+GetSpellCastTime(spell,nullptr))) return false;
        if (caster == bot && !nightbane::AllowsSpell(bot, spell)) return false;
        // Before opener shortcuts and for native secondary targets as well.
        if (!AllowsMaulgarTarget(bot, caster, target)) return false;
        return true;
    }

    std::optional<bool> EncounterSpell::Opening() const
    {
        if(target->IsPlayer() && maulgaropening::Salvation(spell)
            && encountergroup::PlannedTank(bot,static_cast<Player*>(target)))return false;
        if(!maulgaropening::AllowsSpell(bot,caster,spell,target))return false;
        if(maulgaropening::Reserved(bot,caster,spell,target))return true;
        return std::nullopt;
    }

    bool EncounterSpell::AllowsAssignedDispel() const
    {
        // Krosh's shield must reach his designated mage; removing it with
        // Purge, Dispel Magic or another mage's Spellsteal leaves the tank bare.
        if (target->GetMapId() == 565 && target->GetEntry() == 18832
            && target->HasAura(33054) && encountergroup::HasAssignedOwner(bot, target))
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (mask & (1 << i))
                {
                    if (spell->Effect[i] == SPELL_EFFECT_DISPEL) return false;
                    if (spell->Effect[i] == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF
                        && (caster != bot || bot->getClass() != CLASS_MAGE
                            || encountergroup::Owner(bot, target) != bot)) return false;
                }
        return true;
    }

    bool EncounterSpell::AllowsDirectEffects() const
    {
        // A native Pure Energy has only a few hit points. Keep its collector on
        // instant direct hits or ranged weapon fire even when the quick action
        // is on cooldown; ordinary rotations must not spend this GCD on a curse
        // or start another cast-time spell. Ordinary-mode tank collateral remains admitted.
        if (direct && !AllowsDirectSpell(bot, caster, spell, target, mask)) return false;
        if (spell->Id == 31789 && bot->IsFriend(target))
            if (Creature* boss = nalorakk::ActiveBoss(bot); boss && boss->GetVictim() == target
                && nalorakk::DeferPickup(bot, boss)) return false;
        if (direct && bot->IsFriend(target) && !vexallus::AllowsHealing(bot, target)) return false;
        return true;
    }

    bool EncounterSpell::AllowsHostileEffect(bool damage, bool taunt) const
    {
        if ((taunt || (damage && direct)) && bot && bot->GetMapId() == 550
            && !alar::AllowsTarget(bot, target)
            && !(caster && caster == bot->GetPet() && target && target == alar::PetEmber(bot))) return false;
        // Assignment governs intentional attacks and taunts. Native tank splash
        // may clip another assigned guard, and redirected shots feed the pickup tank.
        if (direct && (damage || taunt) && vashj::HoldBoss(bot,target)) return false;
        // Hostile utility such as Scorpid Sting can also claim the first threat.
        if (direct && zuljin::HoldForThreatReset(bot, target)) return false;
        if (taunt && bot->GetMapId()==565 && encountergroup::Active(bot)
            && encountergroup::HasAssignedOwner(bot,target) && !encountergroup::IsOwner(bot,target)) return false;
        if (taunt && (karathress::CanAssist(bot,target) || leotheras::AssistBoss(bot,target))) return false;
        if ((taunt || (damage && (direct || !PlayerbotAI::IsTank(bot))))
            && !karathress::AllowsDamage(bot,target)
            && !(caster == bot && misdirection::RedirectedShot(bot,target,spell))) return false;
        if ((damage || taunt) && !hydross::AllowsTarget(bot, target)
            && (direct || taunt || caster != bot || !hydross::AllowsTankSplash(bot, target, spell)))
            return false;
        return true;
    }

    bool EncounterSpell::AllowsPickup(bool damage, bool taunt) const
    {
        // Per-effect targets include collateral hits. The dagger dispel is not damage.
        if (damage && target && target->IsPlayer() && target->GetMapId() == 550
            && !the_eye_kaelthas::AllowsLateDamage(bot, target)) return false;
        // Clear native phoenixes and eggs before pushing the gravity phase.
        // This also applies to tank/pet damage and collateral on the boss.
        if (damage && (!kaelthas::AllowsTarget(bot, target) || !nightbane::AllowsTarget(bot, target))) return false;
        // Early phoenixes may take collateral while DPS keeps its boss target.
        if (direct && damage && !kaelthas::MayFocusPhoenix(bot, target)) return false;
        if (nalorakk::DeferPickup(bot, target))
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if ((mask & (1 << i)) && (taunt || spell->Effect[i] == SPELL_EFFECT_CHARGE)) return false;
        return true;
    }

    bool EncounterSpell::AllowsRole(bool damage, bool taunt, bool assignedControl) const
    {
        bool const reserved = !assignedControl && delrissa::Reserved(bot, target);
        bool const shortControl = reserved && (caster == bot || frostrescue::GroupRoot(bot, spell))
            && !taunt && !IsChanneledSpell(spell)
            && !SpellHasPeriodicDamage(spell)
            && (IsEmergencyFear(spell) || (!partycontrol::IsLongControl(spell)
                && (partycontrol::Effects(spell, mask) != partycontrol::None
                    || sSpellMgr.GetFirstSpellInChain(spell->Id) == 5116))) // Concussive Shot
            && delrissa::CanCoverControl(bot, target);
        if ((reserved && !shortControl) || (!assignedControl && malacrass::Reserved(bot, target))) return false;
        bool const rescue = damage && (frostrescue::GroupRoot(bot, spell) || delrissa::RescueBlizzard(bot, spell));
        if (rescue && !frostrescue::SafeHit(bot, spell, target)) return false;
        if (damage && ((!rescue && !shortControl && !delrissa::AllowsDamage(bot, target)) || !malacrass::AllowsDamage(bot, target))) return false;
        if (!nalorakk::AllowsDamage(bot, target))
        {
            // Keep rage and mitigation upkeep during the handoff. Ordinary
            // swings stay enabled; other threat skills wait for stable aggro.
            uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
            bool upkeep = first == 6343 || first == 99 || first == 1160;
            if (first == 7386)
                for (auto const& aura : target->GetSpellAuraHolderMap())
                    if (sSpellMgr.GetFirstSpellInChain(aura.first) == 7386
                        && aura.second->GetAuraDuration() > 0 && aura.second->GetAuraDuration() <= 3000)
                    { upkeep = true; break; }
            if (!upkeep) return false;
        }
        if (damage && (direct || !PlayerbotAI::IsTank(bot)
            || (target->GetMapId() == vexallus::MapId && !target->GetMap()->IsRegularDifficulty()))
            && !vexallus::AllowsTarget(target, bot)) return false;
        if (target->GetMapId() == 568 && target->GetEntry() == NPC_AKILZON
            && (akilzon::OpeningHeld(bot, target)
                || (taunt && akilzon::MainTank(bot) && akilzon::MainTank(bot) != bot)))
            return false;
        if (!kargath::AllowsTarget(bot, target)) return false;
        if (!janalai::AllowsTarget(bot, target) && (direct || janalai::IsHatcher(target) || taunt)) return false;
        if (taunt && target->GetEntry() == NPC_JANALAI && janalai::ActiveInstance(bot)
            && janalai::AssignTanks(bot).main != bot) return false;
        return true;
    }

    std::optional<bool> EncounterSpell::PriorityTarget() const
    {
        if (target->GetMapId() == 568 && target->GetEntry() == akilzon::Eagle)
        {
            if (bot->getClass() == CLASS_WARLOCK && spell->Id == akilzon::SeedExplosion) return true;
            if (!PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        }
        return std::nullopt;
    }

    std::optional<bool> EncounterSpell::ReservedTarget(bool damage) const
    {
        if (wizardofoz::ReservedLion(bot, target))
            return wizardofoz::AssignedFear(bot, caster, spell, target);
        if (damage && !operalovers::AllowsDamage(bot, target)) return false;
        return std::nullopt;
    }

    bool EncounterSpell::DamageHeld() const
    {
        return akilzon::GauntletDamageHeld(bot, target);
    }
}
