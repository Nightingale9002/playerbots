#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/BotMovement.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "Spells/SpellAuras.h"

namespace ai::leotheras
{
    namespace
    {
        constexpr unsigned MapId=548, Leo=21215, Shadow=21875, Inner=21857;
        constexpr unsigned Spin=37640, Whisper=37676, Demon=37673;
        constexpr int StopBeforeResetMs=2500;

        Creature* Active(Player* bot)
        {
            if (!bot || bot->GetMapId()!=MapId || !bot->GetGroup() || !bot->IsInWorld()) return nullptr;
            auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss=instance ? instance->GetSingleCreatureFromStorage(Leo,true) : nullptr;
            return boss && boss->IsAlive() && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode()
                && partypos::EngagedByParty(bot,boss) ? boss : nullptr;
        }

        Creature* PersonalDemon(Player* bot)
        {
            for (Unit* enemy : bot->getAttackers())
                if (PersonalTarget(bot,enemy)) return static_cast<Creature*>(enemy);
            // The summon can become visible before its first AttackStart.
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,bot,Inner,40.f);
            for (Creature* enemy : nearby)
                if (PersonalTarget(bot,enemy)) return enemy;
            return nullptr;
        }

        Player* Warlock(Player* bot)
        {
            Player* best=nullptr;
            for (GroupReference* it=bot->GetGroup()->GetFirstMember();it;it=it->next())
            {
                Player* p=it->getSource();
                if (!p || p->getClass()!=CLASS_WARLOCK || !p->IsAlive() || !p->IsInMap(bot)
                    || !p->GetPlayerbotAI() || p->isRealPlayer() || p->HasCharmer() || Whispered(p)) continue;
                if (!best || p->GetResistance(SPELL_SCHOOL_FIRE)>best->GetResistance(SPELL_SCHOOL_FIRE)
                    || (p->GetResistance(SPELL_SCHOOL_FIRE)==best->GetResistance(SPELL_SCHOOL_FIRE)
                        && p->GetGUIDLow()<best->GetGUIDLow())) best=p;
            }
            return best;
        }

        Creature* ShadowOf(Creature* boss)
        {
            if (boss->GetHealthPercent()>=15.f) return nullptr;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby,boss,Shadow,100.f);
            for (Creature* add : nearby)
                if (add->IsAlive() && add->GetSpawnerGuid()==boss->GetObjectGuid()) return add;
            return nullptr;
        }

        // Keep a cast on the assigned target, interrupt only the previous assignment.
        bool Prepare(PlayerbotAI* ai, Creature* enemy, bool melee)
        {
            Player* bot=ai->GetBot();
            for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL,CURRENT_AUTOREPEAT_SPELL})
                if (Spell* cast=bot->GetCurrentSpell(type))
                {
                    if (cast->m_targets.getUnitTargetGuid()!=enemy->GetObjectGuid())
                        bot->InterruptSpell(type,false);
                    else if (type!=CURRENT_AUTOREPEAT_SPELL) return false;
                }
            if (bot->GetVictim() && bot->GetVictim()!=enemy) bot->AttackStop();
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
            if (melee ? !bot->CanReachWithMeleeAttack(enemy)
                : (!bot->IsWithinDistInMap(enemy,25.f) || !bot->IsWithinLOSInMap(enemy,true)))
            {
                if (ai->CanMove() && !ai->IsJumping())
                    botmove::MoveTo(bot,enemy,melee ? 1.f : 15.f);
                return false;
            }
            botmove::Hold(bot,MovementOwner::BossMechanic);
            if (!bot->HasInArc(enemy)) botmove::Face(bot,enemy);
            if (melee && (bot->GetVictim()!=enemy || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING)))
                bot->Attack(enemy,true);
            return !bot->HasGCD(nullptr) && !ai->SkillIssuedThisTick();
        }

        // Wing Clip buys a shooting window. Keep the path on the common
        // hazard planner and retain its existing route exclusions.
        bool OpenShot(Player* bot, Creature* enemy)
        {
            auto hazards=botmove::RouteHazards(bot);
            hazard::Hazard zone;
            zone.kind=hazard::HazardKind::ScriptPoint;
            zone.x=enemy->GetPositionX(); zone.y=enemy->GetPositionY(); zone.z=enemy->GetPositionZ();
            zone.radius=20.f;
            hazards.push_back(zone);
            botmove::HazardEscapeSearch search;
            search.owner=MovementOwner::BossMechanic;
            // The demon spawns on its owner. Keep successive runs inside
            // that original healing area, even when the demon follows.
            G3D::Vector3 origin;
            enemy->GetRespawnCoord(origin.x,origin.y,origin.z);
            search.towards=&origin;
            search.maxQueries=12;
            auto withinGroup=[&](Movement::PointsArray const& path)
            {
                return !path.empty() && (path.back()-origin).squaredLength()<=28.f*28.f;
            };
            return botmove::EscapeFromHazards(bot,hazards,withinGroup,search)==botmove::HazardEscape::Moving;
        }

        void FightInner(PlayerbotAI* ai, Creature* enemy)
        {
            Player* bot=ai->GetBot();
            auto const cls=bot->getClass();
            auto const form=bot->GetShapeshiftForm();
            if (form==FORM_TREE) bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
            bool const bear=form==FORM_BEAR || form==FORM_DIREBEAR;
            bool const melee=cls==CLASS_ROGUE || cls==CLASS_WARRIOR || cls==CLASS_PALADIN
                || bear || form==FORM_CAT || (cls==CLASS_SHAMAN && !ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
                || (cls==CLASS_HUNTER && bot->CanReachWithMeleeAttack(enemy));

            auto cast=[&](char const* name, Unit* target)
            {
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                return id && bot->IsSpellReady(id) && ai->CanCastSpell(id,target,0) && ai->CastSpell(id,target);
            };
            auto strike=[&](char const* name){return cast(name,enemy);};
            auto dot=[&](char const* name)
            {
                uint32 const id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
                return id && !enemy->GetSpellAuraHolder(id,bot->GetObjectGuid()) && strike(name);
            };
            if (cls==CLASS_DRUID && !bear && form!=FORM_CAT)
            {
                auto const* spec=playerbot::GearSpecialization(bot);
                if (spec && spec->talentTab==1)
                {
                    if (!Prepare(ai,enemy,true)) return;
                    if (cast(spec->role==playerbot::Tank ? "dire bear form" : "cat form",bot)) return;
                }
            }
            // Protection disarms physical attackers for much of the deadline.
            if (melee || cls==CLASS_HUNTER)
                for (uint32 id : {1022u,5599u,10278u})
                    if (bot->HasAura(id)) bot->RemoveAurasDueToSpell(id);
            if (cls==CLASS_HUNTER)
            {
                // Finish the path once. Reopening at the stopping distance
                // interrupts Steady Shot as soon as the demon takes a step.
                if (bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                    && !bot->movespline->Finalized()) return;
                if (melee)
                {
                    uint32 const clip=ai->GetAiObjectContext()->GetValue<uint32>("spell id","wing clip")->Get();
                    auto* slow=clip ? enemy->GetSpellAuraHolder(clip,bot->GetObjectGuid()) : nullptr;
                    if (!enemy->HasAura(13810) && (!slow || slow->GetAuraDuration()<5000))
                    {
                        if (!Prepare(ai,enemy,true) || strike("wing clip")) return;
                    }
                    else
                    {
                        bot->MeleeAttackStop(bot->GetVictim());
                        if (OpenShot(bot,enemy)) return;
                    }
                }
                else
                {
                    // Unit::_UpdateAutoRepeatSpell uses GetVictim() for bot
                    // hunters, including after switching out of melee.
                    if (bot->GetVictim()!=enemy) bot->Attack(enemy,false);
                    bot->MeleeAttackStop(enemy);
                    bot->SetSelectionGuid(enemy->GetObjectGuid());
                }
            }
            if (!Prepare(ai,enemy,melee)) return;
            bool const finish=bot->GetComboTargetGuid()==enemy->GetObjectGuid() && bot->GetComboPoints()>=4;
            switch (cls)
            {
                case CLASS_PRIEST:
                    if (!dot("shadow word: pain") && !strike("mind blast")
                        && !strike("smite")) strike("mind flay");
                    break;
                case CLASS_PALADIN:
                    if (strike("exorcism") || strike("hammer of wrath") || strike("crusader strike")) break;
                    if (!strike("judgement"))
                    {
                        uint32 const seal=ai->GetAiObjectContext()->GetValue<uint32>("spell id","seal of righteousness")->Get();
                        if (seal && !bot->HasAura(seal)) cast("seal of righteousness",bot);
                    }
                    break;
                case CLASS_DRUID:
                    if (bear)
                    {
                        if (bot->GetPower(POWER_RAGE)<150 && cast("enrage",bot)) break;
                        if (strike("mangle (bear)")) break;
                        if (bot->GetPower(POWER_RAGE)>=350 && strike("maul")) break;
                        strike("lacerate");
                    }
                    else if (form==FORM_CAT)
                    {
                        if (!(finish && strike("ferocious bite")) && !strike("mangle (cat)")) strike("claw");
                    }
                    else if (!dot("moonfire")) strike("wrath");
                    break;
                case CLASS_SHAMAN:
                    if (melee && strike("stormstrike")) break;
                    if (enemy->IsInterruptible() && encountertactics::InterruptWindowOpen(enemy)
                        && strike("earth shock")) break;
                    if (melee) strike("frost shock");
                    else strike("lightning bolt");
                    break;
                case CLASS_WARRIOR:
                {
                    auto const* spec=playerbot::GearSpecialization(bot);
                    bool const protection=spec && spec->role==playerbot::Tank;
                    // Switch before Bloodrage, not after banking rage for Execute.
                    if (protection && !bot->HasAura(2457) && cast("battle stance",bot)) break;
                    if (bot->GetPower(POWER_RAGE)<200 && cast("bloodrage",bot)) break;
                    if (enemy->GetHealthPercent()<20.f && !bot->HasAura(71))
                    {
                        strike("execute");
                        break;
                    }
                    if (protection && !bot->HasAura(2048) && enemy->GetHealthPercent()>80.f
                        && cast("battle shout",bot)) break;
                    if (strike("shield slam") || strike("bloodthirst") || strike("mortal strike")
                        || (protection && strike("overpower"))) break;
                    if (bot->GetPower(POWER_RAGE)>=400) strike("heroic strike");
                    if (!ai->SkillIssuedThisTick()) strike("devastate");
                    break;
                }
                case CLASS_ROGUE:
                    if (!(finish && strike("eviscerate")) && !strike("hemorrhage")) strike("sinister strike");
                    break;
                case CLASS_MAGE:
                    if (!strike("fire blast") && !strike("arcane blast") && !strike("frostbolt")) strike("fireball");
                    break;
                case CLASS_WARLOCK:
                    if (enemy->GetHealthPercent()<20.f && strike("shadowburn")) break;
                    if (enemy->GetHealthPercent()>40.f && (dot("immolate") || dot("corruption"))) break;
                    if (!strike("incinerate")) strike("shadow bolt");
                    break;
                case CLASS_HUNTER:
                    if (melee) strike("raptor strike");
                    else if (!bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && strike("auto shot")) break;
                    else if (!strike("arcane shot") && !dot("serpent sting"))
                    {
                        // At this range Steady Shot was repeatedly finishing
                        // inside minimum range. Lay the trap on the approach.
                        bool const close=bot->GetDistance(enemy,true,DIST_CALC_NONE)<10.f*10.f;
                        if (close && !enemy->HasAura(13810) && cast("frost trap",bot)) break;
                        // Slows do not stack. Save Concussive Shot for a gap
                        // after the demon leaves the patch or Wing Clip fades.
                        if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)
                            && strike("concussive shot")) break;
                        strike("steady shot");
                    }
                    break;
            }
        }
    }

    bool Whirling(Unit* enemy)
    {
        return enemy && enemy->GetEntry()==Leo && enemy->GetMapId()==MapId && enemy->HasAura(Spin);
    }

    bool Whispered(Player* bot)
    {
        return bot && bot->GetMapId()==MapId && bot->HasAura(Whisper);
    }

    bool PersonalTarget(Player* bot, Unit* enemy)
    {
        return enemy && enemy->GetEntry()==Inner && enemy->GetTypeId()==TYPEID_UNIT
            && Whispered(bot) && enemy->IsAlive() && enemy->IsInMap(bot)
            && static_cast<Creature*>(enemy)->GetSpawnerGuid()==bot->GetObjectGuid();
    }

    bool AllowsTarget(Player* bot, Unit* caster, Unit* target)
    {
        if (!bot || !target || bot->GetMapId()!=MapId || bot->isRealPlayer()) return true;
        if (target->GetEntry()==Inner) return caster==bot && PersonalTarget(bot,target);
        if (target->GetEntry()!=Leo && target->GetEntry()!=Shadow) return true;
        if (Whispered(bot)) return false;
        if (target->GetEntry()==Shadow) return DemonTank(bot,target)==bot;
        SpellAuraHolder* spin=target->GetSpellAuraHolder(Spin);
        return !spin || (spin->GetAuraDuration()>StopBeforeResetMs && caster==bot
            && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsRanged(bot));
    }

    Player* DemonTank(Player* bot, Unit* enemy)
    {
        if (!bot || !enemy || !bot->GetGroup() || bot->GetMapId()!=MapId || !enemy->IsInMap(bot)) return nullptr;
        if (enemy->GetEntry()==Leo && enemy->HasAura(Demon)) return Warlock(bot);
        if (enemy->GetEntry()==Shadow && enemy->GetTypeId()==TYPEID_UNIT)
            if (Creature* boss=Active(bot); boss && static_cast<Creature*>(enemy)->GetSpawnerGuid()==boss->GetObjectGuid())
                return Warlock(bot);
        return nullptr;
    }

    Player* HealingAnchor(Player* bot)
    {
        Creature* boss=Active(bot);
        return boss && (boss->HasAura(Demon) || ShadowOf(boss)) ? Warlock(bot) : nullptr;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if (bot->GetMapId()!=MapId || !bot->IsAlive() || bot->isRealPlayer() || bot->HasCharmer()) return false;
        // A personal summon remains the player's responsibility even while
        // the boss has no victim during a threat reset.
        if (Whispered(bot))
        {
            if (Creature* enemy=PersonalDemon(bot)) FightInner(ai,enemy);
            else dpsfsm::SuspendOffense(bot);
            return true;
        }
        Creature* boss=Active(bot);
        if (!boss) return false;
        Creature* demon=boss->HasAura(Demon) ? boss : ShadowOf(boss);
        Player* tank=demon ? Warlock(bot) : nullptr;
        bool const spinning=Whirling(boss);
        if (spinning || (tank && tank!=bot))
        {
            auto hazards=botmove::RouteHazards(bot);
            // The spinner threatens its current victim too. ScriptPoint keeps
            // the common tank soak exemption out of this moving danger zone.
            auto avoid=[&](Unit* source,float radius)
            {
                hazard::Hazard zone;
                zone.kind=hazard::HazardKind::ScriptPoint;
                zone.x=source->GetPositionX(); zone.y=source->GetPositionY(); zone.z=source->GetPositionZ();
                zone.radius=radius+bot->GetCombatReach();
                hazards.push_back(zone);
            };
            if (spinning) avoid(boss,10.f+2.f);
            if (tank && bot!=tank) avoid(tank,8.f);
            if (botmove::EscapeFromHazards(bot,hazards)!=botmove::HazardEscape::NotNeeded)
            {
                dpsfsm::SuspendOffense(bot);
                return true;
            }
        }
        if (tank==bot)
        {
            if (Prepare(ai,demon,false)) ai->CastSpell("searing pain",demon);
            return true;
        }
        if (spinning && !PlayerbotAI::IsHeal(bot) && !AllowsTarget(bot,bot,boss))
        {
            dpsfsm::SuspendOffense(bot);
            return true;
        }
        return false;
    }
}
