#pragma once
#include "playerbot/strategy/Value.h"
#include "TargetValue.h"
#include <vector>

namespace ai
{
   
    class CcTargetValue : public TargetValue, public Qualified
	{
	public:
        CcTargetValue(PlayerbotAI* ai, std::string name = "cc target") : TargetValue(ai, name), Qualified() {}

    public:
        ObjectGuid Calculate() override;
        // Keep the same ranking for direct star maintenance; remove occupied spell slots.
        static Unit* SelectTarget(PlayerbotAI* ai, std::vector<uint32>& spells, Unit* markedTarget,
            std::vector<Unit*> const* candidates = nullptr);

    private:
        bool HasCurrentControl();
    };
}
