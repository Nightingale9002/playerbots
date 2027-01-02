#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class PlayerbotAI;

namespace ai::arena_model
{
    using Features = std::array<float, 32>;
    using Actions = std::vector<std::uint32_t>;
    enum class Role : unsigned { FrostMage, SubtletyRogue, ArmsWarrior, DisciplinePriest, RestorationDruid, SoulLinkWarlock,
        HolyPaladin, RetributionPaladin, RestorationShaman, EnhancementShaman, MarksmanshipHunter, ShadowPriest, Count };

    // Immutable after publication. One shared reference per arena, including
    // the rollout mode and eligible GUIDs, for the whole match.
    struct Floor
    {
        static constexpr int Radius = 84;
        static constexpr int Width = Radius * 2 + 1;
        std::array<float, 3> center{};
        std::array<std::int16_t, Width * Width> terrain{};
    };
    struct Policy : Floor
    {
        std::array<std::unordered_map<std::uint32_t, Features>, static_cast<unsigned>(Role::Count)> weights;
        bool Has(Role role) const { return !weights.at(static_cast<unsigned>(role)).empty(); }
        bool ExtendedActions() const { return Has(Role::ArmsWarrior); }
        std::unordered_set<std::uint32_t> bots;
        std::unordered_map<unsigned, Floor> extra;
        bool Joint() const { return Has(Role::ShadowPriest); }
        Floor const* Map(unsigned id) const
        {
            if (id == 559) return this;
            auto it = extra.find(id);
            return it == extra.end() ? nullptr : &it->second;
        }
        std::string digest;
        unsigned epoch = 0;
        bool shadow = true;

        std::uint32_t Choose(Role role, Features const& features, Actions const& allowed,
                             std::mt19937& rng, std::vector<float>& scratch) const;
    };

    using Snapshot = std::shared_ptr<Policy const>;

    // The publisher atomically replaces a single file. Invalid candidates
    // throw before the caller can exchange its current snapshot.
    Snapshot Decode(std::string const& document);

    class ModelFile
    {
    public:
        // Single writer, any number of readers. A rejected document never
        // replaces a working version. Pin() does no I/O.
        bool Refresh(std::string const& path);
        Snapshot Pin() const;

    private:
        std::string previous;
        Snapshot current;
    };

    // True only if the bot's normal decision step was taken over this frame.
    bool Update(PlayerbotAI* ai);
}
