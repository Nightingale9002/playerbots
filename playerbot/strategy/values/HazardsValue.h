#pragma once
#include "playerbot/strategy/Value.h"
#include "playerbot/WorldPosition.h"
#include "playerbot/HazardModel.h"

namespace ai
{
    class Hazard
    {
    public:
        Hazard();
        Hazard(const WorldPosition& position, uint64 expiration, float radius, bool bodyIncluded = false);
        Hazard(const ObjectGuid& guid, uint64 expiration, float radius, uint32 requiredAura = 0);
        Hazard(const WorldPosition& position, uint64 expiration, float radius, const ObjectGuid& guid, uint32 instanceId, uint32 spell);
        bool operator==(const Hazard& other) const;
        bool operator<(const Hazard& other) const;

        bool GetPosition(PlayerbotAI* ai, WorldPosition& outPosition);
        float GetRadius() const { return radius; }
        float GetCenterRadius(Player* bot) const;

        bool IsValid(PlayerbotAI* ai) const;
        bool IsExpired() const;

        uint32 GetNavmeshArea() const { return hazardNavmeshArea; }
        uint32 GetPreviousNavmeshArea() const { return previousNavmeshArea; }

        // [统一危险模型 2026-11-20] 注册时打上 kind 标签，`hazards` 值据此产出
        //   hazard::Hazard（同一个危险源，只是补上"它属于哪条来源"）。
        hazard::HazardKind GetKind() const { return kind; }
        uint32 GetSpell() const { return spell; }
        ObjectGuid GetGuid() const { return guid; }
        void SetKind(hazard::HazardKind value) { kind = value; }
        void SetSpell(uint32 value) { spell = value; }
        hazard::Warning const& GetWarning() const { return warning; }
        void SetWarning(hazard::Warning const& value) { warning = value; }
        // [2026-12-04 危险源表] 0 = 全部角色都要躲；置位 = 只对这些角色生效
        //   （位定义见 hazard::DodgeBits）。来源：ai_playerbot_boss_hazard (ground).dodge_roles。
        uint8 GetDodgeRoles() const { return dodgeRoles; }
        void SetDodgeRoles(uint8 value) { dodgeRoles = value; }

    private:
        const WorldObject* GetObject(PlayerbotAI* ai) const;

    private:
        WorldPosition position;
        time_t expirationTime;
        ObjectGuid guid;
        float radius;
        bool bodyIncluded = false;
        uint32 requiredAura = 0;
        uint32 instanceId = 0;
        hazard::HazardKind kind = hazard::HazardKind::GroundAoe;
        uint32 spell = 0;
        uint8 dodgeRoles = 0;
        hazard::Warning warning;

        uint32 hazardNavmeshArea;
        uint32 previousNavmeshArea;
    };

    // Hazard position and effective bot-centre radius; body is included once,
    // movement policy adds its exit margin separately.
    // [统一危险模型 2026-11-20] 用结构体取代 std::pair：额外带一份统一模型的 Hazard，
    //   成员名保持 first/second，既有消费者（DungeonActions / TravelNode / PullbackSafety /
    //   SimMechanicProbe）不用改。info.radius 恒等于 second。
    struct HazardPosition
    {
        WorldPosition first;
        float second = 0.0f;
        hazard::Hazard info;
    };

    // DO NOT USE. Value to store hazards which the bot must avoid when moving around
    class StoredHazardsValue : public ManualSetValue<std::list<Hazard>>
	{
	public:
        StoredHazardsValue(PlayerbotAI* ai, std::string name = "stored hazards") : ManualSetValue<std::list<Hazard>>(ai, {}, name) {}

    private:
        // Keep external reads as snapshots; mutation stays inside the live value.
        friend class AddHazardValue;
        void Add(Hazard hazard);
    };

    // Value to add hazards which the bot must avoid when moving around
    class AddHazardValue : public ManualSetValue<Hazard>
    {
    public:
        AddHazardValue(PlayerbotAI* ai, std::string name = "add hazard") : ManualSetValue<Hazard>(ai, Hazard(), name) {}

    private:
        void Set(Hazard hazard) override;
    };

    // Value to get hazards position and radius which the bot must avoid when moving around
    class HazardsValue : public CalculatedValue<std::list<HazardPosition>>
    {
    public:
        HazardsValue(PlayerbotAI* ai, std::string name = "hazards") : CalculatedValue<std::list<HazardPosition>>(ai, name, 1) {}
        std::list<HazardPosition> Get() override;

    private:
        std::list<HazardPosition> Calculate() override;
    };
}

// The single stored-hazard snapshot used by SafeFromHazards(), the encounter
// escape entry and the audit probe.  Do not rebuild a second RouteHazards list
// for the "am I unsafe" decision.
namespace hazard
{
    std::vector<Hazard> CurrentHazards(Player* bot);
}
