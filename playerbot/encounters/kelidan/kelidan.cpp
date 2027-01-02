#include "playerbot/encounters/kelidan/kelidan.h"
#include "playerbot/HazardModel.h"

namespace ai::kelidan
{
    std::vector<castavoid::Rule> FireNovaRules()
    {
        return castavoid::ConfiguredCasts(MapId);
    }
}
