#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "HealingStrategy.h"
#include "EncounterCombat.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/PlayerbotAI.h"
#include "encounters/hyjal/hyjal.h"
#include "encounters/nightbane/nightbane.h"
#include "encounters/magtheridon/magtheridon.h"

ai::healing::RaidHealthPolicy ai::healing::RaidHealth(Player* bot)
{
    if (!bot || !bot->IsInCombat()) return {};
    if (bot->GetMapId() == 550 && bot->getClass() == CLASS_WARLOCK
        && the_eye_kaelthas::ReserveFireTankHealth(bot))
        return {0.f, true, 90.f};
    if (bot->GetMapId() == karathress::Map) return karathress::RaidHealth(bot);
    if (magtheridon::PreparingCollapse(bot)) return {85.f, false, 0.f};
    if (encountercombat::PrepareHealing(bot) == encountercombat::PreventiveHealing::Raid)
        return {85.f, false, 0.f};
    return {};
}

namespace
{
    Player* EyeTankPatient(Player* healer)
    {
        if (!healer->GetGroup() || !healer->IsInCombat() || !PlayerbotAI::IsHeal(healer)) return nullptr;
        if (healer->getClass()!=CLASS_PALADIN)
            return ai::the_eye_kaelthas::AdvisorPatient(healer);
        Player* holder = ai::void_reaver::TankPatient(healer);
        if (!holder) holder = ai::the_eye_kaelthas::AdvisorPatient(healer);
        if (!holder) return nullptr;

        // Reserve at most two Holy paladins. Leave other healers on raid triage.
        unsigned earlier = 0;
        for (GroupReference* ref = healer->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* p = ref->getSource();
            if (!p || p->GetGUIDLow() >= healer->GetGUIDLow() || p->getClass() != CLASS_PALADIN
                || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(healer) || p->IsGameMaster()
                || p->IsBeingTeleported() || p->HasCharmer() || !p->GetPlayerbotAI()
                || p->GetPlayerbotAI()->IsRealPlayer() || !PlayerbotAI::IsHeal(p)) continue;
            if (++earlier == 2) return nullptr;
        }
        return holder;
    }
}

bool ai::healing::UseMarkedHealRange(Player* bot, Unit* patient)
{
    // Let the assigned paladins use their learned spell range while their
    // patient is moving. HealInWorkingRange still checks range and line of sight.
    if (bot && bot->GetMapId()==550 && patient && patient->IsPlayer()
        && patient->IsAlive() && patient->GetHealth()<patient->GetMaxHealth()
        && bot->IsInMap(patient) && EyeTankPatient(bot)==patient)
        return the_eye_kaelthas::AdvisorPatient(bot)==patient;
    return morogrim::UseMarkedHealRange(bot,patient);
}

ai::healing::Strategy ai::healing::For(Player* bot)
{
    Player* patient=nullptr;
    bool pressure=false, dedicated=false;
    if (bot && bot->GetMapId()==534 && hyjal::HealDuty(bot,patient,dedicated))
        return {true,patient,dedicated ? patient : nullptr,!dedicated,100.f,true,patient!=nullptr,dedicated};
    if (bot && bot->GetMapId()==550)
    {
        if (Player* holder=solarian::SoakPatient(bot))
            return {true,holder,holder,false,100.f,true,true,true};
        if (Player* holder=EyeTankPatient(bot))
            return {true,holder,holder,false,100.f,true,true,true};
    }
    if (bot && vashj::HealDuty(bot,patient,dedicated))
        return {true,patient,dedicated ? patient : nullptr,!dedicated,100.f,true,patient!=nullptr,dedicated};
    if (bot && (karathress::HealDuty(bot,patient,pressure,dedicated)
        || morogrim::HealDuty(bot,patient,pressure,dedicated)))
        return {true, patient, pressure ? patient : nullptr, !dedicated, 100.f, true, pressure, dedicated && pressure};
    if (magtheridon::OwnsHealing(bot))
    {
        Player* tank = magtheridon::AssignedPatient(bot);
        bool const assigned = magtheridon::IsBossHealer(bot);
        return {true, tank, nullptr, true, 100.f, true, assigned, assigned};
    }
    return nightbane::HealingStrategy(bot);
}

bool ai::healing::Dispatch(Player* bot, Execute const& execute, dpsfsm::TickResult& result)
{
    Strategy const strategy=For(bot);
    if (strategy.fixedDuty)
    {
        result=execute(strategy);
        return true;
    }
    return nightbane::Heal(bot, execute, result);
}

// Use real cast timers, including haste and pushback. Instant rescues never wait.
bool ai::healing::Stagger(Player* bot, Player* tank, unsigned castMs)
{
    if (!bot->GetGroup() || !tank || !castMs) return false;
    for (GroupReference* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
    {
        Player* other=ref->getSource();
        if (!other || other==bot || !other->IsAlive() || !other->IsInMap(bot)) continue;
        Spell* cast=other->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast || cast->m_targets.getUnitTarget()!=tank || !IsSpellHaveEffect(cast->m_spellInfo,SPELL_EFFECT_HEAL)) continue;
        unsigned const left=cast->GetCastedTime();
        if (left && left<castMs+450 && castMs<left+450) return true;
    }
    return false;
}
