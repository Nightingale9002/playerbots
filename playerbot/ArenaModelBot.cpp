#include "ArenaModel.h"
#include "playerbot/playerbot.h"
#include "ArenaPerception.h"
#include "ArenaRefreshment.h"
#include "playerbot/BotMovement.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "BattleGround/BattleGround.h"
#include "Config/Config.h"
#include "Entities/Item.h"
#include "Entities/Pet.h"
#include "Maps/MapManager.h"
#include "Server/WorldSession.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace ai::arena_model
{
namespace
{
    struct Choice { uint32 spell; uint8 aim; };

    struct Actor
    {
        std::vector<Choice> catalog;
        std::array<LastSeen,2> memory{};
        Actions menu;
        std::vector<float> scratch;
        std::mt19937 rng;
        uint32 last = 0, lastMove = 0, decisions = 0, sent = 0, direction = 0;
        bool moved = false;
    };

    struct Match
    {
        std::recursive_mutex actorLock;
        Snapshot version;
        std::unordered_map<uint32, Actor> actors;
        uint32 seen = 0;
        bool finished = false;
    };

    // The worker only reads local files. All world objects stay on the server thread.
    class Registry
    {
        ModelFile file;
        std::mutex lock;
        std::condition_variable wake;
        bool stop = false;
        std::thread loader;
        std::atomic<bool> rejected{false};
        uint32 sweep = 0;
        std::mutex matchesLock;
        std::unordered_map<uint32, std::shared_ptr<Match>> matches;

    public:
        explicit Registry(std::string path)
        {
            loader = std::thread([this, path]
            {
                do
                {
                    try { file.Refresh(path); }
                    catch (std::exception const&) { rejected = true; }
                    std::unique_lock<std::mutex> guard(lock);
                    if (wake.wait_for(guard, std::chrono::seconds(5), [this] { return stop; }))
                        return;
                } while (true);
            });
        }

        ~Registry()
        {
            {
                std::lock_guard<std::mutex> guard(lock);
                stop = true;
            }
            wake.notify_one();
            loader.join();
        }

        std::shared_ptr<Match> Find(BattleGround* bg, uint32 now)
        {
            std::lock_guard<std::mutex> guard(matchesLock);
            if (rejected.exchange(false))
                sLog.outError("[ARENA-MODEL] Missing or invalid model, retained previous version");
            if (WorldTimer::getMSTimeDiff(sweep, now) >= 60000)
            {
                sweep = now;
                for (auto it = matches.begin(); it != matches.end(); )
                    if (WorldTimer::getMSTimeDiff(it->second->seen, now) > 300000)
                        it = matches.erase(it);
                    else
                        ++it;
            }

            auto id = bg->GetInstanceId();
            if (bg->GetStatus() == STATUS_WAIT_JOIN)
            {
                matches.erase(id);
                return nullptr;
            }
            auto it = matches.find(id);
            if (bg->GetStatus() == STATUS_WAIT_LEAVE)
                return it == matches.end() ? nullptr : it->second;
            if (!id || bg->GetStatus() != STATUS_IN_PROGRESS)
                return nullptr;
            if (it == matches.end())
            {
                auto match = std::make_shared<Match>();
                match->version = file.Pin();
                it = matches.emplace(id, std::move(match)).first;
            }
            it->second->seen = now;
            return it->second;
        }
    };

    Registry* Service()
    {
        static std::unique_ptr<Registry> registry = []
        {
            char const* env = std::getenv("NM_ARENA_MODEL_FILE");
            std::string path = env ? env : sConfig.GetStringDefault("ArenaModel.File");
            if (!path.empty())
                return std::make_unique<Registry>(path);
            return std::unique_ptr<Registry>{};
        }();
        return registry.get();
    }

    using Targets = std::array<Player*,4>;
    using Visibility = std::array<bool,4>;

    bool Collect(Player* player, BattleGround* bg, Targets& targets)
    {
        if (bg->GetPlayers().size() != 4)
            return false;
        targets[0] = player;
        unsigned enemy = 2;
        for (auto const& entry : bg->GetPlayers())
        {
            if (entry.first == player->GetObjectGuid())
                continue;
            auto member = sObjectMgr.GetPlayer(entry.first);
            if (!member || member->GetBattleGround() != bg || !member->IsInMap(player))
                return false;
            if (member->GetBGTeam() == player->GetBGTeam())
                targets[1] = member;
            else if (enemy < targets.size())
                targets[enemy++] = member;
        }
        if (!targets[1] || enemy != 4)
            return false;
        if (targets[3]->getClass() == CLASS_MAGE && targets[2]->getClass() != CLASS_MAGE)
            std::swap(targets[2], targets[3]);
        return true;
    }

    // Keep the same feature order, distance normalization and eight map rays
    // as ArenaLearner. A remembered bearing always points to a historical position.
    Features Observe(Floor const& policy, Targets const& p, Visibility& direct, Actor& actor, uint32 now)
    {
        Player* a = p[0];
        Visibility visible{};
        direct[0] = visible[0] = true;
        for (unsigned k = 1; k < 4; ++k)
        {
            visible[k] = ClientKnows(a, p[k]);
            direct[k] = visible[k] && a->IsWithinLOSInMap(p[k]);
        }
        Features x{{1.f, a->GetHealthPercent()/100.f, a->GetPowerPercent()/100.f,
            p[1]->GetHealthPercent()/100.f, float(a->IsCrowdControlled() || a->IsImmobilizedState()),
            float(a->HasAuraType(SPELL_AURA_MOD_STEALTH)), float(visible[2]), float(visible[3])}};
        for (unsigned k = 2; k < 4; ++k)
            actor.memory[k-2].Update(a, p[k], visible[k], direct[k], now, k-2, x);
        auto const& c = policy.center;
        float px = a->GetPositionX() - c[0], py = a->GetPositionY() - c[1], o = a->GetOrientation();
        constexpr int R = Policy::Radius, N = Policy::Width;
        x[12] = px/R;
        x[13] = py/R;
        x[14] = (a->GetPositionZ() - c[2])/10.f;
        x[15] = std::cos(o);
        x[16] = std::sin(o);
        for (unsigned k = 0; k < 3; ++k)
        {
            if (k && !visible[k+1])
                continue;
            if (k)
            {
                x[7+k] = p[k+1]->GetHealthPercent()/100.f;
                x[9+k] = a->GetDistance(p[k+1])/100.f;
            }
            float bearing = (k ? a->GetAngle(p[k+1]) : a->GetAngle(c[0], c[1])) - o;
            x[17+2*k] = std::cos(bearing);
            x[18+2*k] = std::sin(bearing);
        }
        x[23] = std::hypot(px,py)/R;
        for (int i = 0; i < 8; ++i)
        {
            float angle = o + i*M_PI_F*.25f;
            float dx = std::cos(angle), dy = std::sin(angle);
            for (int d = 1; d < 2*R; ++d)
            {
                int j = int(std::lround(px + dx*d))+R, l = int(std::lround(py + dy*d))+R;
                if (j < 0 || l < 0 || j >= N || l >= N || policy.terrain[l*N+j] == -32768)
                    break;
                x[24+i] = float(d)/R;
            }
        }
        return x;
    }

    void Catalog(Player* player, Player* enemy, Actor& actor, bool joint)
    {
        for (auto const& entry : player->GetSpellMap())
        {
            auto spell = sSpellTemplate.LookupEntry<SpellEntry>(entry.first);
            if (!spell || !player->HasSpell(entry.first) || IsPassiveSpell(spell) || IsNonCombatSpell(spell))
                continue;
            bool excluded = joint && (entry.first == 2154 || entry.first == 7267 || entry.first == 6603);
            for (auto effect : spell->Effect)
                excluded |= effect == SPELL_EFFECT_TELEPORT_UNITS || effect == SPELL_EFFECT_CREATE_ITEM ||
                            effect == SPELL_EFFECT_SUMMON_OBJECT_WILD ||
                            (joint && (effect == SPELL_EFFECT_SKILL || effect == SPELL_EFFECT_TRADE_SKILL));
            if (excluded)
                continue;
            if (spell->Targets & TARGET_FLAG_DEST_LOCATION)
            {
                actor.catalog.push_back({entry.first, 4});
                actor.catalog.push_back({entry.first, 5});
            }
            else
                actor.catalog.push_back({entry.first, uint8(IsPositiveSpell(spell, player, enemy) ? 2 : 3)});
        }
        std::sort(actor.catalog.begin(), actor.catalog.end(), [](Choice a, Choice b)
        {
            return a.spell < b.spell || (a.spell == b.spell && a.aim < b.aim);
        });
        for (uint32 id : {1953u, 1787u, 36554u, 26889u, 31687u})
            if (player->HasSpell(id) && std::none_of(actor.catalog.begin(), actor.catalog.end(),
                    [id](Choice c) { return c.spell == id; }))
                actor.catalog.push_back({id, uint8(id == 36554 ? 3 : 2)});
    }

    Item* Medallion(Player* player)
    {
        for (auto slot : {EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2})
            if (auto item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (item->GetProto()->Spells[0].SpellId == 42292)
                    return item;
        return nullptr;
    }

    // Pet opcodes 8..11 use the same target slots as the training client.
    constexpr std::array<uint32, 4> PetSpells{{19647, 27277, 33395, 31707}};

    void Menu(PlayerbotAI* brain, Targets const& targets, Visibility const& visible,
              bool canMove, bool controlled, bool extended, Actor& actor)
    {
        auto player = targets[0];
        auto& menu = actor.menu;
        menu.clear();
        menu.push_back(0);
        if (Refreshment::Eating(player))
        {
            menu.push_back(Refreshment::Stand);
            return;
        }
        if (Refreshment::Available(brain))
            menu.push_back(Refreshment::Eat);
        bool casting = player->IsNonMeleeSpellCasted(false, false, true);
        if (casting)
            menu.push_back(30);
        if (canMove)
            menu.push_back(120);
        if (controlled && Medallion(player) && player->IsSpellReady(42292))
            menu.push_back(40);
        for (unsigned i = 2; i < 4; ++i)
        {
            if (!visible[i])
                continue;
            if (player->CanReachWithMeleeAttack(targets[i]))
                menu.push_back(60+i);
            if (auto pet = player->GetPet(); pet && pet->IsAlive())
            {
                menu.push_back(70+i);
                if (!extended)
                    continue;
                for (unsigned j = 0; j < PetSpells.size(); ++j)
                    if (pet->HasSpell(PetSpells[j]) && pet->IsSpellReady(PetSpells[j]))
                        menu.push_back((8+j)*10+i);
            }
        }
        if (auto pet = player->GetPet(); extended && pet && pet->IsAlive() && pet->HasSpell(27277) &&
            pet->IsSpellReady(27277))
        {
            menu.push_back(90);
            if (visible[1])
                menu.push_back(91);
        }
        if (casting)
            return;
        for (auto c : actor.catalog)
        {
            if (!player->HasActiveSpell(c.spell) || c.spell == 2479 || c.spell == 22027 || c.spell == 2842)
                continue;
            auto spell = sSpellTemplate.LookupEntry<SpellEntry>(c.spell);
            if (!spell || SpellMgr::IsProfessionOrRidingSpell(c.spell) || !player->IsSpellReady(c.spell) ||
                player->HasGCD(spell) || (player->IsMoving() && GetSpellCastTime(spell,player) > 0))
                continue;
            for (unsigned k = 0; k < 4; ++k)
            {
                if (!visible[k] || (c.aim == 2 && k > 1) || (c.aim == 3 && k < 2) ||
                    (c.aim == 4 && k > 0) || (c.aim == 5 && k < 2))
                    continue;
                auto v = targets[k];
                bool allowed = c.aim >= 4 ?
                    brain->CanCastSpell(c.spell,v->GetPositionX(),v->GetPositionY(),v->GetPositionZ(),0,true) :
                    brain->CanCastSpell(c.spell,v,0,true);
                if (allowed)
                    menu.push_back((c.spell+100)*10+k+(c.aim >= 4 ? 4 : 0));
            }
        }
    }

    struct PetOrders : AttackDuelOpponentAction
    {
        explicit PetOrders(PlayerbotAI* brain) : AttackDuelOpponentAction(brain) {}
        bool Send(Unit* target) { return PetAttack(nullptr, target); }
    };

    // The policy chooses directions in the bot's frame. The normal movement
    // helpers and MotionMaster own path validation, motion and jump physics.
    bool Move(Player* player, unsigned direction, int turn, bool jump)
    {
        float facing = MapManager::NormalizeOrientation(player->GetOrientation() + turn*M_PI_F*.25f);
        if (turn)
            player->SetFacingTo(facing);
        if (!direction)
            return jump ? botmove::JumpInPlace(player) : botmove::Stop(player);
        bool back = direction >= 4 && direction <= 6;
        float distance = player->GetSpeed(back ? MOVE_RUN_BACK : MOVE_RUN);
        float x, y;
        player->GetNearPoint2d(x, y, distance, facing + (direction-1)*M_PI_F*.25f);
        if (jump)
            return botmove::JumpTo(player, x, y, player->GetPositionZ(), back);
        return botmove::MoveTo(player, x, y, player->GetPositionZ(), {back, 0.5f});
    }

    bool Dispatch(PlayerbotAI* brain, Targets const& targets, uint32 code, uint8 serial)
    {
        auto player = targets[0];
        auto session = player->GetSession();
        unsigned op = code/10, k = code%10;
        auto target = targets[k%4];
        switch (op)
        {
        case 0:
            return false;
        case 5:
            if (code == Refreshment::Eat)
                botmove::Stop(player);
            return Refreshment(brain).Run(brain, code);
        case 3:
        {
            auto cast = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast)
                cast = player->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (!cast)
                return false;
            WorldPacket packet(CMSG_CANCEL_CAST);
            packet << uint32(cast->m_spellInfo->Id);
            session->HandleCancelCastOpcode(packet);
            return true;
        }
        case 4:
        {
            auto item = Medallion(player);
            if (!item)
                return false;
            SpellCastTargets dest;
            dest.setUnitTarget(player);
            WorldPacket packet(CMSG_USE_ITEM);
            packet << uint8(INVENTORY_SLOT_BAG_0) << uint8(item->GetSlot())
                   << uint8(0) << serial << item->GetObjectGuid();
            dest.write(packet);
            session->HandleUseItemOpcode(packet);
            return true;
        }
        case 6:
        {
            WorldPacket packet(CMSG_ATTACKSWING);
            packet << target->GetObjectGuid();
            session->HandleAttackSwingOpcode(packet);
            return true;
        }
        case 7:
            return PetOrders(brain).Send(target);
        case 8: case 9: case 10: case 11:
        {
            auto pet = player->GetPet();
            uint32 id = PetSpells[op-8];
            if (!pet || !pet->IsAlive() || !pet->HasSpell(id) || !pet->IsSpellReady(id))
                return false;
            if (op == 10)
                return pet->CastSpell(target->GetPositionX(), target->GetPositionY(),
                    target->GetPositionZ(), id, TRIGGERED_NONE) == SPELL_CAST_OK;
            WorldPacket packet(CMSG_PET_ACTION);
            packet << pet->GetObjectGuid() << MAKE_UNIT_ACTION_BUTTON(id, ACT_ENABLED) << target->GetObjectGuid();
            session->HandlePetAction(packet);
            return true;
        }
        default:
        {
            if (op <= 100 || !player->HasActiveSpell(op-100))
                return false;
            SpellCastTargets dest;
            if (k >= 4)
                dest.setDestination(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
            else
                dest.setUnitTarget(target);
            WorldPacket packet(CMSG_CAST_SPELL);
            packet << uint32(op-100) << serial;
            dest.write(packet);
            session->HandleCastSpellOpcode(packet);
            return true;
        }
        }
    }
}

bool Update(PlayerbotAI* brain)
{
    auto player = brain->GetBot();
    unsigned mapId = player->GetMapId();
    if (mapId != 559 && mapId != 562 && mapId != 572) return false;
    auto bg = player->GetBattleGround();
    if (!bg || bg->IsRated() || bg->GetArenaType() != ARENA_TYPE_2v2 || brain->IsRealPlayer() ||
        brain->HasRealPlayerMaster() || player->IsBeingTeleported())
        return false;
    auto registry = Service();
    if (!registry)
        return false;
    uint32 now = WorldTimer::getMSTime();
    auto match = registry->Find(bg, now);
    auto guid = player->GetGUIDLow();
    if (!match)
        return false;
    std::lock_guard<std::recursive_mutex> guard(match->actorLock);
    if (bg->GetStatus() == STATUS_WAIT_LEAVE && !match->finished)
    {
        match->finished = true;
        for (auto const& entry : match->actors)
            sLog.outString("[ARENA-MODEL] end instance=%u bot=%u version=%s winner=%u decisions=%u dispatched=%u",
                bg->GetInstanceId(), entry.first, match->version->digest.c_str(), unsigned(bg->GetWinner()),
                entry.second.decisions, entry.second.sent);
        match->actors.clear();
        match->version.reset();
        return false;
    }
    if (!match->version || !match->version->bots.count(guid) || !player->IsAlive())
        return false;
    auto const& policy = *match->version;
    auto floor = policy.Map(mapId);
    if (!floor) return false;
    Role role;
    if (player->getClass() == CLASS_MAGE && player->HasSpell(31687))
        role = Role::FrostMage;
    else if (player->getClass() == CLASS_ROGUE && player->HasSpell(36554))
        role = Role::SubtletyRogue;
    else if (player->getClass() == CLASS_WARRIOR && player->HasSpell(30330))
        role = Role::ArmsWarrior;
    else if (player->getClass() == CLASS_PRIEST && player->HasSpell(33206))
        role = Role::DisciplinePriest;
    else if (player->getClass() == CLASS_DRUID && player->HasSpell(18562))
        role = Role::RestorationDruid;
    else if (player->getClass() == CLASS_PALADIN && player->HasSpell(35395))
        role = Role::RetributionPaladin;
    else if (player->getClass() == CLASS_PALADIN && (player->HasSpell(20473) || player->HasSpell(33072)))
        role = Role::HolyPaladin;
    else if (player->getClass() == CLASS_SHAMAN && player->HasSpell(17364))
        role = Role::EnhancementShaman;
    else if (player->getClass() == CLASS_SHAMAN && (player->HasSpell(974) || player->HasSpell(32593) || player->HasSpell(32594)))
        role = Role::RestorationShaman;
    else if (player->getClass() == CLASS_HUNTER && player->HasSpell(34490))
        role = Role::MarksmanshipHunter;
    else if (player->getClass() == CLASS_PRIEST && player->HasSpell(34914))
        role = Role::ShadowPriest;
    else if (player->getClass() == CLASS_WARLOCK && player->HasSpell(19028) && player->HasSpell(30911))
        role = Role::SoulLinkWarlock;
    else
        return false;
    if (!policy.Has(role))
        return false;
    auto it = match->actors.find(guid);
    if (it != match->actors.end() && WorldTimer::getMSTimeDiff(it->second.last, now) < (policy.Joint() ? 200u : 500u))
        return !policy.shadow;
    Targets targets{};
    if (!Collect(player, bg, targets))
        return false;
    if (it == match->actors.end())
    {
        it = match->actors.try_emplace(guid).first;
        it->second.rng.seed(now ^ guid ^ bg->GetInstanceId());
        Catalog(player, targets[2], it->second, policy.Joint());
        sLog.outString("[ARENA-MODEL] start instance=%u bot=%u epoch=%u version=%s mode=%s",
            bg->GetInstanceId(), guid, policy.epoch, policy.digest.c_str(), policy.shadow ? "shadow" : "active");
    }
    Actor& actor = it->second;
    actor.last = now;
    ++actor.decisions;
    Visibility direct{};
    auto x = Observe(*floor, targets, direct, actor, now);
    bool canMove = !brain->IsJumping() && !player->IsFalling() && !player->GetTransport() &&
        !player->IsImmobilizedState() && !player->IsCrowdControlled() && brain->CanMove() &&
        !player->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CLIENT_CONTROL_LOST);
    bool joint = policy.Joint();
    bool casting = joint && player->IsNonMeleeSpellCasted(false, false, true);
    Menu(brain, targets, direct, canMove && !casting, x[4] != 0.f, policy.ExtendedActions(), actor);
    auto choose = [&](Actions const& options) { return policy.Choose(role, x, options, actor.rng, actor.scratch); };
    uint32 code = joint ? choose(actor.menu) : 0;
    auto spell = code / 10 > 100 ? sSpellTemplate.LookupEntry<SpellEntry>(code / 10 - 100) : nullptr;
    bool hold = casting || (spell && (IsChanneledSpell(spell) || GetSpellCastTime(spell, player) > 0));
    bool move = canMove && !Refreshment::Eating(player) && !hold && code != Refreshment::Eat &&
        (joint || !actor.moved || WorldTimer::getMSTimeDiff(actor.lastMove, now) >= 1000);
    int turn = 0;
    Player* face = nullptr;
    if (move)
    {
        static Actions const directions{200,201,202,203,204,205,206,207,208};
        Actions turns{210,211,212};
        if (policy.ExtendedActions())
            for (unsigned i = 2; i < 4; ++i)
                if (x[4+i] > 0.f)
                    turns.push_back(211+i);
        if (joint)
        {
            // Same conditional heads as the 200 ms training policy.
            unsigned op = code / 10;
            bool aimed = spell || (op >= 6 && op <= 11);
            unsigned slot = aimed ? code % 10 % 4 : 0;
            x[4] = float(code == 120) - float(op == 6);
            x[5] = float(spell != nullptr);
            x[15] = aimed ? (slot == 1 ? -1.f : float(slot >= 2)) : 0.f;
            x[16] = slot == 2 ? 1.f : (slot == 3 ? -1.f : 0.f);
            turn = int(choose(turns)) - 211;
            float angle = turn >= 2 ? player->GetAngle(targets[turn]) - player->GetOrientation() : float(turn)*M_PI_F*.25f;
            x[3] = std::sin(angle);
            x[4] = std::cos(angle);
            x[5] = spell ? 1.f : (op == 6 ? -1.f : (code == 120 ? .5f : 0.f));
            actor.direction = choose(directions) - 200;
        }
        else
        {
            actor.direction = choose(directions) - 200;
            turn = int(choose(turns)) - 211;
        }
        if (turn >= 2)
        {
            face = targets[turn];
            turn = 0;
        }
        actor.lastMove = now;
        actor.moved = true;
    }
    if (!joint) code = choose(actor.menu);
    if (policy.shadow)
    {
        if (actor.decisions <= 3)
            sLog.outString("[ARENA-MODEL] shadow instance=%u bot=%u code=%u dir=%u turn=%d",
                bg->GetInstanceId(), guid, code, actor.direction, turn);
        return false;
    }
    if (joint && canMove && (hold || code == Refreshment::Eat) && player->IsMoving())
        botmove::Stop(player);
    if (face && code != Refreshment::Eat)
        botmove::Face(player, face);
    if ((move && code != Refreshment::Eat) || code == 120)
        Move(player, actor.direction, turn, code == 120);
    if (code != 120 && Dispatch(brain, targets, code, uint8(actor.decisions)))
        ++actor.sent;
    return true;
}
}
