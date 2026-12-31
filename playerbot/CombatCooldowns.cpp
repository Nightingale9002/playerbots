#include "playerbot/playerbot.h"
#include "playerbot/CombatCooldowns.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/FrostRescue.h"
#include <set>
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include <cstdlib>
#include "playerbot/strategy/EmergencyFsmPolicy.h"
#include "playerbot/CombatCooldownPolicy.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/values/ThreatValues.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/Pet.h"
#include "Combat/ThreatManager.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"

#include <cctype>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

namespace ai { namespace combatcooldowns {
namespace {
    using Key = std::tuple<uint32, uint32, uint64>;
    struct Target : policy::Rates
    {
        uint32 seen = 0;
        bool faded = false;
    };
    struct Runtime
    {
        std::map<Key, Target> targets; // At most 24 recently observed targets, no world scan.
        bool shatterUsed = false;
        uint32 block = 0, invisibility = 0;
        uint32 blockApplied = 0;
        Key recoveryTarget;
        Key reliefTarget;
    };
    std::mutex runtimeMutex;
    std::map<uint64, Runtime> runtime;
    Key Of(Unit* u) { return {u->GetMapId(), u->GetInstanceId(), u->GetObjectGuid().GetRawValue()}; }
    uint32 Now() { uint32 const now=WorldTimer::getMSTime(); return now ? now : 1; }
    std::string Name(SpellEntry const* spell)
    {
        std::string name = spell ? spell->SpellName[0] : "";
        for (char& c : name) c=char(std::tolower(static_cast<unsigned char>(c)));
        return name;
    }
    uint32 Learned(PlayerbotAI* ai, char const* name)
    {
        uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
        return id && ai->GetBot()->HasSpell(id) ? id : 0;
    }
    SpellEntry const* Entry(PlayerbotAI* ai, char const* name)
    { return sSpellTemplate.LookupEntry<SpellEntry>(Learned(ai,name)); }
    double Cooldown(Player* bot, SpellEntry const* spell)
    {
        if (!spell) return std::numeric_limits<double>::infinity();
        uint32 own=0, category=0, gcd=0; bool permanent=false;
        bot->GetCooldownRemainingMs(*spell,own,category,gcd,permanent);
        return permanent ? std::numeric_limits<double>::infinity() : std::max(own,category)/1000.0;
    }
    bool Available(Player* bot, SpellEntry const* spell)
    { return spell && bot->HasSpell(spell->Id) && bot->IsSpellReady(spell->Id); }
    double Cost(Player* bot, SpellEntry const* spell)
    {
        return spell ? std::max(GetSpellCastTime(spell,bot), spell->StartRecoveryTime)/1000.0 : 0;
    }
    bool ResetAffects(std::string const& reset, SpellEntry const* spell)
    {
        if (!spell) return false;
        // Match the native Cold Snap / Readiness / Preparation predicates.
        if (reset=="cold snap") return spell->Id!=11958 && spell->SpellFamilyName==SPELLFAMILY_MAGE
            && (GetSpellSchoolMask(spell)&SPELL_SCHOOL_MASK_FROST) && GetSpellRecoveryTime(spell)>0;
        if (reset=="readiness") return spell->Id!=23989 && spell->SpellFamilyName==SPELLFAMILY_HUNTER
            && GetSpellRecoveryTime(spell)>0;
        return reset=="preparation" && spell->SpellFamilyName==SPELLFAMILY_ROGUE
            && (spell->SpellFamilyFlags & uint64(0x0000026000000860));
    }
    Unit* Enemy(PlayerbotAI* ai, Unit* target=nullptr)
    {
        Player* bot=ai->GetBot();
        if (target && target->IsAlive() && !bot->IsFriend(target)) return target;
        if (Unit* victim=bot->GetVictim()) if (victim->IsAlive()) return victim;
        if (Group* group=bot->GetGroup())
            for (GroupReference* ref=group->GetFirstMember();ref;ref=ref->next())
                if (Player* member=ref->getSource())
                    if (member->IsAlive() && member->IsInMap(bot) && PlayerbotAI::IsTank(member))
                        if (Unit* victim=member->GetVictim()) if (victim->IsAlive()) return victim;
        return nullptr;
    }
    Target& Track(Runtime& state, Unit* target, uint32 now)
    {
        Key const key=Of(target);
        auto it=state.targets.find(key);
        if (it==state.targets.end())
        {
            if (state.targets.size()>=24)
            {
                auto oldest=state.targets.begin();
                for (auto p=state.targets.begin();p!=state.targets.end();++p)
                    if (WorldTimer::getMSTimeDiff(p->second.seen,now)
                        > WorldTimer::getMSTimeDiff(oldest->second.seen,now)) oldest=p;
                state.targets.erase(oldest);
            }
            it=state.targets.emplace(key,Target{}).first;
        }
        it->second.seen=now;
        return it->second;
    }
    // A self-cast has no hostile spell target. Never borrow the tank's boss
    // for a personal cooldown while this bot is between targets or on adds.
    Unit* BurstEnemy(PlayerbotAI* ai, Unit* target, bool group)
    {
        Player* bot=ai->GetBot();
        if (target && !bot->IsFriend(target)) return target;
        if (Unit* victim=bot->GetVictim()) return victim;
        if (Unit* focus=ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get()))
            return focus;
        // A healer casting party haste may have no attack target.
        return group ? Enemy(ai) : nullptr;
    }

    bool BurstTarget(Player* bot, Unit* target, bool personal = false)
    {
        // An explicit burst veto also applies to shields, phoenixes and
        // scripted releases. Rescue, mana and manual actions use separate gates.
        if (target && target->GetTypeId()==TYPEID_UNIT
            && targetpolicy::IgnoresBurst(PossibleAttackTargetsValue::IgnoreModeOf(target, true))) return false;
        if (!bot->GetMap()->IsDungeon()) return true;
        if (!target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || bot->IsFriend(target)) return false;
        if (target->IsPlayer()) return true;
        if (target->GetTypeId()!=TYPEID_UNIT) return false;

        // Releases are scoped to their actual target, not to every add in the room.
        if (kaelthas::IsPhoenix(target))
            return bot->GetVictim()==target && kaelthas::BurstDecision(bot)==bossburst::Decision::Release;
        if (maulgarmovement::Blindeye(target))
            return maulgarmovement::ShieldBurstTarget(bot)==target;

        uint32 const map=target->GetMapId(), entry=target->GetEntry();
        Creature* creature=static_cast<Creature*>(target);
        if (map==vashj::MapId && vashj::FreeStriderDamage(bot,target)) return true;
        if (personal && map==550 && the_eye_kaelthas::WeaponBurst(bot,target)) return true;
        if (bosshealing::IsBoss(creature)) return true;
        if (combatrank::IsTrashOverride(creature)) return false;
        // Formation registration includes trash and illusions. Keep scripted
        // multi-boss fights and the uncredited Nazan and Mechanar gatewatchers.
        return (map==543 && entry==17536) || (map==554 && (entry==19218 || entry==19710))
            || creature->GetScriptName().compare(0,5,"boss_")==0;
    }
    policy::Fight Inspect(PlayerbotAI* ai, Unit* target)
    {
        policy::Fight f;
        Player* bot=ai->GetBot();
        if (!target || !target->IsAlive() || !target->IsInMap(bot)
            || target->GetTypeId()!=TYPEID_UNIT || bot->IsFriend(target)) return f;
        f.health=target->GetHealth();
        f.controlled=AttackAction::ShouldControlThreat(ai,bot,target) && !PlayerbotAI::IsTank(bot);
        f.mine=target->getThreatManager().getThreat(bot);
        f.tank=ThreatValue::GetTankThreat(ai,target);
        f.hold=AttackAction::ThreatMultiplier(bot);
        f.action=std::max(.1,double(sPlayerbotAIConfig.globalCoolDown)/1000.0);
        uint32 const now=Now();
        std::lock_guard<std::mutex> guard(runtimeMutex);
        Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
        Target& t=Track(state,target,now);
        SpellEntry const* fade=bot->getClass()==CLASS_PRIEST ? Entry(ai,"fade") : nullptr;
        bool const faded=fade && bot->HasAura(fade->Id);
        if (faded!=t.faded) {t.at=0;t.faded=faded;} // Restoration is not new output TPS.
        f.paused=(state.block && bot->HasAura(state.block))
            || (state.invisibility && bot->HasAura(state.invisibility));
        return policy::Observe(f,t,now);
    }
    policy::Relief Remedy(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        policy::Relief r;
        char const* name=nullptr;
        switch(bot->getClass())
        {
            case CLASS_WARLOCK:name="soulshatter";break;
            case CLASS_MAGE:name="invisibility";break;
            case CLASS_ROGUE:name="vanish";break;
            default:return r;
        }
        SpellEntry const* spell=Entry(ai,name);
        r.available=Available(bot,spell);
        r.cost=Cost(bot,spell);
        if (bot->getClass()==CLASS_WARLOCK)
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            r.available=r.available && !runtime[bot->GetObjectGuid().GetRawValue()].shatterUsed;
        }
        if (bot->getClass()==CLASS_MAGE && spell)
        {
            r.delay=std::max(0,GetSpellDuration(spell))/1000.0;
            r.cost=std::max(0.0,r.cost-r.delay); // GCD overlaps the native fade.
        }
        return r;
    }
    // A summoned elemental follows subsequent focus changes. Estimate its
    // useful lifetime without admitting any of these units as current targets.
    double ElementalFollowupHealth(PlayerbotAI* ai, Unit* current)
    {
        Player* bot = ai->GetBot();
        if (!current || !bot->GetGroup() || !bot->GetMap()->IsDungeon()) return 0;
        double health = 0;
        if (Creature* leader = delrissa::Leader(current))
        {
            // All surviving companions must die. Temporary CC (including
            // banish immunity) delays the switch but does not end the fight.
            auto const plan = delrissa::Current(bot);
            if (!plan.active || plan.boss != leader->GetObjectGuid()) return 0;
            for (ObjectGuid guid : plan.actors)
            {
                Creature* actor = bot->GetMap()->GetCreature(guid);
                if (actor && actor != current && actor->IsAlive() && actor->IsInWorld()
                    && delrissa::Leader(actor) == leader && !actor->HasAura(delrissa::FakeDeath))
                    health += actor->GetHealth();
            }
            return health;
        }
        auto count = [&](Unit* next)
        {
            if (!next || next == current || next->GetTypeId() != TYPEID_UNIT || !next->IsAlive()
                || !next->IsInWorld() || !next->IsInMap(bot) || !next->IsInCombat() || !bot->CanAttack(next)
                || next->IsControlledByPlayer() || !partypos::EngagedByParty(bot, next)
                || next->HasBreakableByDamageCrowdControlAura() || partycontrol::HasLongControl(next)
                || partycontrol::PendingLongControl(bot, nullptr, next)
                || PossibleAttackTargetsValue::IsCcMarked(next, bot)
                || PossibleAttackTargetsValue::ProtectBreakableCC(next, bot)) return;
            auto const ignore = PossibleAttackTargetsValue::IgnoreModeOf(next, true);
            if (!targetpolicy::Allows(ignore, false) || targetpolicy::IgnoresBurst(ignore)) return;
            if (PossibleAttackTargetsValue::AllowsTarget(next, bot)) health += next->GetHealth();
        };
        auto const targets = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
        for (ObjectGuid guid : std::set<ObjectGuid>(targets.begin(), targets.end())) count(ai->GetUnit(guid));
        return health;
    }
    policy::Burst BurstOf(Player* bot, SpellEntry const* spell, policy::Skill const& skill)
    {
        policy::Burst b;
        b.group=skill.group;
        b.gain=skill.gain>0?skill.gain:.20;
        b.duration=std::max(0,GetSpellDuration(spell))/1000.0;
        b.cost=Cost(bot,spell);
        if (skill.attacks) b.duration=skill.attacks*std::max(1.5,double(sPlayerbotAIConfig.globalCoolDown)/1000.0);
        for (int i=0;i<MAX_EFFECT_INDEX;++i)
        {
            double const amount=spell->CalculateSimpleValue(SpellEffectIndex(i))/100.0;
            switch(spell->EffectApplyAuraName[i])
            {
                case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
                case SPELL_AURA_MOD_MELEE_HASTE:
                case SPELL_AURA_MOD_RANGED_HASTE:
                case SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK:
                    if (amount>0) b.gain=std::max(b.gain,amount);
                    break;
                default:break;
            }
        }
        return b;
    }
    bool Danger(Player* bot, Unit* target)
    { return target && target->GetVictim()==bot && bot->GetHealthPercent()<sPlayerbotAIConfig.lowHealth; }
    std::vector<char const*> Fillers(Player* bot)
    {
        switch(bot->getClass())
        {
            case CLASS_MAGE:return {"fireball","frostbolt","arcane blast"};
            case CLASS_HUNTER:return {"steady shot","auto shot"};
            case CLASS_PRIEST:return {"mind blast","smite"};
            case CLASS_WARLOCK:return {"shadow bolt","incinerate"};
            case CLASS_SHAMAN:return {"lightning bolt"};
            case CLASS_DRUID:return {"wrath","starfire"};
            default:return {};
        }
    }
    void NextAction(PlayerbotAI* ai, Unit* target, policy::Fight& f)
    {
        if (!target || !f.controlled) return;
        Player* bot=ai->GetBot();
        for(char const* name:Fillers(bot))
            if (SpellEntry const* filler=Entry(ai,name))
            {
                f.action=std::max(f.action,GetSpellCastTime(filler,bot)/1000.0);
                // Reuse core damage/crit/talent/threat modifiers without consuming
                // them. Unknown scripted payloads retain the observed-rate bound.
                double const threat=AttackAction::AreaDamageThreat(bot,target,filler);
                if (std::isfinite(threat)) f.nextThreat=std::max(f.nextThreat,threat);
            }
    }
}

void ObserveDamage(Unit* dealer, Unit* victim, uint32 damage, bool periodic)
{
    if (!dealer || !victim || !damage || dealer->GetTypeId()!=TYPEID_PLAYER
        || !static_cast<Player*>(dealer)->GetPlayerbotAI() || victim->GetTypeId()!=TYPEID_UNIT) return;
    std::lock_guard<std::mutex> guard(runtimeMutex);
    Target& t=Track(runtime[dealer->GetObjectGuid().GetRawValue()],victim,Now());
    t.damage+=damage;
    if(periodic)t.periodic+=damage;
}

void BeginFrame(PlayerbotAI* ai)
{
    Player* bot=ai->GetBot();
    bool combat=bot->IsInCombat();
    if (!combat && bot->GetGroup())
        for (GroupReference* ref=bot->GetGroup()->GetFirstMember();ref;ref=ref->next())
            if (Player* member=ref->getSource())
                if (member->IsAlive() && member->IsInMap(bot) && member->IsInCombat()) {combat=true;break;}
    if (!combat)
    {
        uint32 block=0, applied=0;
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            auto const it=runtime.find(bot->GetObjectGuid().GetRawValue());
            if (it!=runtime.end()) { block=it->second.block; applied=it->second.blockApplied; }
            runtime.erase(bot->GetObjectGuid().GetRawValue());
        }
        if (block)
            if (auto* aura=bot->GetSpellAuraHolder(block,bot->GetObjectGuid()))
                if (aura->GetAuraApplyMSTime()==applied) bot->RemoveAurasDueToSpellByCancel(block);
        return;
    }
    (void)Inspect(ai,Enemy(ai));
    std::lock_guard<std::mutex> guard(runtimeMutex);
    runtime[bot->GetObjectGuid().GetRawValue()].reliefTarget={};
}

void SelectReliefTarget(PlayerbotAI* ai, Unit* target)
{
    if (!target) return;
    std::lock_guard<std::mutex> guard(runtimeMutex);
    Runtime& state=runtime[ai->GetBot()->GetObjectGuid().GetRawValue()];
    state.reliefTarget=Of(target);
}

Action PlanRelief(PlayerbotAI* ai, Unit* target)
{
    Player* bot=ai->GetBot();
    policy::Fight f=Inspect(ai,target);
    bool const high = target && target->GetTypeId()==TYPEID_UNIT
        && policy::ReliefDue(f,target->GetMaxHealth(),bot->getClass()==CLASS_WARLOCK)
        && bosshealing::IsBoss(static_cast<Creature*>(target));
    bool const emergency = f.tank > 0 && Danger(bot,target);
    if (!high && (!emergency || (bot->getClass()==CLASS_MAGE && !dpsfsm::policy::NeedsIceBlock(bot))))
        return Action::None;
    policy::Relief const remedy=Remedy(ai);
    bool const due=remedy.available;
    bool const meleeFade=bot->getClass()==CLASS_MAGE && target && target->GetVictim()==bot
        && target->CanReachWithMeleeAttack(bot) && remedy.delay>0;
    if (due && !meleeFade) return Action::Relief;
    if (bot->getClass()==CLASS_ROGUE || bot->getClass()==CLASS_HUNTER)
    {
        bool const hunter=bot->getClass()==CLASS_HUNTER;
        char const* resetName=hunter?"readiness":"preparation";
        SpellEntry const* refreshed=Entry(ai,hunter?"feign death":"vanish");
        SpellEntry const* reset=Entry(ai,resetName);
        if (Available(bot,reset) && refreshed && ResetAffects(resetName,refreshed)
            && Cooldown(bot,refreshed)>0)
            return hunter?Action::Readiness:Action::Preparation;
    }
    // Waiting in an Ice Block only buys safety, never a permanent threat reset.
    // Ordinary safe waiting has the same threat benefit and preserves this card.
    if (bot->getClass()!=CLASS_MAGE || !f.controlled || f.tank<=0
        || !target || target->GetVictim()!=bot)
        return due ? Action::Relief : Action::None;
    SpellEntry const* block=Entry(ai,"ice block");
    if (Available(bot,block) && !bot->HasAura(41425) && !bot->HasAura(30843))
        return Action::IceBlock;
    SpellEntry const* snap=Entry(ai,"cold snap");
    if (Available(bot,snap) && block && !bot->HasAura(41425) && !bot->HasAura(30843)
        && std::isfinite(Cooldown(bot,block)) && Cooldown(bot,block)>0)
        return Action::ColdSnap;
    return due ? Action::Relief : Action::None;
}

bool HasBossBurstTarget(Player* bot, SpellEntry const* spell, Unit* target)
{
    PlayerbotAI* ai = bot->GetPlayerbotAI();
    if (!ai) return false;
    // Use the same hostile target for the cooldown cap and the benefit check.
    // Only group haste may use a party target when the caster has no victim.
    bool const group = policy::Classify(Name(spell)).group;
    Unit* enemy = BurstEnemy(ai, target, group);
    return enemy && enemy->GetTypeId() == TYPEID_UNIT && enemy->IsInCombat()
        && BurstTarget(bot, enemy, !group);
}

bool AllowCast(Player* bot, SpellEntry const* spell, bool item, Unit* target)
{
    PlayerbotAI* ai=bot?bot->GetPlayerbotAI():nullptr;
    if (!ai || !spell) return true;
    bool const combat=bot->IsInCombat();
    if (!combat && (!bot->IsInWorld() || !bot->GetMap()->IsDungeon())) return true;
    std::string const name=Name(spell);
    policy::Skill const skill=policy::Classify(name);
    if (skill.kind==policy::Kind::Ordinary && !(item && bossburst::OffensiveSpell(spell,true))) return true;
    bool const offensive=skill.kind==policy::Kind::Burst || skill.kind==policy::Kind::Ordinary;
    if (!combat)
    {
        if (!offensive && skill.kind!=policy::Kind::Reset) return true;
        Unit* enemy=BurstEnemy(ai,target,skill.group);
        return !enemy || BurstTarget(bot,enemy);
    }
    if (!item && spell->Id == frostrescue::Summon && frostrescue::SummoningForRescue(bot)
        && !bot->GetPet()) return true;
    if ((skill.kind==policy::Kind::MinorRelief || skill.kind==policy::Kind::MajorRelief)
        && leotheras::HoldThreatRelief(bot)) return false;
    if (skill.kind==policy::Kind::Resource || skill.kind==policy::Kind::MinorRelief) return true;
    Unit* enemy=offensive && bot->GetMap()->IsDungeon() ? BurstEnemy(ai,target,skill.group) : Enemy(ai,target);
    // The tank needs threat at pickup, before a boss DPS sample exists.
    // Keep explicit no-burst flags on both the healer and the tank's target.
    if (!item && spell->Id==31884 && bot->GetMapId()==550)
        if (Unit* mace=the_eye_kaelthas::WingsPickup(bot))
            return !targetpolicy::IgnoresBurst(PossibleAttackTargetsValue::IgnoreModeOf(mace,true))
                && (!enemy || !targetpolicy::IgnoresBurst(PossibleAttackTargetsValue::IgnoreModeOf(enemy,true)));
    // A posted hunter uses The Beast Within for Panic immunity on the stairs.
    // The short-lived elemental cannot pass the normal boss burst budget.
    if (!item && spell->Id==19574 && bot->GetMapId()==vashj::MapId && vashj::GuardingTainted(bot,enemy))
        return !targetpolicy::IgnoresBurst(PossibleAttackTargetsValue::IgnoreModeOf(enemy,true));
    if (offensive && !BurstTarget(bot,enemy,!skill.group)) return false;
    if (enemy && enemy->GetTypeId()==TYPEID_PLAYER) return true;
    if (skill.kind==policy::Kind::MajorRelief || skill.kind==policy::Kind::Reset)
    {
        Key selected;
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            selected=runtime[bot->GetObjectGuid().GetRawValue()].reliefTarget;
        }
        if (std::get<0>(selected)==bot->GetMapId() && std::get<1>(selected)==bot->GetInstanceId())
            if (Unit* chosen=bot->GetMap()->GetUnit(ObjectGuid(std::get<2>(selected)))) enemy=chosen;
    }
    if (skill.kind==policy::Kind::Immunity) return true; // Survival decides; recovery only cancels our registered block.
    if (skill.kind==policy::Kind::MajorRelief)
        return PlanRelief(ai,enemy)==Action::Relief;
    if (skill.kind==policy::Kind::Reset)
    {
        Action const defensive=PlanRelief(ai,enemy);
        if ((name=="cold snap" && defensive==Action::ColdSnap)
            || (name=="readiness" && defensive==Action::Readiness)
            || (name=="preparation" && defensive==Action::Preparation)) return true;
        // The relief target is only valid for a defensive reset.
        if (bot->GetMap()->IsDungeon())
        {
            enemy=BurstEnemy(ai,target,false);
            if (!BurstTarget(bot,enemy)) return false;
        }
        if (name=="cold snap")
        {
            if (defensive==Action::IceBlock) return false; // Use the first block before resetting it.
        }
        // Reset ALL native eligible cooldowns with one real cast. Spending a
        // reset while its offensive skill is still active has no damage value.
        for (char const* resetName:{"icy veins","summon water elemental","rapid fire","cold blood","adrenaline rush","blade flurry"})
        {
            SpellEntry const* refreshed=Entry(ai,resetName);
            if (!ResetAffects(name,refreshed) || Cooldown(bot,refreshed)<=0 || bot->HasAura(refreshed->Id)) continue;
            if (std::string(resetName)=="summon water elemental" && bot->GetPet() && bot->GetPet()->IsAlive()) continue;
            if (AllowCast(bot,refreshed,false,enemy)) return true;
        }
        return false;
    }
    if (!skill.group)
    {
        if (!enemy || !bot->IsWithinLOSInMap(enemy)) return false;
        if (ai->IsMelee(bot) && !bot->CanReachWithMeleeAttack(enemy)) return false;
        if (ai->IsRanged(bot))
        {
            float range=0;
            for(char const* filler:Fillers(bot))
            {
                float candidate=0;
                if (Learned(ai,filler) && ai->GetSpellRange(filler,&candidate)) range=std::max(range,candidate);
            }
            if (range<=0 || bot->GetDistance(enemy)>range) return false;
        }
    }
    if (name=="summon water elemental" && bot->GetPet() && bot->GetPet()->IsAlive()) return false;
    if (name=="sweeping strikes")
    {
        unsigned engaged=0;
        auto const targets=ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
        for (ObjectGuid const& guid:targets)
            if (Unit* unit=ai->GetUnit(guid))
                if (unit->IsAlive() && unit->IsInCombat() && unit->IsInMap(bot)
                    && bot->CanReachWithMeleeAttack(unit) && PossibleAttackTargetsValue::AllowsTarget(unit,bot)) ++engaged;
        if (engaged<2) return false;
    }
    policy::Fight f=Inspect(ai,enemy);
    if (f.controlled && (!enemy || AttackAction::WaitingForTankThreat(ai,bot,enemy))) return false;
    policy::Burst burst=BurstOf(bot,spell,skill);
    burst.window=hydross::DamageWindowSeconds(bot,enemy);
    double estimate = 0, followup = 0;
    if (spell->Id == frostrescue::Summon && f.valid)
    {
        // Model only this cast. Do not publish predicted damage to the sampler.
        if (f.ownDps <= 0)
        {
            estimate = dpsfsm::EstimateFrostboltDps(bot, enemy, Entry(ai, "frostbolt"));
            f.ownDps = estimate;
            f.teamDps += estimate;
        }
        if (!policy::BurstAllowed(f,burst))
        {
            followup = ElementalFollowupHealth(ai, enemy);
            f.health += followup;
        }
    }
    bool const budget = policy::BurstAllowed(f,burst);
    bool const allowed = budget && (skill.group || dpsfsm::HasPersonalBurstMana(bot, item ? nullptr : spell));
    if (spell->Id == frostrescue::Summon && std::getenv("BOT_KARA_AUDIT"))
        sLog.outError("[FROST-BURST] owner=%u target=%u hp=%.0f followup=%.0f team=%.1f own=%.1f estimated=%.1f duration=%.1f budget=%u allowed=%u",
            bot->GetGUIDLow(), enemy ? enemy->GetEntry() : 0, f.health - followup, followup, f.teamDps, f.ownDps,
            estimate, burst.duration, unsigned(budget), unsigned(allowed));
    return allowed;
}

bool HasBurstCandidate(PlayerbotAI* ai, Unit* target)
{
    Player* bot=ai->GetBot();
    if (!BurstTarget(bot,target,true)) return false;
    std::vector<char const*> names;
    switch(bot->getClass())
    {
        case CLASS_MAGE:names={"arcane power","icy veins","combustion","presence of mind","cold snap","summon water elemental"};break;
        case CLASS_HUNTER:names={"rapid fire","bestial wrath","readiness"};break;
        case CLASS_WARRIOR:names={"death wish","recklessness","sweeping strikes"};break;
        case CLASS_ROGUE:names={"adrenaline rush","blade flurry","cold blood","preparation"};break;
        case CLASS_PALADIN:names={"avenging wrath"};break;
        case CLASS_SHAMAN:names={"elemental mastery","fire elemental totem"};break;
        case CLASS_DRUID:names={"force of nature"};break;
        default:break; // Priest and warlock retain their resource/survival skills.
    }
    names.push_back("blood fury");
    names.push_back("berserking");
    for (char const* name:names)
    {
        SpellEntry const* spell=Entry(ai,name);
        if (Available(bot,spell) && !bot->HasAura(spell->Id)
            && bossburst::LongBurstAllowed(bot,spell,false,target) && AllowCast(bot,spell,false,target)) return true;
    }
    auto const trinkets=ai->GetAiObjectContext()->GetValue<std::list<Item*>>("trinkets on use")->Get();
    for(Item* item:trinkets)
        if(item && item->IsEquipped())
            for (auto const& effect:item->GetProto()->Spells)
                if(effect.SpellTrigger==ITEM_SPELLTRIGGER_ON_USE && effect.SpellId>0)
                {
                    SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(effect.SpellId);
                    if(spell && bot->IsSpellReady(*spell,item->GetProto())
                        && bossburst::OffensiveSpell(spell,true) && AllowCast(bot,spell,true,target)) return true;
                }
    return false;
}

double RemainingSeconds(PlayerbotAI* ai, Unit* target)
{
    policy::Fight const f=Inspect(ai,target);
    return f.valid ? policy::Predict(f).remaining : -1.0;
}

void ObserveCast(Unit* caster, SpellEntry const* spell)
{
    if (!caster || !spell || caster->GetTypeId()!=TYPEID_PLAYER) return;
    Player* bot=static_cast<Player*>(caster);
    if (!bot->GetPlayerbotAI()) return;
    std::string const name=Name(spell);
    policy::Kind const kind=policy::Classify(name).kind;
    if (kind==policy::Kind::Ordinary || kind==policy::Kind::Resource) return;
    policy::Fight const f=Inspect(bot->GetPlayerbotAI(),Enemy(bot->GetPlayerbotAI()));
    policy::Forecast const forecast=policy::Predict(f);
    std::lock_guard<std::mutex> guard(runtimeMutex);
    Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
    if (name=="soulshatter") state.shatterUsed=true;
    if (name=="invisibility") state.invisibility=spell->Id;
    sLog.outError("[COOLDOWN-PLAN] bot=%s spell=%u action=%s sampled=%u remaining=%.2f ownDamage=%.1f margin=%.1f deficit=%.1f hit=%.2f tps=%.1f tankTps=%.1f",
        bot->GetName(),spell->Id,name.c_str(),uint32(f.valid),forecast.remaining,forecast.ownDamage,
        forecast.margin,forecast.deficit,forecast.hit,f.ownTps,f.tankTps);
}

// Register only successful generic casts. Encounter and dispel blocks own their full duration.
void TrackBlock(Player* bot, uint32 spell, Unit* threatTarget)
{
    auto* aura=bot->GetSpellAuraHolder(spell,bot->GetObjectGuid());
    if (!aura) return;
    std::lock_guard<std::mutex> guard(runtimeMutex);
    Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
    state.block=spell;
    state.blockApplied=aura->GetAuraApplyMSTime();
    state.recoveryTarget=threatTarget ? Of(threatTarget) : Key{};
}

bool Recover(PlayerbotAI* ai)
{
    Player* bot=ai->GetBot();
    uint32 block=0,invisibility=0;Key key;
    {
        std::lock_guard<std::mutex> guard(runtimeMutex);
        Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
        block=state.block;invisibility=state.invisibility;key=state.recoveryTarget;
        auto* aura=block ? bot->GetSpellAuraHolder(block,bot->GetObjectGuid()) : nullptr;
        if (!aura || aura->GetAuraApplyMSTime()!=state.blockApplied) state.block=block=0;
        if (invisibility && !bot->HasAura(invisibility)) state.invisibility=invisibility=0;
    }
    if (invisibility) return true; // Finish native fade before breaking invisibility with an attack.
    if (!block) return false;
    if (!dpsfsm::policy::SafeToLeaveBlock(bot)) return true;
    Unit* target=std::get<2>(key) ? bot->GetMap()->GetUnit(ObjectGuid(std::get<2>(key))) : nullptr;
    policy::Fight f=Inspect(ai,target);
    NextAction(ai,target,f);
    double next=f.action;
    policy::Relief const r=Remedy(ai);
    if (r.available) next=std::max(next,r.delay+r.cost);
    if (!target || !target->IsAlive() || (f.valid && policy::CanLeaveBlock(f,next)))
    {
        bot->RemoveAurasDueToSpellByCancel(block);
        std::lock_guard<std::mutex> guard(runtimeMutex);
        runtime[bot->GetObjectGuid().GetRawValue()].block=0;
        sLog.outError("[COOLDOWN-PLAN] bot=%s action=cancel-generic-ice-block spell=%u",bot->GetName(),block);
    }
    return true;
}
}}
