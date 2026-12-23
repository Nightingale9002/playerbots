#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "Combat/ThreatManager.h"
#include "Entities/Pet.h"
#include "Spells/Spell.h"
#include "Server/WorldPacket.h"
#include "playerbot/HealingStrategy.h"
#include <algorithm>
#include "playerbot/HunterMisdirection.h"
#include <map>
#include <cmath>

namespace ai::karathress
{
    namespace
    {
        enum Duty : unsigned { Main, Storm, Caster };
        constexpr Duty HealerPosts[] = {Storm,Main,Caster,Storm};
        constexpr unsigned Order[] = {Hunter, Shaman, Priest, Boss};
        constexpr unsigned Lurker = 22119, Bat = 22120;
        constexpr spread::Point Posts[] = {{458,-540,-7.55f}, {480,-542,-7.55f}, {465,-591,-7.14f}};
        constexpr spread::Point Sidestep[] = {{452,-548,-7.55f}, {468,-535,-7.55f}, {475,-580,-7.27f}};
        constexpr spread::Point Regroup = {470,-550,-7.55f};
        // Same order as HealerPosts, then three raid healers.
        constexpr spread::Point HealingSites[] = {
            {476,-529,-7.55f}, {464,-542,-7.55f}, {468,-574,-7.46f},
            {481,-555,-7.55f}, {461,-558,-7.55f}, {484,-536,-7.55f}, {467,-531,-7.55f}
        };
        // Both possible Spitfire origins are in range. First four are for hunters.
        constexpr spread::Point RangedSites[] = {
            {467,-527,-7.59f}, {468,-535,-7.55f}, {471,-539,-7.55f}, {473,-533,-7.55f},
            {477,-535,-7.55f}, {481,-539,-7.55f}, {481,-534,-7.55f}, {485,-542,-7.55f},
            {478,-528,-7.67f}, {463,-537,-7.55f}, {470,-543,-7.55f}, {476,-543,-7.55f},
            {479,-546,-7.55f},
            // The last two spots put Caribdis within Counterspell range.
            {465,-562,-7.55f}, {469,-564,-7.55f}
        };
    }

    struct State
    {
        std::map<unsigned, ObjectGuid> actors;
        unsigned tank[3]{};
        std::vector<unsigned> healers;
        std::map<unsigned,unsigned> hunters;
        std::map<unsigned,unsigned> ranged;
        unsigned kicker = 0;
        ObjectGuid fire, pet, cyclone;
        uint32 checked = 0;
        ObjectGuid boltTarget;
        uint32 boltLaunch = 0;

        Creature* Live(Player* bot, ObjectGuid guid) const
        {
            Creature* c = guid ? bot->GetMap()->GetAnyTypeCreature(guid) : nullptr;
            return c && c->IsAlive() && c->IsInWorld() ? c : nullptr;
        }

        Creature* Actor(Player* bot, unsigned entry) const
        {
            auto it = actors.find(entry);
            return it == actors.end() ? nullptr : Live(bot, it->second);
        }

        Player* Tank(Player* bot, Duty duty) const
        {
            Player* p = bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, tank[duty]));
            return p && p->IsAlive() && p->IsInWorld() && p->GetGroup() == bot->GetGroup() ? p : nullptr;
        }

        // Cache only the summoned identities. Victims, threat and kill order are live.
        void Observe(Player* bot, Creature* boss)
        {
            uint32 now = WorldTimer::getMSTime();
            if (checked && WorldTimer::getMSTimeDiff(checked,now) < 200) return;
            checked = now;
            CreatureList nearby;
            if (auto* hunter = Actor(bot,Hunter))
                if (auto* companion = hunter->GetPet())
                    pet = companion->GetObjectGuid();
            GetCreatureListWithEntryInGrid(nearby,boss,{Fire,Cyclone},85.f);
            for (Creature* c : nearby)
            {
                if (!c->IsAlive()) continue;
                switch (c->GetEntry())
                {
                    case Fire: fire = c->GetObjectGuid(); break;
                    case Cyclone: cyclone = c->GetObjectGuid(); break;
                }
            }
        }
    };

    Creature* BoundActor(State const& state, Player* member, unsigned entry)
    {
        return state.Actor(member,entry);
    }

    std::shared_ptr<State> Bind(Creature* boss, unsigned main, std::vector<encountergroup::ReadyMember> const& roster)
    {
        auto s = std::make_shared<State>();
        s->actors[Boss] = boss->GetObjectGuid();
        for (unsigned entry : {Shaman,Hunter,Priest})
        {
            Creature* c = GetClosestCreatureWithEntry(boss, entry, 40.f);
            if (!c || !c->IsAlive() || c->IsInCombat()) return {};
            s->actors[entry] = c->GetObjectGuid();
        }
        s->tank[Main] = main;
        unsigned next = Storm;
        for (bool paladin : {true,false})
            for (auto const& r : roster)
                if (r.member.tank && r.member.guid != main && next <= Caster
                    && (r.member.classId == CLASS_PALADIN) == paladin)
                    s->tank[next++] = r.member.guid;
        if (!s->tank[Caster]) return {};
        // Keep chain heals and the holy priest available for Water Bolt Volley.
        for (bool raid : {false,true})
            for (auto const& r : roster)
            {
                if (!r.member.healer) continue;
                bool const groupHealer = r.member.classId == CLASS_SHAMAN
                    || (r.member.classId == CLASS_PRIEST && r.talents[1] > r.talents[0]);
                if (groupHealer == raid) s->healers.push_back(r.member.guid);
            }
        unsigned shot = 0, counter = 0;
        for (auto const& r : roster)
            if (!r.human && r.member.classId == CLASS_HUNTER)
            {
                s->ranged.emplace(r.member.guid,shot);
                s->hunters[r.member.guid] = shot++ % 2 ? Hunter : Shaman;
            }
        for (auto const& r : roster)
        {
            if (r.human || r.member.tank || r.member.healer || r.member.classId == CLASS_HUNTER) continue;
            if (r.member.classId == CLASS_ROGUE && !s->kicker) s->kicker = r.member.guid;
            if (r.member.classId == CLASS_MAGE && counter < 2)
                s->ranged.emplace(r.member.guid,std::size(RangedSites) - 1 - counter++);
            else if (r.member.classId != CLASS_ROGUE && r.member.classId != CLASS_WARRIOR)
                s->ranged.emplace(r.member.guid,shot++);
        }
        sLog.outString("[KARATHRESS] instance=%u main=%u shaman=%u priest=%u healers=%u",
            boss->GetInstanceId(), main, s->tank[Storm], s->tank[Caster], unsigned(s->healers.size()));
        return s;
    }

    namespace
    {
        std::shared_ptr<State> Active(Player* bot)
        {
            auto s = encountergroup::CouncilState(bot);
            if (!s) return {};
            Creature* boss = s->Actor(bot,Boss);
            if (!boss || boss->GetCombatManager().IsInEvadeMode()) return {};
            if (!boss->IsInCombat())
            {
                bool engaged = false;
                for (unsigned entry : {Shaman,Hunter,Priest})
                    if (auto* guard = s->Actor(bot,entry))
                        engaged |= guard->IsInCombat() && !guard->GetCombatManager().IsInEvadeMode();
                if (!engaged) return {};
            }
            s->Observe(bot,boss);
            return s;
        }
    }

    Player* Owner(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != Map || target->GetTypeId() != TYPEID_UNIT) return nullptr;
        unsigned entry = target->GetEntry();
        if (entry != Boss && entry != Shaman && entry != Hunter && entry != Priest && entry != Bat && entry != Lurker)
            return nullptr;
        auto s = encountergroup::CouncilState(bot);
        if (!s || (s->Actor(bot,entry) != target && s->pet != target->GetObjectGuid())) return nullptr;
        return s->Tank(bot,entry == Shaman ? Storm : entry == Priest ? Caster : Main);
    }

    unsigned OpeningPatient(State const& s, unsigned guid)
    {
        auto it = std::find(s.healers.begin(),s.healers.end(),guid);
        size_t i = it - s.healers.begin();
        return it != s.healers.end() && i < std::size(HealerPosts) ? s.tank[HealerPosts[i]] : 0;
    }

    char const* GuardDuty(State const& s, unsigned guid)
    {
        if (guid == s.tank[Storm]) return "单拉萨满，与主坦分开。";
        if (guid == s.tank[Caster]) return "单拉卡莉蒂丝，远离大团。";
        return "机动接怪。";
    }

    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated)
    {
        auto s = Active(bot);
        if (!s) return false;
        auto it = std::find(s->healers.begin(),s->healers.end(),bot->GetGUIDLow());
        if (it == s->healers.end()) return false;
        // Keep two healers on Tidalvess until he dies. Move
        // the second to the boss when it inherits Spitfire Totem.
        size_t i = it - s->healers.begin();
        bool shaman = s->Actor(bot,Shaman) != nullptr;
        if (i < std::size(HealerPosts))
        {
            Duty duty = HealerPosts[i];
            if (i == 3 && !shaman) duty = Main;
            if ((duty != Storm || shaman) && (duty != Caster || s->Actor(bot,Priest)))
                tank = s->Tank(bot,duty);
        }
        pressure = tank != nullptr;
        // The isolated healer covers three players. The second storm healer can cross-heal.
        dedicated = pressure && i != 2 && i != 3;
        return true;
    }

    bool AllowsHealing(State const& s, Player* bot, Unit* target)
    {
        if (s.healers.size() <= 2 || bot->GetGUIDLow() != s.healers[2]) return true;
        auto* priest = s.Actor(bot,Priest);
        if (!priest || !priest->IsInCombat() || (!s.Actor(bot,Shaman) && !s.Actor(bot,Hunter))) return true;
        return target == bot || (target->IsPlayer() && (target->GetGUIDLow() == s.tank[Caster]
            || target->GetGUIDLow() == s.kicker));
    }

    void ObserveLaunch(Player* bot, WorldPacket const& packet)
    {
        // SMSG_SPELL_GO starts with two packed GUIDs. A direct creature
        // cast has a nonzero high byte, unlike a player cast.
        if (!bot || bot->GetMapId() != Map || !bot->IsInCombat()
            || packet.empty() || !(packet.read<uint8>(0) & 0x80)) return;
        WorldPacket data(packet);
        data.rpos(0);
        ObjectGuid origin, source, target;
        uint32 spell, launch;
        data >> origin.ReadAsPacked() >> source.ReadAsPacked() >> spell;
        if (spell != 38441 || origin != source) return;
        data.read_skip<uint16>(); // cast flags
        data >> launch;
        // A resisted bolt still names its target in the miss list.
        uint8 count = data.read<uint8>();
        if (!count) count = data.read<uint8>();
        if (count != 1) return;
        data >> target;
        if (!target.IsPlayer()) return;
        auto s = encountergroup::CouncilState(bot);
        if (!s) return;
        auto it = s->actors.find(Boss);
        if (it == s->actors.end() || it->second != source) return;
        s->boltLaunch = launch;
        s->boltTarget = target;
    }

    healing::RaidHealthPolicy RaidHealth(Player* bot)
    {
        auto s = encountergroup::CouncilState(bot);
        Creature* boss = s ? s->Actor(bot,Boss) : nullptr;
        if (!boss || !boss->IsInCombat() || boss->GetCombatManager().IsInEvadeMode()) return {};
        bool const afterBolt = !s->boltTarget.IsEmpty() && s->boltTarget != bot->GetObjectGuid()
            && WorldTimer::getMSTimeDiff(s->boltLaunch, bot->GetMap()->GetCurrentMSTime()) < 5000;
        return {85.f, afterBolt, 80.f};
    }

    bool OwnsPost(Player* bot)
    {
        if (!bot || bot->GetMapId() != Map) return false;
        auto s = encountergroup::CouncilState(bot);
        if (!s) return false;
        auto* boss = s->Actor(bot,Boss);
        if (!boss || !boss->IsInCombat()) return false;
        unsigned id = bot->GetGUIDLow();
        return std::find(s->healers.begin(),s->healers.end(),id) != s->healers.end()
            || (s->ranged.count(id) && (s->Actor(bot,Shaman) || s->Actor(bot,Hunter)));
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& out)
    {
        auto s = Active(bot);
        if (!s) return false;
        unsigned id = bot->GetGUIDLow();
        if (id == s->tank[Main])
        {
            for (unsigned entry : {Boss,Hunter})
                if (auto* c = s->Actor(bot,entry)) out.push_back(c);
            if (auto* c = s->Live(bot,s->pet)) out.push_back(c);
            if (out.size() >= 2 && s->Actor(bot,Hunter)) std::iter_swap(out.begin(),out.begin()+1);
            // Touch each live enemy before returning to the kill target.
            auto loose = std::find_if(out.begin(),out.end(),[bot](Unit* c) {
                return c->GetVictim() != bot || c->getThreatManager().getThreat(bot) <= 0;
            });
            if (loose != out.end()) std::iter_swap(out.begin(),loose);
        }
        else if (id == s->tank[Caster])
        {
            if (auto* c = s->Actor(bot,Priest)) out.push_back(c);
        }
        else if (id == s->tank[Storm])
        {
            if (auto* c = s->Actor(bot,Shaman)) out.push_back(c);
        }
        else return false;
        return true;
    }

    Unit* Focus(Player* bot, bool melee)
    {
        auto s = Active(bot);
        if (!s) return nullptr;
        if (bot->GetGUIDLow() == s->kicker)
            if (auto* priest = s->Actor(bot,Priest)) return priest;
        if (Creature* fire = s->Live(bot,s->fire))
            if (bot->IsWithinDistInMap(fire,melee ? 8.f : 32.f) && bot->IsWithinLOSInMap(fire)) return fire;
        for (unsigned entry : Order)
            if (auto* actor = s->Actor(bot,entry)) return actor;
        return nullptr;
    }

    bool AllowsDamage(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetMapId() != Map || target->GetTypeId() != TYPEID_UNIT) return true;
        unsigned entry = target->GetEntry();
        if (entry == Cyclone) return false;
        if (entry != Boss && entry != Shaman && entry != Hunter && entry != Priest) return true;
        auto s = Active(bot);
        if (!s || s->Actor(bot,entry) != target) return true;
        if (PlayerbotAI::IsTank(bot)) return Owner(bot,target) == bot;
        if (bot->GetGUIDLow() == s->kicker && s->Actor(bot,Priest)) return entry == Priest;
        for (unsigned next : Order)
            if (auto* c = s->Actor(bot,next)) return target == c;
        return true;
    }

    bool Collecting(Player* bot)
    {
        auto s = Active(bot);
        if (!s) return false;
        return (bot->GetGUIDLow() == s->tank[Storm] && s->Actor(bot,Shaman))
            || (bot->GetGUIDLow() == s->tank[Main] && (s->Actor(bot,Hunter) || s->Live(bot,s->pet)));
    }

    bool OwnsRedirect(Player* bot)
    {
        auto s = encountergroup::CouncilState(bot);
        return s && s->hunters.count(bot->GetGUIDLow()) && s->Actor(bot,Shaman);
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (bot->GetMapId() != Map || !bot->IsAlive() || bot->isRealPlayer() || !bot->GetGroup()) return false;
        auto s = Active(bot);
        if (!s) return false;

        if (auto* priest = s->Actor(bot,Priest))
            if (auto* cast = priest->GetCurrentSpell(CURRENT_GENERIC_SPELL))
                if (cast->m_spellInfo->Id == 38330)
                {
                    std::vector<Unit*> casts{priest};
                    if (dpsfsm::TickInterrupt(ai,&casts)) return true;
                }

        if (bot->getClass() == CLASS_HUNTER)
        {
            auto it = s->hunters.find(bot->GetGUIDLow());
            Creature* guard = it == s->hunters.end() ? nullptr : s->Actor(bot,it->second);
            Player* receiver = guard ? Owner(bot,guard) : nullptr;
            if (receiver && guard && guard->IsInCombat() && !guard->IsIgnoringMisdirection()
                && (guard->GetVictim() != receiver || guard->getThreatManager().getThreat(receiver) < 1500.f))
            {
                bool const armed = bot->HasAura(34477);
                bool const ready = !armed && bot->IsSpellReady(34477);
                bool const inCastRange = bot->IsWithinDistInMap(receiver,30.f);
                bool const inShotRange = bot->IsWithinDistInMap(guard,35.f);
                // The ordinary damage rotation waits for threat and cannot
                // close the distance for the very shots that establish it.
                if (ready && inCastRange && !bot->HasGCD(nullptr) && bot->IsWithinLOSInMap(receiver)
                    && ai->CastSpell(34477,receiver,nullptr,false)) return true;
                if (armed && inShotRange && misdirection::Shoot(ai,receiver,guard)) return true;
                if ((armed || ready) && (!inShotRange || (ready && !inCastRange))
                    && ai->CanMove() && !ai->IsJumping() && !bot->IsNonMeleeSpellCasted(false))
                {
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    botmove::Reserve(bot,MovementOwner::BossMechanic);
                    if (!inShotRange ? botmove::MoveTo(bot,guard,30.f) : botmove::MoveTo(bot,receiver,25.f))
                        return true;
                }
            }
        }

        if (!ai->CanMove() || ai->IsJumping()) return false;
        bool const tank = PlayerbotAI::IsTank(bot);
        auto move = [&](spread::Point const& p) {
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            bool moving = botmove::MoveTo(bot,p.x,p.y,p.z);
            if (moving && tank) dpsfsm::TickTankMovingInstants(ai,true);
            return moving;
        };
        Creature* cyclone = s->Live(bot,s->cyclone);
        bool const split = s->Actor(bot,Shaman) || s->Actor(bot,Hunter);
        if (tank)
        {
            unsigned id = bot->GetGUIDLow();
            Duty duty = id == s->tank[Main] ? Main : id == s->tank[Storm] ? Storm : Caster;
            if (id != s->tank[duty]) return false;
            Creature* c = s->Actor(bot,duty == Main ? Boss : duty == Storm ? Shaman : Priest);
            if (duty == Main)
            {
                if (auto* guard = s->Actor(bot,Shaman))
                    if (guard->GetVictim() != s->Tank(bot,Storm)) return false;
                if (auto* hunter = s->Actor(bot,Hunter))
                    if (hunter->GetVictim() != bot) return false;
            }
            if (!c || c->GetVictim() != bot || c->getThreatManager().getThreat(bot) < 500.f) return false;
            auto const& home = duty == Caster && !split ? Regroup : Posts[duty];
            auto const& p = cyclone && cyclone->GetDistance2d(home.x,home.y) < 9.f
                && (duty != Caster || split) ? Sidestep[duty] : home;
            return !partypos::ReachedPoint2d(bot,p.x,p.y,4.f) && move(p);
        }
        if (cyclone)
        {
            float angle = cyclone->GetAngle(bot);
            if (bot->IsWithinDistInMap(cyclone,6.f))
                return move({cyclone->GetPositionX()+10.f*std::cos(angle),
                    cyclone->GetPositionY()+10.f*std::sin(angle),bot->GetPositionZ()});
        }
        if (PlayerbotAI::IsHeal(bot) && !bot->IsNonMeleeSpellCasted(false))
        {
            auto it = std::find(s->healers.begin(),s->healers.end(),bot->GetGUIDLow());
            size_t i = it - s->healers.begin();
            if (it == s->healers.end() || i >= std::size(HealingSites)) return false;
            auto const& site = i == 2 && !split ? Posts[Storm] : HealingSites[i];
            if (partypos::ReachedPoint2d(bot,site.x,site.y,2.f)) return false;
            if (cyclone && cyclone->GetDistance2d(site.x,site.y) < 9.f) return false;
            if (i < std::size(HealerPosts))
                if (Player* patient = s->Tank(bot,i == 3 && !s->Actor(bot,Shaman) ? Main : HealerPosts[i]))
                    if (patient->GetHealthPercent() < 75.f && bot->IsWithinDistInMap(patient,38.f)
                        && bot->IsWithinLOSInMap(patient)) return false;
            return move(site);
        }
        if (split && !ai->IsMelee(bot) && !bot->IsNonMeleeSpellCasted(false))
        {
            auto it = s->ranged.find(bot->GetGUIDLow());
            if (it == s->ranged.end() || it->second >= std::size(RangedSites)) return false;
            auto const& site = RangedSites[it->second];
            if (partypos::ReachedPoint2d(bot,site.x,site.y,2.f)
                || (cyclone && cyclone->GetDistance2d(site.x,site.y) < 9.f)) return false;
            return move(site);
        }
        return false;
    }
}
