
#include "playerbot/playerbot.h"
#include "CurrentCcTargetValue.h"
#include "PossibleAttackTargetsValue.h"

using namespace ai;

class FindCurrentCcTargetStrategy : public FindTargetStrategy
{
public:
    FindCurrentCcTargetStrategy(PlayerbotAI* ai, std::string spell) : FindTargetStrategy(ai)
    {
        this->spell = spell;
    }

public:
    virtual void CheckAttacker(Unit* attacker, ThreatManager* threatManager) override
    {
        if (PossibleAttackTargetsValue::IsControlEligible(attacker, ai->GetBot()) && ai->HasAura(spell, attacker))
            result = attacker;
    }

private:
    std::string spell;
};


ObjectGuid CurrentCcTargetValue::Calculate()
{
    FindCurrentCcTargetStrategy strategy(ai, qualifier);
    Unit* target = FindTarget(&strategy);
    return target ? target->GetObjectGuid() : ObjectGuid();
}
