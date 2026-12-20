#include "playerbot/playerbot.h"
#include "playerbot/CombatCooldowns.h"
#include "playerbot/CombatCooldownPolicy.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/encounters/hydross/hydross.h"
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
        uint32 burstSpell = 0, burstAt = 0;
    };
    struct Runtime
    {
        std::map<Key, Target> targets; // At most 24 recently observed targets, no world scan.
        bool shatterUsed = false;
        uint32 block = 0, invisibility = 0;
        bool plannedBlock = false;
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
        r.keep=0;
        if (bot->getClass()==CLASS_WARLOCK)
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            r.available=r.available && !runtime[bot->GetObjectGuid().GetRawValue()].shatterUsed;
            // Soulshatter's native dummy triggers 32835 (SpellEffects.cpp).
            // Read the actual reduction instead of treating it as a full wipe.
            SpellEntry const* effect=sSpellTemplate.LookupEntry<SpellEntry>(32835);
            r.keep=1.0;
            if (effect)
                for (int i=0;i<MAX_EFFECT_INDEX;++i)
                    if (effect->Effect[i]==SPELL_EFFECT_THREAT_ALL)
                        r.keep=std::max(0.0,std::min(1.0,1.0+effect->CalculateSimpleValue(SpellEffectIndex(i))/100.0));
        }
        if (bot->getClass()==CLASS_MAGE && spell)
        {
            r.delay=std::max(0,GetSpellDuration(spell))/1000.0;
            r.cost=std::max(0.0,r.cost-r.delay); // GCD overlaps the native fade.
        }
        return r;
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
        uint32 block=0;
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            auto const it=runtime.find(bot->GetObjectGuid().GetRawValue());
            if (it!=runtime.end()) block=it->second.block;
            runtime.erase(bot->GetObjectGuid().GetRawValue());
        }
        if (block && bot->HasAura(block)) bot->RemoveAurasDueToSpellByCancel(block);
        return;
    }
    (void)Inspect(ai,Enemy(ai));
    std::lock_guard<std::mutex> guard(runtimeMutex);
    runtime[bot->GetObjectGuid().GetRawValue()].plannedBlock=false;
    runtime[bot->GetObjectGuid().GetRawValue()].reliefTarget={};
}

void SelectReliefTarget(PlayerbotAI* ai, Unit* target)
{
    if (!target) return;
    std::lock_guard<std::mutex> guard(runtimeMutex);
    Runtime& state=runtime[ai->GetBot()->GetObjectGuid().GetRawValue()];
    state.reliefTarget=Of(target);
    state.recoveryTarget=Of(target);
}

Action PlanRelief(PlayerbotAI* ai, Unit* target)
{
    Player* bot=ai->GetBot();
    policy::Fight f=Inspect(ai,target);
    NextAction(ai,target,f);
    policy::Relief const remedy=Remedy(ai);
    bool due=(Danger(bot,target) && remedy.available && f.tank>0) || policy::ReliefDue(f,remedy);
    if (!due && remedy.available && f.valid && f.controlled)
    {
        uint32 id=0;
        {
            std::lock_guard<std::mutex> guard(runtimeMutex);
            uint32 const now=Now();
            auto const& tracked=Track(runtime[bot->GetObjectGuid().GetRawValue()],target,now);
            if (tracked.burstAt && WorldTimer::getMSTimeDiff(tracked.burstAt,now)<=f.action*1000)
                id=tracked.burstSpell;
        }
        if (id)
            if (SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(id);
                spell && !bot->HasAura(id) && bot->IsSpellReady(id))
            {
                policy::Burst burst=BurstOf(bot,spell,policy::Classify(Name(spell)));
                burst.window=hydross::DamageWindowSeconds(bot,target);
                due=policy::ReliefBeforeBurst(f,burst,remedy);
            }
    }
    bool const meleeFade=bot->getClass()==CLASS_MAGE && target && target->GetVictim()==bot
        && target->CanReachWithMeleeAttack(bot) && remedy.delay>0;
    if (due && !meleeFade) return Action::Relief;
    if (bot->getClass()==CLASS_ROGUE || bot->getClass()==CLASS_HUNTER)
    {
        bool const hunter=bot->getClass()==CLASS_HUNTER;
        char const* resetName=hunter?"readiness":"preparation";
        SpellEntry const* refreshed=Entry(ai,hunter?"feign death":"vanish");
        SpellEntry const* reset=Entry(ai,resetName);
        policy::Relief second=remedy;
        second.available=Available(bot,reset) && refreshed && ResetAffects(resetName,refreshed)
            && Cooldown(bot,refreshed)>0;
        second.keep=0;second.cost+=Cost(bot,reset);
        if (second.available && ((Danger(bot,target) && f.tank>0) || policy::ReliefDue(f,second)))
            return hunter?Action::Readiness:Action::Preparation;
    }
    // Waiting in an Ice Block only buys safety, never a permanent threat reset.
    // Ordinary safe waiting has the same threat benefit and preserves this card.
    policy::Forecast const p=policy::Predict(f);
    if (bot->getClass()!=CLASS_MAGE || !f.controlled || f.tank<=0
        || !target || target->GetVictim()!=bot || (!Danger(bot,target) && (!f.valid || p.deficit<=0)))
        return due ? Action::Relief : Action::None;
    SpellEntry const* block=Entry(ai,"ice block");
    if (Available(bot,block) && !bot->HasAura(41425) && !bot->HasAura(30843))
    {
        std::lock_guard<std::mutex> guard(runtimeMutex);
        Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
        state.plannedBlock=!Danger(bot,target);state.recoveryTarget=Of(target);
        return Action::IceBlock;
    }
    SpellEntry const* snap=Entry(ai,"cold snap");
    if (Available(bot,snap) && block && !bot->HasAura(41425) && !bot->HasAura(30843)
        && std::isfinite(Cooldown(bot,block)) && Cooldown(bot,block)>0)
        return Action::ColdSnap;
    return due ? Action::Relief : Action::None;
}

bool AllowCast(Player* bot, SpellEntry const* spell, bool item, Unit* target)
{
    PlayerbotAI* ai=bot?bot->GetPlayerbotAI():nullptr;
    if (!ai || !spell || !bot->IsInCombat()) return true;
    std::string const name=Name(spell);
    policy::Skill const skill=policy::Classify(name);
    if (skill.kind==policy::Kind::Ordinary && !(item && bossburst::OffensiveSpell(spell,true))) return true;
    if (skill.kind==policy::Kind::Resource || skill.kind==policy::Kind::MinorRelief) return true;
    Unit* enemy=Enemy(ai,target);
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
    if (skill.kind==policy::Kind::Immunity) return true; // Survival decides; recovery only cancels our planned block.
    if (skill.kind==policy::Kind::MajorRelief)
        return PlanRelief(ai,enemy)==Action::Relief;
    if (skill.kind==policy::Kind::Reset)
    {
        Action const defensive=PlanRelief(ai,enemy);
        if ((name=="cold snap" && defensive==Action::ColdSnap)
            || (name=="readiness" && defensive==Action::Readiness)
            || (name=="preparation" && defensive==Action::Preparation)) return true;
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
    NextAction(ai,enemy,f);
    if (f.controlled && (!enemy || AttackAction::WaitingForTankThreat(ai,bot,enemy))) return false;
    policy::Burst burst=BurstOf(bot,spell,skill);
    burst.window=hydross::DamageWindowSeconds(bot,enemy);
    if (policy::BurstAllowed(f,burst)) return true;
    // Request relief only for a ready burst that can actually use the freed
    // headroom. The next cast rechecks live threat after the native effect.
    if (f.valid && f.controlled && bot->IsSpellReady(spell->Id) && !bot->HasAura(spell->Id)
        && policy::ReliefBeforeBurst(f,burst,Remedy(ai)))
    {
        std::lock_guard<std::mutex> guard(runtimeMutex);
        uint32 const now=Now();
        auto& tracked=Track(runtime[bot->GetObjectGuid().GetRawValue()],enemy,now);
        tracked.burstSpell=spell->Id;
        tracked.burstAt=now;
    }
    return false;
}

bool HasBurstCandidate(PlayerbotAI* ai, Unit* target)
{
    Player* bot=ai->GetBot();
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
        if (Available(bot,spell) && !bot->HasAura(spell->Id) && AllowCast(bot,spell,false,target)) return true;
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
    if (name=="ice block" && state.plannedBlock) {state.block=spell->Id;state.plannedBlock=false;}
    if (name=="invisibility") state.invisibility=spell->Id;
    sLog.outError("[COOLDOWN-PLAN] bot=%s spell=%u action=%s sampled=%u remaining=%.2f ownDamage=%.1f margin=%.1f deficit=%.1f hit=%.2f tps=%.1f tankTps=%.1f",
        bot->GetName(),spell->Id,name.c_str(),uint32(f.valid),forecast.remaining,forecast.ownDamage,
        forecast.margin,forecast.deficit,forecast.hit,f.ownTps,f.tankTps);
}

bool Recover(PlayerbotAI* ai)
{
    Player* bot=ai->GetBot();
    uint32 block=0,invisibility=0;Key key;
    {
        std::lock_guard<std::mutex> guard(runtimeMutex);
        Runtime& state=runtime[bot->GetObjectGuid().GetRawValue()];
        block=state.block;invisibility=state.invisibility;key=state.recoveryTarget;
        if (block && !bot->HasAura(block)) state.block=block=0;
        if (invisibility && !bot->HasAura(invisibility)) state.invisibility=invisibility=0;
    }
    if (invisibility) return true; // Finish native fade before breaking invisibility with an attack.
    if (!block) return false;
    Unit* target=bot->GetMap()->GetUnit(ObjectGuid(std::get<2>(key)));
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
        sLog.outError("[COOLDOWN-PLAN] bot=%s action=cancel-threat-ice-block spell=%u",bot->GetName(),block);
    }
    return true;
}
}}
