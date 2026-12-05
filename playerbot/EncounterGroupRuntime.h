#pragma once
#include <map>
#include <cstdint>

class Player;
class Unit;
class PlayerbotAI;

namespace ai::encountergroup
{
    struct Plan;
    // Called once by the native ready-check request, never by each bot's answer.
    void OnReadyCheck(Player* requester, bool nativeScenario = false);
    // The advertised snapshot is the only source of Maulgar duties until the pull ends.
    bool ReadyPlan(Player* scope,Plan& plan,std::map<unsigned,unsigned>* misdirection=nullptr,
        bool* automatic=nullptr,std::uint64_t* generation=nullptr,bool notify=false);
    bool ReadyRole(Player* member,Unit* boss,bool& tank,bool& healer,int& talentTab);
    bool ReadyPullAllowed(Player* scope,Unit* boss);
    bool ReadyForCheck(Player* member);
    void AnnouncePreparationPoint(Player* scope,Player* member,float x,float y,float z);
    // 团队频道逐秒倒数，供团队开怪统一时钟使用。
    void AnnounceCountdown(Player* scope,unsigned seconds);
    // Refresh on the bot update thread. Admission queries below never load SQL.
    void Update(Player* bot);
    bool Active(Player* bot);
    Unit* Focus(Player* bot);
    bool AllowsTarget(Player* bot,Unit* target);
    bool HasAssignedOwner(Player* bot,Unit* target);
    Player* Owner(Player* bot,Unit* target);
    bool IsOwner(Player* bot,Unit* target);
    bool AllowsHealing(Player* bot,Unit* target);
    bool IsAssignedTank(Player* bot,Unit* patient);
    // The two Krosh healers keep their assigned mage at full health.
    Player* FullHealthPatient(Player* bot);
    // Also resolves pre-pull encounter duties; callers need no active combat runtime.
    Player* PlannedOwner(Player* bot, uint32 entry);
    bool PlannedTank(Player* bot, Player* patient);
}
