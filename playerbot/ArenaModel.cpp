#include "ArenaModel.h"
#include "../../../../dep/json/json.hpp"
#include <openssl/sha.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace ai::arena_model
{
    namespace
    {
        using Json = nlohmann::json;

        void Require(bool condition)
        {
            if (!condition)
                throw std::invalid_argument("invalid Nagrand policy");
        }

        std::string Digest(std::string const& text)
        {
            unsigned char bytes[SHA256_DIGEST_LENGTH];
            if (!SHA256(reinterpret_cast<unsigned char const*>(text.data()), text.size(), bytes))
                throw std::runtime_error("SHA256 failed");
            static constexpr char hex[] = "0123456789abcdef";
            std::string str;
            for (auto b : bytes)
            {
                str += hex[b >> 4];
                str += hex[b & 15];
            }
            return str;
        }

        std::uint32_t PositiveId(Json const& value)
        {
            Require(value.is_number_unsigned() && value > 0 && value <= UINT32_MAX);
            return value.get<std::uint32_t>();
        }
    }

    Snapshot Decode(std::string const& document)
    {
        if (document == "off\n")
            return nullptr;
        Require(document.size() <= 8 * 1024 * 1024);
        auto envelope = Json::parse(document);
        auto payload = envelope.at("payload").get<std::string>();
        auto digest = Digest(payload);
        Require(envelope.at("sha256") == digest);
        auto root = Json::parse(payload);
        auto const& meta = root.at("manifest");
        bool const legacy = meta.at("format") == "nagrand-candidate-1";
        bool const joint = meta.at("format") == "arena-candidate-3";
        Require(legacy || joint || meta.at("format") == "nagrand-candidate-2");
        auto roles = Json::array({"frost_mage", "subtlety_rogue"});
        if (!legacy)
            for (auto role : {"arms_warrior", "discipline_priest", "restoration_druid", "sl_sl_warlock"})
                roles.push_back(role);
        if (joint)
            for (auto role : {"holy_paladin", "retribution_paladin", "restoration_shaman",
                              "enhancement_shaman", "marksmanship_hunter", "shadow_priest"})
                roles.push_back(role);
        Require(meta.at("features") == 32 && meta.at("roles") == roles &&
                meta.at("action_ms") == (joint ? 200 : 500) && meta.at("movement_ms") == (joint ? 200 : 1000) &&
                meta.at("map_id") == 559 && meta.at("bracket") == "2v2" &&
                meta.at("scope") == 0 && meta.at("limit_ms") == (joint ? 900000 : 300000));
        Require(root.at("mode") == "shadow" || root.at("mode") == "active");
        auto model = std::make_shared<Policy>();
        model->epoch = PositiveId(meta.at("epoch"));
        model->digest = digest;
        model->shadow = root.at("mode") == "shadow";
        auto const& bots = root.at("bots");
        Require(bots.is_array() && !bots.empty() && bots.size() <= 1024);
        for (auto const& guid : bots)
            Require(model->bots.insert(PositiveId(guid)).second);

        auto load = [](Floor& layout, Json const& source)
        {
            auto const& center = source.at("center");
            Require(center.is_array() && center.size() == 3);
            for (unsigned i = 0; i < 3; ++i)
            {
                layout.center[i] = center.at(i).get<float>();
                Require(std::abs(layout.center[i]) < 20000.f);
            }
            auto const& floor = source.at("terrain");
            Require(floor.is_array() && floor.size() == layout.terrain.size());
            unsigned valid = 0;
            for (unsigned i = 0; i < floor.size(); ++i)
            {
                auto const& height = floor.at(i);
                Require(height.is_number_integer() && height >= -32768 && height <= 32767);
                layout.terrain[i] = height.get<std::int16_t>();
                valid += layout.terrain[i] != -32768;
            }
            Require(valid > 1500 && valid == source.at("walkable"));
        };
        load(*model, root);
        if (joint)
            for (unsigned map : {562u, 572u})
                load(model->extra[map], root.at("extra").at(std::to_string(map)));

        auto raw = root.at("weights").get<std::string>();
        Require(meta.at("weights_sha256") == Digest(raw));
        auto tables = Json::parse(raw);
        Require(tables.is_array() && tables.size() == roles.size() &&
                meta.at("action_counts").is_array() && meta.at("action_counts").size() == roles.size());
        for (unsigned role = 0; role < tables.size(); ++role)
        {
            auto const& table = tables.at(role);
            Require(table.is_object() && table.size() <= 4096 && table.size() == meta.at("action_counts").at(role));
            auto& dest = model->weights[role];
            dest.reserve(table.size());
            for (auto it = table.begin(); it != table.end(); ++it)
            {
                auto const& key = it.key();
                std::uint32_t id = 0;
                auto end = key.data() + key.size();
                auto parsed = std::from_chars(key.data(), end, id);
                Require(parsed.ec == std::errc{} && parsed.ptr == end && std::to_string(id) == key);
                Features w{};
                Require(it->is_array() && it->size() == w.size());
                for (unsigned i = 0; i < w.size(); ++i)
                {
                    w[i] = it->at(i).get<float>();
                    Require(std::isfinite(w[i]));
                }
                dest.emplace(id, w);
            }
            for (unsigned id : {0, 200, 201, 202, 203, 204, 205, 206, 207, 208, 210, 211, 212})
                Require(dest.count(id) == 1);
        }
        return model;
    }

    bool ModelFile::Refresh(std::string const& path)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        auto const length = file.tellg();
        if (length <= 0 || length > 8 * 1024 * 1024)
            throw std::runtime_error("missing or oversized policy");
        std::string bytes(static_cast<std::size_t>(length), '\0');
        file.seekg(0);
        if (!file.read(bytes.data(), length))
            throw std::runtime_error("short policy read");
        if (bytes == previous)
            return false;
        auto candidate = Decode(bytes);
        std::atomic_store(&current, std::move(candidate));
        previous.swap(bytes);
        return true;
    }

    Snapshot ModelFile::Pin() const
    {
        return std::atomic_load(&current);
    }

    std::uint32_t Policy::Choose(Role role, Features const& x, Actions const& options,
                                 std::mt19937& rng, std::vector<float>& scores) const
    {
        if (options.empty())
            return 0;
        auto const& table = weights.at(static_cast<unsigned>(role));
        scores.clear();
        scores.reserve(options.size());
        float sum = 0;
        for (auto id : options)
        {
            float value = 0;
            auto w = table.find(id);
            if (w != table.end())
                for (unsigned j = 0; j < x.size(); ++j)
                    value += x[j] * w->second[j];
            scores.push_back(std::exp(std::max(-8.f, std::min(8.f, value))));
            sum += scores.back();
        }
        float draw = std::generate_canonical<float, 24>(rng) * sum;
        unsigned i = 0;
        while (i + 1 < options.size() && draw >= scores[i])
            draw -= scores[i++];
        return options[i];
    }
}
