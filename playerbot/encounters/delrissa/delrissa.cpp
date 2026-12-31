#include "playerbot/FrostRescue.h"
#include "Spells/SpellAuras.h"
#include "playerbot/EncounterCombat.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include <iterator>
#include <string_view>
#include "playerbot/strategy/DpsFsm.h"
// Migrated from playerbot/DelrissaTactics.h + DelrissaControlPolicy.h (file-architecture move only).
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/strategy/generic/PullStrategy.h"

namespace ai::delrissa {

// Each of the eight possible companions has a unique entry in the instance.
static constexpr uint32 Priority[] = {Boss,24553,24557,24559,24558,24561,24555,24556,24554};

// Control only. Priority also governs focus selection and must stay independent.
static int MeleeControlPriority(uint32 entry)
{
    switch (entry)
    {
        case 24554: return 20; // Eramas
        case 24557: return 18; // Kagani
        case 24559: return 17; // Salaris
        default: return 0;
    }
}

// Local clearance only. Do not keep running from an equally fast pursuer
// at the expense of the next heal or control cast.
bool PursuitClearance(Player* bot, Unit* enemy, bool continuing)
{
    if (bot->GetMapId() != MapId || !MeleeControlPriority(enemy->GetEntry())
        || enemy->hasUnitState(UNIT_STAT_ISOLATED) || partycontrol::HasLongControl(enemy)) return false;
    if (enemy->HasAuraType(SPELL_AURA_MOD_ROOT)) return true;
    return enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)
        && (continuing || enemy->GetSpeed(MOVE_RUN) < bot->GetSpeed(MOVE_RUN));
}

int Rank(uint32 entry) {
        for (unsigned i=0; i<std::size(Priority); ++i) if (Priority[i]==entry) return int(i);
        return -1;
    }

bool Member(Player* member, Player* bot) {
        return member && member->IsAlive() && member->IsInWorld() && !member->IsBeingTeleported()
            && member->IsInMap(bot) && member->GetGroup()==bot->GetGroup();
    }

Creature* Leader(Unit* actor) {
        if (actor && actor->GetTypeId()==TYPEID_UNIT && actor->GetMapId()==MapId && actor->GetEntry()==Sliver)
        {
            Creature* hunter=actor->GetMap()->GetCreature(actor->GetSpawnerGuid());
            if (!hunter || hunter->GetEntry()!=Garaxxas) return nullptr;
            actor=hunter;
        }
        if (!actor || actor->GetTypeId()!=TYPEID_UNIT || actor->GetMapId()!=MapId || Rank(actor->GetEntry())<0)
            return nullptr;
        if (actor->GetEntry()==Boss) return static_cast<Creature*>(actor);
        Creature* boss=actor->GetMap()->GetCreature(actor->GetSpawnerGuid());
        return boss && boss->GetEntry()==Boss ? boss : nullptr;
    }

bool RandomThreat(Unit* actor) {
        Creature* boss=Leader(actor);
        return boss && boss->IsAlive() && actor->IsAlive() && actor->IsInCombat();
    }

bool Attackable(Creature* actor) {
        return actor && actor->IsInWorld() && actor->IsAlive() && !actor->HasAura(FakeDeath)
            && !actor->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_UNINTERACTIBLE|UNIT_FLAG_IMMUNE_TO_PLAYER)
            && !actor->HasAuraType(SPELL_AURA_SCHOOL_IMMUNITY)
            && !actor->HasAuraType(SPELL_AURA_DAMAGE_IMMUNITY);
    }

uint32 Known(Player* player, char const* name) {
        PlayerbotAI* ai=player->GetPlayerbotAI();
        if (!ai) return 0;
        uint32 id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
        for(uint32 next=id?sSpellMgr.GetNextSpellInChain(id):0;next;next=sSpellMgr.GetNextSpellInChain(next))
            if(player->HasSpell(next)) id=next;
        return id && player->HasSpell(id) ? id : 0;
    }

bool ControlEffect(SpellEntry const* spell, uint32 index) {
        if (spell->Effect[index]!=SPELL_EFFECT_APPLY_AURA) return false;
        switch(spell->EffectApplyAuraName[index])
        {
            case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR:
            case SPELL_AURA_MOD_STUN: case SPELL_AURA_MOD_PACIFY_SILENCE:
            case SPELL_AURA_SCHOOL_IMMUNITY: return true; // Banish
            default: return false;
        }
    }

bool Eligible(Slot const& slot, Creature* actor) {
        auto const ignore=PossibleAttackTargetsValue::IgnoreModeOf(actor);
        if(!targetpolicy::Allows(ignore,PlayerbotAI::IsTank(slot.owner))
            && !(PossibleAttackTargetsValue::ProtectStar(actor,slot.owner) && !targetpolicy::IgnoresAll(ignore))) return false;
        SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(slot.spell);
        if (!spell || (spell->TargetCreatureType && !(spell->TargetCreatureType & actor->GetCreatureTypeMask()))) return false;
        if (actor->HasAura(slot.spell)) return true; // Banish itself makes the target immune.
        if (!Attackable(actor) || actor->IsImmuneToSpell(spell,false,0,slot.owner)) return false;
        bool effect=false;
        for (uint32 i=0;i<MAX_EFFECT_INDEX;++i)
            if (ControlEffect(spell,i) && !actor->IsImmuneToSpellEffect(spell,SpellEffectIndex(i),false)) effect=true;
        if (!effect) return false;
        // Avoid reserving a long cooldown which cannot currently establish control.
        // GCD must not release the reservation between the cast and aura landing.
        if (slot.owner->IsSpellOnPermanentCooldown(*spell)
            || slot.owner->GetSpellCooldownLeftMs(*spell)>0) return false;
        return !actor->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE);
    }

// Break ties between otherwise interchangeable assignments. Keep renewable
// control on Apoko and reserve Blind for the rogue closing on our back line.
static int PairBias(uint32 entry, std::string_view spell)
{
    if (entry==24554 && spell=="polymorph") return 1;
    if (entry==24553 && (spell=="polymorph" || spell=="fear")) return 4;
    if (entry==24557 && spell=="blind") return 2;
    return 0;
}

static bool OpeningRequested(Player* bot, Creature* boss)
{
    if (!bot->GetGroup() || !boss->IsAlive() || boss->IsInCombat()) return false;
    for (GroupReference* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
    {
        Player* tank=ref->getSource();
        if (!Member(tank,bot) || tank->IsInCombat()) continue;
        if (tank->isRealPlayer())
        {
            // A selection or skull is not permission to pull. Mirror a live hostile
            // cast only; instant and melee openings use the combat path.
            if (tank->GetGroup()->GetMainTankGuid()!=tank->GetObjectGuid()
                && !PlayerbotAI::IsTank(tank,false)) continue;
            Spell* cast=partycontrol::ActiveCast(tank);
            if (!cast || cast->getState()!=SPELL_STATE_CASTING || !cast->GetCastedTime()
                || cast->m_targets.getUnitTargetGuid()!=boss->GetObjectGuid()
                || IsPositiveSpell(cast->m_spellInfo,tank,boss)) continue;
            return true;
        }
        if (!tank->GetPlayerbotAI() || !PlayerbotAI::IsTank(tank)) continue;
        PullStrategy* pull=PullStrategy::Get(tank->GetPlayerbotAI());
        if (!pull || !pull->IsPullPendingToStart() || pull->IsPlayerPullback()
            || pull->GetTarget()!=boss || pull->GetManualPullFailure()) continue;
        // The close-pull approach distance can be shorter than the opener's real range.
        float range=0.0f;
        if (!tank->GetPlayerbotAI()->GetSpellRange(pull->GetSpellName(), &range, nullptr, boss))
            range=pull->GetRange();
        if (tank->IsWithinDistInMap(boss,range) && tank->IsWithinLOSInMap(boss,true))
            return true;
    }
    return false;
}

Plan Build(Player* bot, Plan const& previous) {
        Plan plan;
        auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
        Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Boss,true) : nullptr;
        if (!boss || !boss->IsInWorld() || !boss->IsAlive() || !boss->IsInMap(bot)
            || !bot->IsWithinDistInMap(boss,120.0f)) return plan;
        plan.boss=boss->GetObjectGuid();
        std::vector<Creature*> actors{boss};
        for (uint32 entry : Priority)
        {
            if (entry==Boss) continue;
            Creature* c=instance->GetSingleCreatureFromStorage(entry,true);
            if(c && c->IsInWorld() && c->IsAlive() && c->IsInMap(bot) && c->GetSpawnerGuid()==plan.boss)
                actors.push_back(c);
        }
        // Use instance storage and verify the hunter -> priestess chain.
        if (Creature* pet=instance->GetSingleCreatureFromStorage(Sliver,true);
            pet && pet->IsInWorld() && pet->IsAlive() && pet->IsInMap(bot) && Leader(pet)==boss)
            actors.push_back(pet);
        for(Creature* c:actors)
        {
            plan.actors.push_back(c->GetObjectGuid());
            if (!c->IsInCombat()) continue;
            for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* member=ref->getSource();
                if(Member(member,bot) && (c->GetVictim()==member || c->getThreatManager().getThreat(member)>0))
                    plan.active=true;
            }
        }
        // A pending tank pull may prepare CC without enabling focus or auto attacks.
        plan.opening=!plan.active && OpeningRequested(bot,boss);
        if (!plan.active && !plan.opening) return plan;
        Creature* focus=nullptr;
        if(Unit* mark=bot->GetMap()->GetUnit(bot->GetGroup()->GetTargetIcon(7)))
            for(Creature* c:actors)
                if(c==mark && Attackable(c) && PossibleAttackTargetsValue::IsPlayerSkullMarked(c,bot)
                    && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c),false)) focus=c;
        if(!focus && Attackable(boss) && !PossibleAttackTargetsValue::ProtectStar(boss,bot)
            && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(boss),false)) focus=boss;
        if(!focus)
        {
            // Keep a released companion until it dies. The other controls stay up.
            for(Creature* c:actors)
                if(c->GetObjectGuid()==previous.focus && Attackable(c)
                    && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c),false)
                    && !PossibleAttackTargetsValue::ProtectStar(c,bot)) focus=c;
            // After the priestess, prefer a free pet to releasing a controlled companion.
            if(!focus)
                for(Creature* c:actors)
                    if(Attackable(c) && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c),false)
                        && !PossibleAttackTargetsValue::ProtectStar(c,bot)
                        && !c->IsCrowdControlled())
                    {
                        if (!focus) focus=c;
                        if (c->GetEntry()==Sliver && std::none_of(previous.controls.begin(),previous.controls.end(),
                            [c](Task const& task){ return task.target==c->GetObjectGuid(); })) focus=c;
                    }
            if(!focus)
                for(Creature* c:actors)
                    if(Attackable(c) && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c),false)
                        && !PossibleAttackTargetsValue::ProtectStar(c,bot)) {focus=c;break;}
            // A final banished companion must be released from upkeep as well.
            // Its native immunity expires normally; never remove the aura by script.
            if(!focus)
                for(Creature* c:actors)
                    if(c!=boss && !c->HasAura(FakeDeath)
                        && targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c),false)
                        && !PossibleAttackTargetsValue::ProtectStar(c,bot)) {focus=c;break;}
        }
        if(focus) plan.focus=focus->GetObjectGuid();
        std::vector<Slot> slots;
        for(GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
        {
            Player* member=ref->getSource();
            if(!Member(member,bot) || member->isRealPlayer() || !member->GetPlayerbotAI()) continue;
            struct Choice { char const* name; int quality; };
            static Choice const choices[]={{"polymorph",100},{"fear",90},{"banish",100},
                {"hibernate",100},{"shackle undead",100},{"repentance",50},{"blind",45},
                {"hammer of justice",15}};
            for(auto const& choice:choices)
                if(uint32 id=Known(member,choice.name); id && !(std::string_view(choice.name)=="hibernate" && PlayerbotAI::IsTank(member)))
                    slots.push_back({member,id,choice.name,choice.quality-(PlayerbotAI::IsHeal(member)?5:0)});
        }
        std::array<std::vector<ControlEdge>,MaxControls> edges;
        std::vector<Creature*> targets;
        for(Creature* c:actors)
            if(c!=boss && c!=focus && !targetpolicy::IgnoresAll(PossibleAttackTargetsValue::IgnoreModeOf(c))
                && targets.size()<MaxControls) targets.push_back(c);
        for(unsigned t=0;t<targets.size();++t)
            for(unsigned s=0;s<slots.size();++s)
                if(Eligible(slots[s],targets[t]))
                {
                    uint32 const entry=targets[t]->GetEntry();
                    int const melee = MeleeControlPriority(entry);
                    int quality=slots[s].quality+(melee ? melee : (entry==Sliver ? 0 : 9-Rank(entry)));
                    if(PossibleAttackTargetsValue::IsCcMarked(targets[t],bot)) quality+=100;
                    for(Task const& task:previous.controls)
                        if(task.owner==slots[s].owner->GetObjectGuid() && task.target==targets[t]->GetObjectGuid()
                            && task.spell==slots[s].spell) quality+=20;
                    // The total pair bonus is at most seven, below one original point.
                    edges[t].push_back({s,quality*8+PairBias(entry,slots[s].name)});
                }
        auto const assignment=MatchControls(edges,unsigned(slots.size()));
        for(unsigned t=0;t<targets.size();++t)
            if(assignment[t]>=0)
            {
                Slot const& slot=slots[assignment[t]];
                plan.controls.push_back({slot.owner->GetObjectGuid(),targets[t]->GetObjectGuid(),slot.spell,slot.name});
            }
        return plan;
    }

Plan Current(Player* bot) {
        if(!bot || !bot->IsInWorld() || !bot->GetMap() || bot->GetMapId()!=MapId || !bot->GetGroup()) return {};
        struct State { uint32 at=0, logged=0; Plan plan; };
        static std::mutex mutex;
        static std::map<std::pair<uint32,uint32>,State> states;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now=WorldTimer::getMSTime();
        for(auto it=states.begin();it!=states.end();)
            if(WorldTimer::getMSTimeDiff(it->second.at,now)>120000) it=states.erase(it);
            else ++it;
        auto const key=std::make_pair(bot->GetInstanceId(),bot->GetGroup()->GetId());
        State& state=states[key];
        Creature* openingBoss=state.plan.opening ? bot->GetMap()->GetCreature(state.plan.boss) : nullptr;
        if(!state.at || (openingBoss && openingBoss->IsInCombat()) || WorldTimer::getMSTimeDiff(state.at,now)>=250)
        {
            state.plan=Build(bot,state.plan); state.at=now?now:1;
            if(std::getenv("BOT_KARA_AUDIT") && state.plan.active
                && (!state.logged || WorldTimer::getMSTimeDiff(state.logged,now)>=2000))
            {
                state.logged=now?now:1;
                unsigned controlled=0;
                for(auto const& guid:state.plan.actors)
                    if(Creature* c=bot->GetMap()->GetCreature(guid))
                        if(c->GetEntry()!=Boss && c->IsCrowdControlled()) ++controlled;
                sLog.outError("[DELRISSA] tick=%u inst=%u group=%u focus=%u assigned=%u controlled=%u actors=%u",
                    now,bot->GetInstanceId(),bot->GetGroup()->GetId(),state.plan.focus.GetEntry(),
                    unsigned(state.plan.controls.size()),controlled,unsigned(state.plan.actors.size()));
                for(Task const& task:state.plan.controls)
                    sLog.outError("[DELRISSA-CONTROL] inst=%u owner=%u target=%u spell=%u",
                        bot->GetInstanceId(),task.owner.GetCounter(),task.target.GetEntry(),task.spell);
            }
            if(!state.plan.active) {Plan result=state.plan;states.erase(key);return result;}
        }
        return state.plan;
    }

bool TryFrostTrap(PlayerbotAI* ai, Plan const& plan)
{
    Player* bot = ai->GetBot();
    constexpr uint32 frostTrap = 13809;
    if ((!plan.opening && !plan.active) || bot->getClass() != CLASS_HUNTER
        || bot->isRealPlayer() || !bot->HasSpell(frostTrap) || bot->GetGameObject(frostTrap)
        || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
    SpellEntry const* trap = sSpellTemplate.LookupEntry<SpellEntry>(frostTrap);
    if (!trap || !bot->IsSpellReady(*trap)) return false;

    // Place at the back line. Never run into the pack or replace a freezing trap.
    for (uint32 id : {1499u, 14310u, 14311u})
        if (bot->GetGameObject(id)) return false;
    unsigned melee = 0;
    bool pursued = false;
    for (ObjectGuid const& guid : plan.actors)
    {
        Unit* enemy = bot->GetMap()->GetUnit(guid);
        if (!enemy || !enemy->IsAlive()) continue;
        if (plan.opening && bot->IsWithinDistInMap(enemy, 12.f)) return false;
        if (!MeleeControlPriority(enemy->GetEntry())) continue;
        ++melee;
        if (!plan.active || partycontrol::HasLongControl(enemy) || enemy->HasAura(13810)) continue;
        Unit* target = enemy->GetVictim();
        if (!target || target->GetTypeId() != TYPEID_PLAYER) continue;
        Player* victim = static_cast<Player*>(target);
        if (Member(victim, bot) && !PlayerbotAI::IsTank(victim) && !ai->IsMelee(victim)
            && bot->IsWithinDistInMap(victim, 10.f) && enemy->IsWithinDistInMap(victim, 20.f))
            pursued = true;
    }
    // Only the confirmed tank opener permits preplacement. The native slow
    // deals no damage; PursuitClearance handles escape once the aura lands.
    if (!(plan.opening && melee >= 2) && !pursued) return false;
    if (!ai->CanCastSpell(frostTrap, bot, 0) || !ai->CastSpell(frostTrap, bot)) return false;
    if (sPlayerbotAIConfig.simMode)
        sLog.outError("[DELRISSA-TRAP] inst=%u owner=%u opening=%u melee=%u pursued=%u",
            bot->GetInstanceId(), bot->GetGUIDLow(), unsigned(plan.opening), melee, unsigned(pursued));
    return true;
}

// A reservation is not an aura. Once the control lands or its cast
// is pending, do not risk a direct hit arriving after the long control.
bool CanCoverControl(Player* bot, Unit* target)
{
    return bot->GetMapId() == MapId && bot->IsInCombat() && target
        && MeleeControlPriority(target->GetEntry())
        && partycontrol::executiondetail::NeedsRescue(bot, target)
        && !target->HasBreakableByDamageCrowdControlAura()
        && !partycontrol::HasLongControl(target)
        && !partycontrol::PendingLongControl(bot, nullptr, target);
}

bool Reserved(Player* bot, Unit* target) {
        if(!target || !Leader(target)) return false;
        Plan const plan=Current(bot);
        for(Task const& task:plan.controls) if(task.target==target->GetObjectGuid()) return true;
        return false;
    }

bool ReleasedFocus(Player* bot, Unit* target) {
        Creature* boss=Leader(target);
        if(!boss || !boss->HasAura(FakeDeath) || target==boss) return false;
        Plan const plan=Current(bot);
        return plan.active && plan.focus==target->GetObjectGuid();
    }

bool AllowsDamage(Player* bot, Unit* target) {
        if(!target || !Leader(target)) return true;
        Plan const plan=Current(bot);
        if(!plan.active) return true;
        if(!Attackable(static_cast<Creature*>(target))) return false;
        for(Task const& task:plan.controls) if(task.target==target->GetObjectGuid()) return false;
        if(target->GetObjectGuid()!=plan.focus && target->IsCrowdControlled()) return false;
        return PlayerbotAI::IsTank(bot) || target->GetObjectGuid()==plan.focus;
    }

bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target) {
        if(caster!=bot || !spell || !target) return false;
        Creature* boss=Leader(target);
        if (!boss) return false;
        auto const plan=Current(bot);
        for(Task const& task:plan.controls)
            if(task.owner==bot->GetObjectGuid() && task.target==target->GetObjectGuid() && task.spell==spell->Id)
                // Never trust a cached pre-pull assignment after the tank cancels.
                // A sibling can enter combat first when multiple openers resolve
                // in one update. Build verified party aggro on that companion.
                return plan.active || boss->IsInCombat() || target->IsInCombat()
                    || (plan.opening && OpeningRequested(bot,boss));
        return false;
    }



} // ai::delrissa

namespace ai::delrissa
{
    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto const plan = delrissa::Current(bot);
        if (!plan.active) return false;
        Unit* target = bot->GetMap()->GetUnit(plan.focus);
        if (!target || PlayerbotAI::IsHeal(bot)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return true;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            dpsfsm::SuspendOffense(bot);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, ai->IsMelee(bot));
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(
                previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }
}

namespace ai::encountercombat
{
    ControlResult AssignedControls(Player* bot, std::vector<partycontrol::ControlTask>& tasks,
        std::function<bool(Unit*)> const& interrupt)
    {
        auto plan = delrissa::Current(bot);
        if (!plan.active) return ControlResult::Inactive;
        // Share one ready interrupter for a visible heal without spending reserved CC.
        for (auto const& guid : plan.actors)
        {
            Unit* target = bot->GetMap()->GetUnit(guid);
            if (!target || delrissa::Reserved(bot, target)
                || !PossibleAttackTargetsValue::IsHealerCaster(target)) continue;
            if (interrupt(target)) return ControlResult::Interrupted;
        }
        // A dispelled task gets the next legal cast before routine refreshes.
        std::stable_partition(plan.controls.begin(),plan.controls.end(),[bot](delrissa::Task const& task) {
            Unit* target=bot->GetMap()->GetUnit(task.target);
            return task.owner==bot->GetObjectGuid() && target && !target->HasAura(task.spell);
        });
        tasks.swap(plan.controls);
        return ControlResult::Assigned;
    }
}
