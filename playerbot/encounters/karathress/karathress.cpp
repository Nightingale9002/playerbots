#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/BotMovement.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/actions/PullActions.h"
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
#include "playerbot/EncounterPullCountdown.h"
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
        // The main tank opens from the slope, then brings Karathress and
        // Sharkkis onto the right platform. The other two tanks start at home.
        constexpr spread::Point Launch = {489,-550,-7.61f};
        constexpr spread::Point Posts[] = {{491,-580,-7.14f}, {510,-553,-7.15f}, {488,-504,-13.16f}};
        constexpr spread::Point Sidestep[] = {{496,-588,-7.14f}, {505,-545,-8.86f}, {479,-509,-13.16f}};
        constexpr spread::Point Regroup = {496,-560,-7.14f};
        constexpr spread::Point PriestShot = {490,-547,-8.52f};
        constexpr unsigned Redirects[] = {Priest,Shaman,Hunter};
        constexpr spread::Point ShotSites[] = {
            {490,-528,-13.16f}, {493,-544,-9.37f}, {491,-546,-8.81f}
        };
        // Same order as HealerPosts. Only the isolated healer follows Caribdis.
        constexpr spread::Point HealingSites[] = {
            {507,-563,-7.14f}, {498,-572,-7.14f}, {492,-521,-13.16f},
            {504,-563,-7.14f}, {498,-563,-7.14f}, {501,-575,-7.14f}, {507,-575,-7.14f}
        };
        // Stay outside the 45 yd volley while covering both Spitfire origins.
        constexpr spread::Point RangedSites[] = {
            {498,-566,-7.14f}, {498,-569,-7.14f}, {498,-575,-7.14f}, {501,-563,-7.14f},
            {501,-566,-7.14f}, {501,-569,-7.14f}, {501,-572,-7.14f}, {504,-566,-7.14f},
            {504,-569,-7.14f}, {504,-572,-7.14f}, {504,-575,-7.14f}, {507,-566,-7.14f},
            {507,-569,-7.14f}, {507,-572,-7.14f}, {510,-568,-7.14f}
        };
    }

    struct State
    {
        std::map<unsigned, ObjectGuid> actors;
        unsigned tank[3]{};
        std::vector<unsigned> reserves;
        std::vector<unsigned> healers;
        std::map<unsigned,unsigned> hunters;
        std::map<unsigned,unsigned> ranged;
        unsigned kicker = 0;
        ObjectGuid fire, pet, cyclone;
        uint32 checked = 0;
        uint32 engagedAt = 0;
        bool received[3]{};
        // 引用的公共倒数终点：倒数中/刚结束时仍视为本场开怪流程。
        uint32 redirectEnd = 0;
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
            return p && p->IsAlive() && p->IsInWorld() && !p->HasCharmer()
                && !p->IsBeingTeleported() && p->GetGroup() == bot->GetGroup() ? p : nullptr;
        }

        // Share a single live assignment with target selection, posts and healing.
        // Never take a tank away from a living guard, or reclaim a filled post on resurrection.
        void CoverVacancies(Player* bot)
        {
            for (Duty duty : {Main, Storm, Caster})
            {
                if (Tank(bot,duty) || !Actor(bot,duty == Main ? Boss : duty == Storm ? Shaman : Priest)) continue;
                for (unsigned id : reserves)
                {
                    if (id == tank[Main] || (id == tank[Storm] && Actor(bot,Shaman))
                        || (id == tank[Caster] && Actor(bot,Priest))) continue;
                    Player* p = bot->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,id));
                    if (!p || !p->IsAlive() || !p->IsInWorld() || p->GetGroup() != bot->GetGroup()
                        || p->HasCharmer() || p->IsBeingTeleported() || !p->GetPlayerbotAI()
                        || p->isRealPlayer() || !PlayerbotAI::IsTank(p)) continue;
                    if (tank[Storm] == id) tank[Storm] = 0;
                    if (tank[Caster] == id) tank[Caster] = 0;
                    tank[duty] = id;
                    received[duty] = false;
                    break;
                }
            }
        }

        // Cache only the summoned identities. Victims, threat and kill order are live.
        void Observe(Player* bot, Creature* boss)
        {
            uint32 now = WorldTimer::getMSTime();
            if (!engagedAt) engagedAt = now;
            if (checked && WorldTimer::getMSTimeDiff(checked,now) < 200) return;
            checked = now;
            if (boss->IsInCombat()) CoverVacancies(bot);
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
        for (auto const& r : roster)
            if (r.member.tank && !r.human) s->reserves.push_back(r.member.guid);
        // Keep chain heals and the holy priest available for Water Bolt Volley.
        for (bool raid : {false,true})
            for (auto const& r : roster)
            {
                if (!r.member.healer) continue;
                bool const groupHealer = r.member.classId == CLASS_SHAMAN
                    || (r.member.classId == CLASS_PRIEST && r.talents[1] > r.talents[0]);
                if (groupHealer == raid) s->healers.push_back(r.member.guid);
            }
        unsigned shot = 0;
        for (auto const& r : roster)
            if (!r.human && r.member.classId == CLASS_HUNTER)
            {
                s->ranged.emplace(r.member.guid,shot);
                s->hunters[r.member.guid] = Redirects[shot++ % std::size(Redirects)];
            }
        for (auto const& r : roster)
        {
            if (r.human || r.member.tank || r.member.healer || r.member.classId == CLASS_HUNTER) continue;
            if (r.member.classId == CLASS_ROGUE && !s->kicker) s->kicker = r.member.guid;
            if (r.member.classId != CLASS_ROGUE && r.member.classId != CLASS_WARRIOR)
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
                uint32 const endsAt = encounterpull::EndsAt(bot);
                bool const counting = encounterpull::Active(bot);
                bool const justFinished = s->redirectEnd && endsAt == s->redirectEnd && !counting;
                if (!engaged && !counting && !justFinished) return {};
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
        if (guid == s.tank[Storm]) return "右上接萨满，与主坦分开。";
        if (guid == s.tank[Caster]) return "左下远拉卡莉蒂丝，远离大团。";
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

    namespace
    {
        spread::Point const* OpeningPost(Player* bot)
        {
            if (!bot || bot->GetMapId()!=Map || bot->isRealPlayer() || bot->IsInCombat()) return nullptr;
            auto s = encountergroup::CouncilState(bot);
            Creature* boss = s ? s->Actor(bot,Boss) : nullptr;
            if (!boss || boss->IsInCombat() || s->engagedAt) return nullptr;
            unsigned const id = bot->GetGUIDLow();
            if (id == s->tank[Main]) return &Launch;
            if (id == s->tank[Storm]) return &Posts[Storm];
            if (id == s->tank[Caster]) return &Posts[Caster];
            auto healer = std::find(s->healers.begin(),s->healers.end(),id);
            size_t const i = healer - s->healers.begin();
            if (healer != s->healers.end() && i < std::size(HealingSites)) return &HealingSites[i];
            auto r = s->ranged.find(id);
            if (r == s->ranged.end()) return nullptr;
            if (s->hunters.count(id)) return &ShotSites[r->second % std::size(ShotSites)];
            return r->second < std::size(RangedSites) ? &RangedSites[r->second] : nullptr;
        }
    }

    bool HasPrepullPost(Player* bot) { return OpeningPost(bot) != nullptr; }

    bool ReadyForCheck(Player* bot, bool move)
    {
        auto const* p = OpeningPost(bot);
        if (!p || partypos::ReachedPoint2d(bot,p->x,p->y,botmove::MoveOptions{}.tolerance)) return true;
        auto* ai = bot->GetPlayerbotAI();
        if (!move || !ai || !ai->CanMove() || ai->IsJumping() || !movementplanning::Frame::Allowed()
            || bot->IsNonMeleeSpellCasted(false,false,true)) return false;
        auto& motion = *bot->GetMotionMaster();
        if (motion.OwnsBotMovement(MovementOwner::BossMechanic) && !bot->movespline->Finalized()) return false;
        MotionMaster::MovementScope scope(motion,MovementOwner::BossMechanic);
        botmove::MoveTo(bot,p->x,p->y,p->z);
        return false;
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

    bool CanAssist(Player* bot, Unit* target)
    {
        if (!bot || bot->GetMapId() != Map || (target && target->GetEntry() != Boss)) return false;
        auto s = Active(bot);
        if (!s) return false;
        unsigned const id = bot->GetGUIDLow();
        if (id == s->tank[Storm])
        {
            if (s->Actor(bot,Shaman)) return false;
        }
        else if (id != s->tank[Caster] || s->Actor(bot,Priest)) return false;
        if (!target) return true;

        Creature* boss = s->Actor(bot,Boss);
        Player* main = s->Tank(bot,Main);
        if (!main || target != boss || boss->GetVictim() != main) return false;
        float const threat = boss->getThreatManager().getThreat(main);
        return threat > 0 && boss->getThreatManager().getThreat(bot) < AttackAction::ThreatCeiling(bot,threat);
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
        if (out.empty())
            if (Creature* boss = s->Actor(bot,Boss); boss && CanAssist(bot,boss))
                out.push_back(boss);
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
        if (PlayerbotAI::IsTank(bot)) return Owner(bot,target) == bot || CanAssist(bot,target);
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
            bool const counting = encounterpull::Active(bot);
            uint32 const endsAt = encounterpull::EndsAt(bot);
            if (receiver && guard && counting && !guard->IsInCombat())
                s->redirectEnd = endsAt;
            bool const justFinished = s->redirectEnd && endsAt == s->redirectEnd && !counting;
            bool const opening = receiver && guard && !guard->IsInCombat() && (counting || justFinished);
            bool const fight = receiver && guard && guard->IsInCombat() && !guard->IsIgnoringMisdirection()
                && (guard->GetVictim() != receiver || guard->getThreatManager().getThreat(receiver) < 1500.f);
            if (opening || fight)
            {
                bool const armed = bot->HasAura(34477);
                bool const ready = !armed && bot->IsSpellReady(34477);
                bool const inCastRange = bot->IsWithinDistInMap(receiver,30.f) && bot->IsWithinLOSInMap(receiver);
                bool const inShotRange = bot->IsWithinDistInMap(guard,35.f) && bot->IsWithinLOSInMap(guard,true);
                bool const canMove = ai->CanMove() && !ai->IsJumping() && !bot->IsNonMeleeSpellCasted(false);
                auto moveForShot = [&]() -> bool
                {
                    if (!canMove) return false;
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    botmove::Reserve(bot,MovementOwner::BossMechanic);
                    // Arm on the lower floor, then step onto the slope for a clear shot.
                    if (it->second == Priest && !partypos::ReachedPoint2d(bot,PriestShot.x,PriestShot.y,botmove::MoveOptions{}.tolerance))
                        return botmove::MoveTo(bot,PriestShot.x,PriestShot.y,PriestShot.z);
                    return botmove::MoveTo(bot,guard,25.f);
                };
                if (counting)
                {
                    // [2026-12-24 站长口径] 倒数一开始就提前误导并跑位；
                    // 倒数结束前只准备，不出手。只要在施法/射击范围内即可，
                    // 不要求先跑到大团站位。
                    if (ready)
                    {
                        if (!inCastRange)
                        {
                            if (canMove)
                            {
                                MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                                botmove::Reserve(bot,MovementOwner::BossMechanic);
                                botmove::MoveTo(bot,receiver,25.f);
                            }
                            return true;
                        }
                        if (bot->HasGCD(nullptr)) return true;
                        if (ai->CastSpell(34477,receiver,nullptr,false)) return true;
                    }
                    if (armed && !inShotRange) moveForShot();
                    return true;
                }
                // The ordinary damage rotation waits for threat and cannot
                // close the distance for the very shots that establish it.
                if (ready && inCastRange)
                {
                    if (bot->HasGCD(nullptr)) return true;
                    if (ai->CastSpell(34477,receiver,nullptr,false)) return true;
                }
                // Pre-arm the other redirects, but let the outer guard engage first.
                if (opening && it->second != Hunter)
                    if (Creature* outer = s->Actor(bot,Hunter); outer && !outer->IsInCombat())
                        if (Player* main = s->Tank(bot,Main); main && main->GetPlayerbotAI())
                            if (auto* pull = PullStrategy::Get(main->GetPlayerbotAI());
                                pull && pull->HasPendingManualPull() && pull->IsPlayerRangedPullTarget(outer))
                                return true;
                bool const redirected = armed && bot->getHostileRefManager().GetThreatRedirectionTarget() == receiver;
                if (redirected && inShotRange && (bot->HasGCD(nullptr) || misdirection::Shoot(ai,receiver,guard))) return true;
                if ((redirected && !inShotRange) || (ready && !inCastRange))
                {
                    if (ready && !inCastRange)
                    {
                        if (!canMove) return true;
                        MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                        botmove::Reserve(bot,MovementOwner::BossMechanic);
                        botmove::MoveTo(bot,receiver,25.f);
                        return true;
                    }
                    if (canMove && moveForShot()) return true;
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
            if (!c) return false;
            if (!s->received[duty])
            {
                auto const& post = Posts[duty];
                bool const mine = c->GetVictim() == bot;
                bool const contact = bot->CanReachWithMeleeAttack(c);
                // Let a redirected guard run to its tank. Release ordinary
                // rescue if the shot missed, a caster stopped, or aggro changed.
                bool const opening = WorldTimer::getMSTimeDiff(s->engagedAt,WorldTimer::getMSTime()) < 5000;
                if (duty == Main && mine)
                {
                    if (auto* pull = PullStrategy::Get(ai); pull && pull->HasPullStarted()
                        && !pull->IsPlayerPullback() && (pull->GetTarget() == c
                            || (pull->GetTarget() && pull->GetTarget() == s->Actor(bot,Hunter)
                                && pull->GetTarget()->IsInCombat())))
                    {
                        Event event("Karathress ranged pickup");
                        PullEndAction finish(ai);
                        finish.Execute(event);
                    }
                    if (!partypos::ReachedPoint2d(bot,post.x,post.y,botmove::MoveOptions{}.tolerance))
                        return move(post);
                }
                if (!contact && (opening || (mine && c->IsMoving())))
                {
                    botmove::Hold(bot,MovementOwner::BossMechanic);
                    botmove::Face(bot,c);
                    return true;
                }
                s->received[duty] = true;
            }
            if (c->GetVictim() != bot || c->getThreatManager().getThreat(bot) < 500.f) return false;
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
            auto const& site = i == 2 && !split ? Regroup : HealingSites[i];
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
