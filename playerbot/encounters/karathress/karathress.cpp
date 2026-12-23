#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/DpsFsm.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "Combat/ThreatManager.h"
#include "Spells/Spell.h"
#include <algorithm>
#include "playerbot/HunterMisdirection.h"
#include <map>
#include <cmath>

namespace ai::karathress
{
    namespace
    {
        enum Duty : unsigned { Main, Pair, Caster };
        constexpr Duty HealerPosts[] = {Pair,Main,Caster,Pair,Main,Pair};
        constexpr unsigned Order[] = {Shaman, Hunter, Priest, Boss};
        constexpr unsigned Lurker = 22119, Bat = 22120;
        constexpr spread::Point Posts[] = {{457,-531,-7.55f}, {480,-542,-7.55f}, {464,-556,-7.55f}};
    }

    struct State
    {
        std::map<unsigned, ObjectGuid> actors;
        unsigned tank[3]{};
        std::vector<unsigned> healers;
        std::map<unsigned,unsigned> hunters;
        ObjectGuid fire, pet, cyclone;
        uint32 checked = 0;

        Creature* Live(Player* bot, ObjectGuid guid) const
        {
            Creature* c = guid ? bot->GetMap()->GetCreature(guid) : nullptr;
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
        void Observe(Creature* boss)
        {
            uint32 now = WorldTimer::getMSTime();
            if (checked && WorldTimer::getMSTimeDiff(checked,now) < 200) return;
            checked = now;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,{Fire,Cyclone,Lurker,Bat},85.f);
            for (Creature* c : nearby)
            {
                if (!c->IsAlive()) continue;
                switch (c->GetEntry())
                {
                    case Fire: fire = c->GetObjectGuid(); break;
                    case Cyclone: cyclone = c->GetObjectGuid(); break;
                    case Bat: case Lurker: pet = c->GetObjectGuid(); break;
                }
            }
        }
    };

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
        unsigned next = Pair;
        for (bool paladin : {true,false})
            for (auto const& r : roster)
                if (r.member.tank && r.member.guid != main && next <= Caster
                    && (r.member.classId == CLASS_PALADIN) == paladin)
                    s->tank[next++] = r.member.guid;
        if (!s->tank[Caster]) return {};
        for (bool raid : {false,true})
            for (auto const& r : roster)
                if (r.member.healer && (r.member.classId == CLASS_SHAMAN) == raid)
                    s->healers.push_back(r.member.guid);
        unsigned shot = 0;
        for (auto const& r : roster)
            if (!r.human && r.member.classId == CLASS_HUNTER)
                s->hunters[r.member.guid] = shot++ % 2 ? Hunter : Shaman;
        sLog.outString("[KARATHRESS] instance=%u main=%u pair=%u priest=%u healers=%u",
            boss->GetInstanceId(), main, s->tank[Pair], s->tank[Caster], unsigned(s->healers.size()));
        return s;
    }

    namespace
    {
        std::shared_ptr<State> Active(Player* bot)
        {
            auto s = encountergroup::CouncilState(bot);
            if (!s) return {};
            Creature* boss = s->Actor(bot,Boss);
            if (!boss || !boss->IsInCombat() || boss->GetCombatManager().IsInEvadeMode()) return {};
            s->Observe(boss);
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
        return s->Tank(bot,entry == Boss ? Main : entry == Priest ? Caster : Pair);
    }

    unsigned OpeningPatient(State const& s, unsigned guid)
    {
        auto it = std::find(s.healers.begin(),s.healers.end(),guid);
        size_t i = it - s.healers.begin();
        return it != s.healers.end() && i < std::size(HealerPosts) ? s.tank[HealerPosts[i]] : 0;
    }

    char const* GuardDuty(State const& s, unsigned guid)
    {
        if (guid == s.tank[Pair]) return "负责萨满、猎人及猎人宠物。";
        if (guid == s.tank[Caster]) return "单拉卡莉蒂丝，远离大团。";
        return "机动接怪。";
    }

    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated)
    {
        auto s = Active(bot);
        if (!s) return false;
        auto it = std::find(s->healers.begin(),s->healers.end(),bot->GetGUIDLow());
        if (it == s->healers.end()) return false;
        // Three healers for the double pickup, two on the boss, one on the
        // isolated caster and one free. Release assignments as each guard dies.
        size_t i = it - s->healers.begin();
        bool hunter = s->Actor(bot,Hunter) != nullptr;
        bool shaman = s->Actor(bot,Shaman) != nullptr;
        if (i < std::size(HealerPosts))
        {
            Duty duty = HealerPosts[i];
            if (i == 5 && !shaman) duty = Main;
            if ((duty != Pair || hunter || shaman) && (duty != Caster || s->Actor(bot,Priest)))
                tank = s->Tank(bot,duty);
        }
        pressure = dedicated = tank != nullptr;
        return true;
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& out)
    {
        auto s = Active(bot);
        if (!s) return false;
        unsigned id = bot->GetGUIDLow();
        if (id == s->tank[Pair])
        {
            for (unsigned entry : {Shaman,Hunter})
                if (auto* c = s->Actor(bot,entry)) out.push_back(c);
            if (auto* c = s->Live(bot,s->pet)) out.push_back(c);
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
        else if (id == s->tank[Main]) out.push_back(s->Actor(bot,Boss));
        else return false;
        return true;
    }

    Unit* Focus(Player* bot, bool melee)
    {
        auto s = Active(bot);
        if (!s) return nullptr;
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
        for (unsigned next : Order)
            if (auto* c = s->Actor(bot,next)) return target == c;
        return true;
    }

    bool Collecting(Player* bot)
    {
        auto s = Active(bot);
        return s && bot->GetGUIDLow() == s->tank[Pair] && (s->Actor(bot,Shaman) || s->Actor(bot,Hunter));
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
            Player* pair = s->Tank(bot,Pair);
            Creature* guard = it == s->hunters.end() ? nullptr : s->Actor(bot,it->second);
            if (pair && guard && guard->IsInCombat() && !guard->IsIgnoringMisdirection()
                && (guard->GetVictim() != pair || guard->getThreatManager().getThreat(pair) < 1500.f))
            {
                bool const armed = bot->HasAura(34477);
                bool const ready = !armed && bot->IsSpellReady(34477);
                bool const inCastRange = bot->IsWithinDistInMap(pair,30.f);
                bool const inShotRange = bot->IsWithinDistInMap(guard,35.f);
                // The ordinary damage rotation waits for threat and cannot
                // close the distance for the very shots that establish it.
                if (ready && inCastRange && !bot->HasGCD(nullptr) && bot->IsWithinLOSInMap(pair)
                    && ai->CastSpell(34477,pair,nullptr,false)) return true;
                if (armed && inShotRange && misdirection::Shoot(ai,pair,guard)) return true;
                if ((armed || ready) && (!inShotRange || (ready && !inCastRange))
                    && ai->CanMove() && !ai->IsJumping() && !bot->IsNonMeleeSpellCasted(false))
                {
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    botmove::Reserve(bot,MovementOwner::BossMechanic);
                    if (!inShotRange ? botmove::MoveTo(bot,guard,30.f) : botmove::MoveTo(bot,pair,25.f))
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
        if (tank)
        {
            unsigned id = bot->GetGUIDLow();
            Duty duty = id == s->tank[Main] ? Main : id == s->tank[Pair] ? Pair : Caster;
            if (id != s->tank[duty]) return false;
            // Let the paladin catch both guards before separating the boss.
            if (duty == Main)
                for (unsigned entry : {Shaman,Hunter})
                    if (auto* guard = s->Actor(bot,entry))
                        if (guard->GetVictim() != s->Tank(bot,Pair)) return false;
            Creature* c = s->Actor(bot,duty == Main ? Boss : duty == Pair ? Shaman : Priest);
            Creature* hunter = duty == Pair ? s->Actor(bot,Hunter) : nullptr;
            if (hunter && hunter->GetVictim() != bot) return false;
            if (!c) c = hunter;
            if (!c || c->GetVictim() != bot || c->getThreatManager().getThreat(bot) < 500.f) return false;
            auto const& p = Posts[duty];
            return !partypos::ReachedPoint2d(bot,p.x,p.y,4.f) && move(p);
        }
        if (Creature* cyclone = s->Live(bot,s->cyclone))
        {
            float angle = cyclone->GetAngle(bot);
            if (bot->IsWithinDistInMap(cyclone,6.f))
                return move({cyclone->GetPositionX()+10.f*std::cos(angle),
                    cyclone->GetPositionY()+10.f*std::sin(angle),bot->GetPositionZ()});
        }
        // Move into shared healing and interrupt range after contact. Never
        // send a healer back through the cyclone just to recover a slot.
        if (PlayerbotAI::IsHeal(bot) && !bot->IsNonMeleeSpellCasted(false)
            && !partypos::ReachedPoint2d(bot,480.f,-552.f,16.f))
            return move({480,-552,-7.55f});
        return false;
    }
}
