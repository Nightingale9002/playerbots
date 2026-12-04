#pragma once
#include <cstdint>

class Player;

// 25 人团通用的开怪倒数：按队伍存一个共享时钟，任何遭遇都可复用，
// 不再让每个 boss 各写一份 10 秒倒计时与播报。
// 终点语义由使用者决定（莫加尔把它对齐到第一个技能进战时刻）。
namespace encounterpull
{
    void Begin(Player* scope, std::uint32_t durationMs = 10000);
    void Cancel(Player* scope);
    bool Active(Player* scope);
    std::uint32_t EndsAt(Player* scope);
    std::uint32_t Remaining(Player* scope);
    // 每 tick 调用一次：按 5/3/2/1 秒播报；起始剩余秒数由 Begin() 播。
    void Tick(Player* scope);
}
