#pragma once
#include "playerbot/PullbackSafety.h"

#include "WorldPosition.h"
#include "G3D/Vector3.h"
#include <vector>

class Player;

namespace ai
{
    class Engine;

	

	class FleePoint {
	public:
        FleePoint(PlayerbotAI* ai, float x, float y, float z) : ai(ai), sumDistance(0.0f), minDistance(0.0f) {
			this->x = x;
			this->y = y;
			this->z = z;
		}

	public:
		float x;
		float y;
		float z;

        float sumDistance;
        float minDistance;

    private:
        PlayerbotAI* ai;
	};

	class FleeManager
	{
	public:
        FleeManager(Player* bot, float maxAllowedDistance, float followAngle, bool forceMaxDistance = false, WorldPosition startPosition = WorldPosition(), bool respectFleeRules = false) {
			this->bot = bot;
			this->maxAllowedDistance = maxAllowedDistance;
			this->followAngle = followAngle;
            this->forceMaxDistance = forceMaxDistance;
            this->respectFleeRules = respectFleeRules;
			this->startPosition = startPosition ? startPosition : WorldPosition(bot);
		}

	public:
            // Existing automatic-flee callers execute this exact checked path.
            static bool CalculatePursuitPath(PlayerbotAI* ai, Unit* source, std::vector<ai::pullback::Point>& path, bool& complete);
		bool CalculateDestination(float* rx, float* ry, float* rz);
        bool isUseful();

	private:
		void calculatePossibleDestinations(std::list<FleePoint*> &points);
		void calculateDistanceToCreatures(FleePoint *point);
		void cleanup(std::list<FleePoint*> &points);
		FleePoint* selectOptimalDestination(std::list<FleePoint*> &points);
		bool isBetterThan(FleePoint* point, FleePoint* other);
		bool isTooCloseToEdge(float x, float y, float z, float angle);

	private:
		Player* bot;
		float maxAllowedDistance;
		float followAngle;
        bool forceMaxDistance;
        bool respectFleeRules;
		WorldPosition startPosition;
	};

};
