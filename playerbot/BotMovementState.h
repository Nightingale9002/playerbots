#pragma once

#include "Common.h"
#include "G3D/Vector3.h"
#include <vector>

// Controller bookkeeping follows the bot across map worker migration and is
// discarded together with its AI, or on reset/teleport. No process-wide GUID map.
struct BotTrackedMovement
{
    uint32 spline = 0;
    bool hasPath = false;
    uint32 issuedAt = 0;
    uint32 lastDecisionLog = 0;
    uint32 lastDecision = 0;
    uint32 lastIssuedLog = 0;
    float issuedX = 0.0f, issuedY = 0.0f, issuedZ = 0.0f;
    std::vector<G3D::Vector3> path;
};

struct BotMeleeEscapeMovement : BotTrackedMovement
{
    uint32 map = 0, instance = 0;
};
