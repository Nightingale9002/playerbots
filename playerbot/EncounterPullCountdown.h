#pragma once
#include <cstdint>

class Player;
class Unit;

// 25 人团通用的开怪倒数：按队伍存一个共享时钟，任何遭遇都可复用，
// 不再让每个 boss 各写一份 10 秒倒计时与播报。
// 终点语义由使用者决定（莫加尔把它对齐到第一个技能进战时刻）。
namespace encounterpull
{
    constexpr bool ResourceReady(std::uint32_t current, std::uint32_t maximum)
    {
        return std::uint64_t(current) * 100 >= std::uint64_t(maximum) * 95;
    }
    // [2026-12-24 站长口径] 熊坦法力只用于变身与技能，不按 95% 要求；
    // 角色形态下法力几乎不回，门槛降到 35%，其余职业/形态维持 95%。
    bool MemberManaReady(Player* member);
    bool MemberResourceReady(Player* member);

    // Returns false while the raid is still restoring health or mana.
    bool Begin(Player* scope, std::uint32_t durationMs = 10000);
    void Cancel(Player* scope);
    Unit* ResolveTarget(Player* requester, Unit* selected);
    bool CanOpen(Player* scope, Unit* target);
    bool HoldsOpening(Player* scope, Unit* target);
    bool WaitingForResources(Player* scope);
    void CancelOpening(Player* scope);
    bool Active(Player* scope);
    std::uint32_t EndsAt(Player* scope);
    std::uint32_t Remaining(Player* scope);
    // 每 tick 调用：逐秒播报，延迟跨过的数字依次补齐；起始秒数由 Begin() 播。
    void Tick(Player* scope);
}
