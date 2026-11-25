#pragma once
#include "MovementActions.h"
#include "GenericActions.h"

namespace ai
{
   namespace threatwait
   {
       bool Active(PlayerbotAI* ai);
       void Hold(PlayerbotAI* ai, bool reservePosition = true);
   }

   // Keep the legacy action names; threat waits now hold the current position.
   class MoveTowardTankAction : public MovementAction
   {
   public:
       MoveTowardTankAction(PlayerbotAI* ai) : MovementAction(ai, "move toward tank") {}
       virtual bool Execute(Event& event) override;
   };

   class WaitForAttackKeepSafeDistanceAction : public MovementAction
   {
   public:
       WaitForAttackKeepSafeDistanceAction(PlayerbotAI* ai) : MovementAction(ai, "wait for attack keep safe distance") {}
       virtual bool Execute(Event& event) override;

   private:
       bool isUseful() override;
       virtual bool isUsefulWhenStunned() override { return true; }
   };
}
