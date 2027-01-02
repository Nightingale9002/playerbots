#include "playerbot/encounters/kelidan/kelidan.h"
#include "playerbot/HazardModel.h"

namespace ai::kelidan
{
    std::vector<castavoid::Rule> FireNovaRules()
    {
        return { { 33775, 25.0f, false }, { 37371, 25.0f, false } };
    }
}
