#pragma once

#include "playerbot/PlayerbotAI.h"
#include "playerbot/EncounterCombat.h"
#include <algorithm>
#include <cstring>
#include <vector>
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/PlayerbotFactory.h"
#include "playerbot/HealingThreatPause.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/EmergencyFsmPolicy.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "playerbot/strategy/actions/AutoLearnSpellAction.h"
#include "playerbot/strategy/actions/UseItemAction.h"
#include "Entities/Bag.h"
#include "Entities/GameObject.h"
#include "Groups/Group.h"
#include "MotionGenerators/MotionMaster.h"
#include "Globals/ObjectMgr.h"
#include "Spells/Spell.h"
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace ai { namespace partysupply
{
    static constexpr uint32 SoulwellSpell = 29893;
    static constexpr uint32 SoulPortal = 181622;
    bool IsSoulPortalHelper(Player* bot, GameObject* portal);
    static constexpr uint32 TableSpell = 43987;
    static constexpr uint32 NightmareSeed = 22797;

    inline bool Available(Player* bot)
    {
        return bot && bot->IsAlive() && bot->IsInWorld() && !bot->IsBeingTeleported()
            && !bot->IsInCombat() && !bot->IsTaxiFlying() && !bot->IsMounted()
            && !bot->IsStunned();
    }

    inline bool Ready(Player* bot, uint32 spell)
    {
        return Available(bot) && bot->HasSpell(spell) && bot->IsSpellReady(spell)
            && !bot->IsNonMeleeSpellCasted(false, false, true) && !bot->HasGCD(nullptr);
    }

    // Rituals and their pickups share ordinary out-of-combat buff preparation.
    // A party pull reservation closes that stage before positioning/precasting.
    inline bool OpeningWindow(Player* bot)
    {
        if (!bot || !bot->IsInWorld()) return false;
        auto reserved = [&](Player* member)
        {
            if (!member || !member->IsInWorld() || !member->IsInMap(bot)
                || !member->GetPlayerbotAI()) return false;
            PullStrategy* pull = PullStrategy::Get(member->GetPlayerbotAI());
            return (pull && (pull->IsPullPendingToStart() || pull->HasPullStarted()))
                || dpsfsm::PrepActiveOf(member);
        };
        if (reserved(bot)) return true;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() != bot && reserved(ref->getSource())) return true;
        return false;
    }

    inline bool InParty(Player* bot, Player* requester)
    {
        return bot && bot->IsAlive() && bot->IsInWorld() && !bot->IsBeingTeleported()
            && requester && requester->isRealPlayer() && requester->IsAlive()
            && requester->IsInWorld() && !requester->IsBeingTeleported()
            && bot->GetGroup() && bot->GetGroup() == requester->GetGroup()
            && bot->IsInMap(requester) && bot->IsWithinDistInMap(requester, 30.0f);
    }

    inline bool EnsureTableSpell(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->isRealPlayer() || bot->getClass() != CLASS_MAGE || bot->GetLevel() < 70
            || !Available(bot)) return false;
        if (bot->HasSpell(TableSpell)) return true;
        static std::mutex bookMutex;
        static std::unordered_set<uint32> checkedBooks;
        bool learnBooks = false;
        {
            std::lock_guard<std::mutex> lock(bookMutex);
            learnBooks = checkedBooks.insert(bot->GetGUIDLow()).second;
        }
        if (learnBooks)
        {
            std::ostringstream learned;
            AutoLearnSpellAction(ai).LearnDroppedSpells(&learned);
        }
        // Reverse-check the actual class trainer record. This teaches just the
        // requested ritual and retains its level, prerequisite and trainer checks.
        for (uint32 trainerId : {71u, 2060u})
        {
            TrainerSpellData const* trainer = sObjectMgr.GetNpcTrainerTemplateSpells(trainerId);
            if (!trainer) continue;
            auto const found = trainer->spellList.find(TableSpell);
            if (found == trainer->spellList.end()) continue;
            TrainerSpell const* spell = &found->second;
            if (spell->reqLevel > bot->GetLevel()
                || (spell->conditionId && !sObjectMgr.IsConditionSatisfied(spell->conditionId, bot, bot->GetMap(), bot, CONDITION_FROM_TRAINER))
                || bot->GetTrainerSpellState(spell, spell->reqLevel) != TRAINER_SPELL_GREEN) continue;
            bot->learnSpell(TableSpell, false);
            if (bot->HasSpell(TableSpell))
                sLog.outString("[PB-SUPPLY] bot=%s learned_spell=%u trainer=%u", bot->GetName(), TableSpell, trainerId);
            return bot->HasSpell(TableSpell);
        }
        return false;
    }

    // Elect one ready bot so a party/raid message does not start several tables.
    inline bool IsTableCaster(PlayerbotAI* ai, Player* requester)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!InParty(bot, requester)) return false;
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* member = sObjectMgr.GetPlayer(slot.guid);
            if (!member || !member->GetPlayerbotAI() || member->isRealPlayer()
                || member->getClass() != CLASS_MAGE || !InParty(member, requester)
                || member->GetLevel() < 70 || !member->IsSpellReady(TableSpell)
                || (!member->GetPlayerbotAI()->HasCheat(BotCheatMask::item) && !member->HasItemCount(17020, 2))) continue;
            return member == bot;
        }
        return false;
    }

    inline bool TryTable(PlayerbotAI* ai, Player* requester)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->getClass() != CLASS_MAGE || !InParty(bot, requester)
            || requester->IsInCombat() || !Available(bot) || OpeningWindow(bot)) return false;
        EnsureTableSpell(ai);
        if (!Ready(bot, TableSpell) || (!ai->HasCheat(BotCheatMask::item) && !bot->HasItemCount(17020, 2))) return false;
        ai->StopMoving();
        SpellCastResult const result = bot->CastSpell(bot, TableSpell, TRIGGERED_NONE);
        if (result != SPELL_CAST_OK) return false;
        sLog.outString("[PB-SUPPLY] bot=%s ritual=table spell=%u started=1", bot->GetName(), TableSpell);
        return true;
    }

    inline bool HasHealthstone(Player* bot);

    inline bool UsableSoulwell(Player* bot, GameObject* well)
    {
        if (!well || !well->IsInWorld() || !well->IsSpawned()
            || well->GetLootState() == GO_JUST_DEACTIVATED || well->HasFlag(GAMEOBJECT_FLAGS, GO_FLAG_LOCKED)
            || (well->GetEntry() != 181621 && well->GetEntry() != 183510 && well->GetEntry() != 183511)
            || !bot->IsWithinDistInMap(well, 40.0f)) return false;
        // AddUse precedes the next GO update, which resets the counter on depletion.
        GameObjectInfo const* info = well->GetGOInfo();
        int32 const charges = info->GetCharges();
        if (charges > 0 && well->GetUseCount() >= uint32(charges)) return false;
        Unit* owner = well->GetOwner();
        return !info->spellcaster.partyOnly || (owner && owner->IsPlayer() && bot->IsInGroup(owner));
    }

    inline bool TrySoulwell(PlayerbotAI* ai)
    {
        static std::mutex ritualStartMutex;
        std::lock_guard<std::mutex> lock(ritualStartMutex);
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->isRealPlayer() || bot->getClass() != CLASS_WARLOCK
            || !bot->GetGroup() || !Ready(bot, SoulwellSpell) || OpeningWindow(bot)
            || dpsfsm::PartyInCombat(bot, false)
            || (!ai->HasCheat(BotCheatMask::item) && !bot->HasItemCount(6265, 1))) return false;
        // The native ritual requires the caster and two nearby party members.
        bool missingStone = false;
        uint32 participants = 0;
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* member = sObjectMgr.GetPlayer(slot.guid);
            if (!Available(member) || !bot->IsInMap(member) || !bot->IsWithinDistInMap(member, 40.0f)) continue;
            if (Spell* current = member->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
                if (current->m_spellInfo && (current->m_spellInfo->Id == SoulwellSpell || current->m_spellInfo->Id == TableSpell)) return false;
            if (!member->isRealPlayer() && !missingStone && !HasHealthstone(member)) missingStone = true;
            // Do not spend another ritual while the current well still has charges.
            if (member->getClass() == CLASS_WARLOCK)
                for (uint32 spell : {29886u, 34147u, 34148u})
                    if (UsableSoulwell(bot, member->GetGameObject(spell))) return false;
            ++participants;
            if (member->getClass() == CLASS_WARLOCK && member != bot && Ready(member, SoulwellSpell)
                && (member->HasItemCount(6265, 1) || (member->GetPlayerbotAI() && !member->isRealPlayer()
                    && member->GetPlayerbotAI()->HasCheat(BotCheatMask::item)))
                && member->GetGUIDLow() < bot->GetGUIDLow()) return false;
        }
        if (participants < 3 || !missingStone) return false;
        ai->StopMoving();
        SpellCastResult const result = bot->CastSpell(bot, SoulwellSpell, TRIGGERED_NONE);
        if (result != SPELL_CAST_OK) return false;
        sLog.outString("[PB-SUPPLY] bot=%s ritual=soulwell spell=%u started=1", bot->GetName(), SoulwellSpell);
        return true;
    }

    class ApproachRitualAction : public MovementAction
    {
    public:
        explicit ApproachRitualAction(PlayerbotAI* ai) : MovementAction(ai, "party ritual") {}
        bool Approach(GameObject* object)
        {
            return MoveTo(object->GetMapId(), object->GetPositionX(), object->GetPositionY(), object->GetPositionZ());
        }
    };

    template<class Visitor> inline void VisitInventory(Player* bot, Visitor visit)
    {
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)) visit(item);
        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = dynamic_cast<Bag*>(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot)))
                for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                    if (Item* item = bag->GetItemByPos(slot)) visit(item);
    }

    // Reserve the target only for the duration of the actual item cast.
    inline bool SoulstoneSpell(SpellEntry const* spell)
    {
        return spell && std::strcmp(spell->SpellName[0], "Soulstone Resurrection") == 0;
    }

    inline uint32 SoulstoneItemFor(uint8 level)
    {
        if (level >= 70) return 22116;      // Master Soulstone（Create Soulstone 27238）
        if (level >= 60) return 16896;
        if (level >= 50) return 16895;
        if (level >= 40) return 16893;
        if (level >= 30) return 16892;
        if (level >= 18) return 5232;
        return 0;
    }

    inline bool SoulstoneBound(Player* member)
    {
        for (uint32 id : {20707u,20762u,20763u,20764u,20765u,27239u})
            if (member->HasAura(id)) return true;
        return false;
    }

    inline ItemPrototype const* ReadySoulstone(Player* bot, uint8* slot=nullptr)
    {
        uint32 const id=SoulstoneItemFor(bot->GetLevel());
        auto const* proto=id ? sObjectMgr.GetItemPrototype(id) : nullptr;
        if (!proto || bot->CanUseItem(proto)!=EQUIP_ERR_OK) return nullptr;
        for (uint8 i=0; i<MAX_ITEM_PROTO_SPELLS; ++i)
        {
            auto const& use=proto->Spells[i];
            if (!use.SpellId || use.SpellTrigger!=ITEM_SPELLTRIGGER_ON_USE
                || !SoulstoneSpell(sSpellTemplate.LookupEntry<SpellEntry>(use.SpellId))
                || !bot->IsSpellReady(use.SpellId,proto)) continue;
            if (slot) *slot=i;
            return proto;
        }
        return nullptr;
    }

    inline bool TrySoulstone(PlayerbotAI* ai, Player* dedicated=nullptr)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->isRealPlayer() || bot->getClass() != CLASS_WARLOCK || bot->GetLevel() < 18
            || !bot->GetGroup()) return false;
        if (dedicated)
        {
            if (!bot->IsInWorld() || !bot->IsAlive() || bot->IsStunned() || bot->IsMounted()
                || bot->IsBeingTeleported() || bot->IsTaxiFlying()) return false;
        }
        else if (!Available(bot) || OpeningWindow(bot)) return false;
        uint8 spellIndex=0;
        auto const* proto=ReadySoulstone(bot,&spellIndex);
        if (!proto) return false;
        uint32 const itemId=proto->ItemId;
        uint32 const fullSpell=proto->Spells[spellIndex].SpellId;
        bool const reserved=!dedicated && encountercombat::SoulstoneReserved(bot);

        // Active casts have no aura yet. Cancellation releases the target
        // on the next scan without a timer or persistent group state.
        std::vector<Unit*> pending;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* other = ref->getSource();
            if (!other || other->getClass() != CLASS_WARLOCK || !other->IsInMap(bot)) continue;
            Spell* cast = other->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && SoulstoneSpell(cast->m_spellInfo))
                pending.push_back(cast->m_targets.getUnitTarget());
        }

        Player* target = nullptr;
        auto bestRank = encountercombat::SoulstoneRole::Skip;
        float bestHp = 101.0f;
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* member = sObjectMgr.GetPlayer(slot.guid);
            if (!member || !member->IsAlive() || !member->IsInWorld()
                || !bot->IsInMap(member) || !bot->IsWithinDistInMap(member, 30.0f)) continue;
            if (dedicated && member!=dedicated) continue;
            bool const preferred=dedicated || encountercombat::HasFireResistanceDuty(member)
                || the_eye_kaelthas::PriorityRevival(member);
            if ((reserved && !preferred) || !bot->IsWithinLOSInMap(member)) continue;
            auto const rank = encountercombat::SoulstonePriority(
                preferred, member == bot, SoulstoneBound(member),
                std::find(pending.begin(), pending.end(), member) != pending.end(),
                PlayerbotAI::IsHeal(member), PlayerbotAI::IsTank(member));
            if (rank == encountercombat::SoulstoneRole::Skip) continue;
            float const hp = member->GetHealthPercent();
            if (rank < bestRank || (rank == bestRank && hp < bestHp))
            {
                target = member;
                bestRank = rank;
                bestHp = hp;
            }
        }
        if (!target) return false;

        if (!bot->HasItemCount(itemId, 1) && !(ai->HasCheat(BotCheatMask::item)
            && bot->StoreNewItemInInventorySlot(itemId, 1))) return false;

        Item* stone = nullptr;
        VisitInventory(bot, [&](Item* item)
        {
            if (!stone && item && item->GetEntry() == itemId) stone = item;
        });
        if (!stone) return false;

        ai->StopMoving();
        SpellCastTargets targets;
        targets.setUnitTarget(target);
        bot->CastItemUseSpell(stone, targets, 0, spellIndex);
        bool const bound = SoulstoneBound(target);
        if (bound)
            sLog.outString("[PB-SUPPLY] bot=%s soulstone=%u target=%s bound=1",
                bot->GetName(), fullSpell, target->GetName());
        Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        return bound || (cast && SoulstoneSpell(cast->m_spellInfo) && cast->m_targets.getUnitTarget() == target);
    }

    // [2026-12-10 站长口径] 通用"从背包用一件物品（缺则 item cheat 补一件）"：
    //   合剂/灵魂石共用这条路径，避免在 FSM 层重写物品使用逻辑。
    inline bool UseBagItemOn(PlayerbotAI* ai, uint32 itemId, Unit* target, bool allowCheat = true)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !itemId || !Available(bot)) return false;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
        if (!proto || bot->CanUseItem(proto) != EQUIP_ERR_OK) return false;
        if (!bot->HasItemCount(itemId, 1))
        {
            if (!allowCheat || !ai->HasCheat(BotCheatMask::item)
                || !bot->StoreNewItemInInventorySlot(itemId, 1)) return false;
        }
        Item* item = nullptr;
        uint8 index = 0;
        VisitInventory(bot, [&](Item* candidate)
        {
            if (item || !candidate || candidate->GetEntry() != itemId) return;
            for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
            {
                auto const& use = candidate->GetProto()->Spells[i];
                if (use.SpellId && use.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
                {
                    item = candidate;
                    index = i;
                    return;
                }
            }
        });
        if (!item) return false;
        ai->StopMoving();
        SpellCastTargets targets;
        targets.setUnitTarget(target ? target : bot);
        bot->CastItemUseSpell(item, targets, 0, index);
        return true;
    }

    // [2026-12-10 站长口径] **合剂**：脱战准备窗口喝一发（缺失用 item cheat 补给），
    //   已有同一合剂光环就不重复喝。物品/光环 id 用 TBC 合剂本体（见调用方注释）。
    inline bool TryFlask(PlayerbotAI* ai, uint32 itemId)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->isRealPlayer() || !itemId || !Available(bot)) return false;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
        if (!proto) return false;
        uint32 spellId = 0;
        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
            if (proto->Spells[i].SpellId && proto->Spells[i].SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
            {
                spellId = proto->Spells[i].SpellId;
                break;
            }
        if (!spellId) return false;
        if (bot->HasAura(spellId)) return false;                 // 已经是这个合剂：不重复
        if (!bot->IsSpellReady(spellId)) return false;           // 物品冷却/同类冲突：这一手不做
        if (!UseBagItemOn(ai, itemId, bot)) return false;
        bool const applied = bot->HasAura(spellId);
        if (applied)
            sLog.outString("[PB-SUPPLY] bot=%s flask=%u spell=%u applied=1", bot->GetName(), itemId, spellId);
        return applied;
    }

    // Health and mana potions share a cooldown. Healers reserve it for mana.
    inline bool AllowsPotion(Player* bot, uint32 itemId)
    {
        return itemId != potions::Healing || bot->isRealPlayer() || !PlayerbotAI::IsHeal(bot, false);
    }

    inline bool IsHealthstone(ItemPrototype const* proto)
    {
        if (!proto) return false;
        for (auto const& use : proto->Spells)
        {
            if (use.SpellCategory != 1153 || !use.SpellId || use.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE) continue;
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(use.SpellId);
            if (spell && IsSpellHaveEffect(spell, SPELL_EFFECT_HEAL)) return true;
        }
        return false;
    }

    inline bool HasHealthstone(Player* bot)
    {
        bool found = false;
        VisitInventory(bot, [&](Item* item)
        {
            if (!found && IsHealthstone(item->GetProto())) found = true;
        });
        return found;
    }

    inline void EnsureStock(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!ai->HasCheat(BotCheatMask::item)) return;
        static std::mutex mutex;
        static std::unordered_map<uint32, time_t> lastStock;
        {
            std::lock_guard<std::mutex> lock(mutex);
            time_t const now = time(nullptr);
            time_t& last = lastStock[bot->GetGUIDLow()];
            if (last && now - last < 60) return;
            last = now;
        }
        // Reuse the existing real potion supply, then store ritual reagents.
        // Nightmare Seed uses item cheat directly and needs no stocked item.
        PlayerbotFactory factory(bot, bot->GetLevel());
        factory.AddPotions();
        EnsureTableSpell(ai);
        auto missing = [&](uint32 itemId, uint32 count)
        {
            ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
            if (!proto || bot->CanUseItem(proto) != EQUIP_ERR_OK) return;
            uint32 const current = bot->GetItemCount(itemId);
            if (current >= count) return;
            if (bot->StoreNewItemInInventorySlot(itemId, count - current))
                sLog.outString("[PB-SUPPLY] bot=%s stock_item=%u count=%u", bot->GetName(), itemId, count - current);
        };
        if (bot->getClass() == CLASS_WARLOCK && bot->HasSpell(SoulwellSpell)) missing(6265, 1);
        if (bot->getClass() == CLASS_MAGE && bot->HasSpell(TableSpell)) missing(17020, 2);
    }

    inline bool CanTakeHealthstone(Player* bot, GameObject* well)
    {
        if (!UsableSoulwell(bot, well)) return false;
        SpellEntry const* create = sSpellTemplate.LookupEntry<SpellEntry>(well->GetGOInfo()->spellcaster.spellId);
        uint32 const itemId = create ? create->EffectItemType[0] : 0;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
        ItemPosCountVec dest;
        return proto && bot->CanUseItem(proto) == EQUIP_ERR_OK
            && bot->CanStoreNewItem(INVENTORY_SLOT_BAG_0, NULL_SLOT, dest, itemId, 1) == EQUIP_ERR_OK;
    }

    inline bool TakeHealthstone(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (HasHealthstone(bot) || bot->IsNonMeleeSpellCasted(false, false, true) || bot->HasGCD(nullptr)) return false;
        // Core RitualOfSoulsDummy selects the plain or improved well from the
        // owner's talent. Use its native resulting object, never create stones.
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* owner = sObjectMgr.GetPlayer(slot.guid);
            if (!owner || !owner->IsInWorld() || !bot->IsInMap(owner)) continue;
            for (uint32 spell : {29886u, 34147u, 34148u})
            {
                GameObject* well = owner->GetGameObject(spell);
                if (!CanTakeHealthstone(bot, well)) continue;
                if (!bot->IsWithinDistInMap(well, well->GetInteractionDistance()))
                {
                    ApproachRitualAction approach(ai);
                    // A stationary follow generator still owns movement. Replace
                    // that follow only, keeping stronger movement reservations.
                    auto& motion = *bot->GetMotionMaster();
                    if (motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE
                        && motion.OwnsBotMovement(MovementOwner::Follow))
                    {
                        MotionMaster::MovementScope scope(motion, MovementOwner::Follow, true);
                        return approach.Approach(well);
                    }
                    return approach.Approach(well);
                }
                ai->StopMoving();
                well->Use(bot);
                bool const obtained = HasHealthstone(bot);
                if (obtained) sLog.outString("[PB-SUPPLY] bot=%s healthstone_obtained=1", bot->GetName());
                return obtained;
            }
        }
        return false;
    }

    // Read-only readiness barrier for PrepareForPull; a recent FSM ack must not
    // allow a pull while the ritual or a normal healthstone pickup is pending.
    inline bool PendingSupply(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!Available(bot) || bot->isRealPlayer() || !bot->GetGroup()) return false;
        // A pull cancels soul portal participation. A table still finishes normally.
        bool const opening = OpeningWindow(bot);
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* owner = sObjectMgr.GetPlayer(slot.guid);
            if (!owner || !owner->IsInWorld() || !bot->IsInMap(owner)) continue;
            if (Spell* current = owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            {
                uint32 const id = current->m_spellInfo ? current->m_spellInfo->Id : 0;
                if (id == TableSpell || (id == SoulwellSpell && !opening)) return true;
            }
        }
        if (opening) return false;
        bool const hasStone = HasHealthstone(bot);
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* owner = sObjectMgr.GetPlayer(slot.guid);
            if (!owner || !owner->IsInWorld() || !bot->IsInMap(owner)) continue;
            if (hasStone) continue;
            for (uint32 spell : {29886u, 34147u, 34148u})
            {
                GameObject* well = owner->GetGameObject(spell);
                if (CanTakeHealthstone(bot, well)) return true;
            }
        }
        return false;
    }

    // Run on each bot's AI thread. GameObject::Use retains normal group/participant checks.
    inline bool TickRitual(PlayerbotAI* ai, bool portalOnly = false)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!Available(bot) || bot->isRealPlayer() || !bot->GetGroup() || (!portalOnly && OpeningWindow(bot))) return false;
        if (!portalOnly) EnsureStock(ai);
        for (auto const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* owner = sObjectMgr.GetPlayer(slot.guid);
            if (!Available(owner) || !bot->IsInMap(owner)) continue;
            Spell* channel = owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (!channel || !channel->m_spellInfo) continue;
            uint32 const spell = channel->m_spellInfo->Id;
            if (spell != SoulwellSpell && (portalOnly || spell != TableSpell)) continue;
            GameObject* portal = owner->GetGameObject(spell);
            if (!portal || !portal->IsInWorld() || !portal->IsSpawned()
                || portal->GetEntry() != (spell == SoulwellSpell ? SoulPortal : 186811u)) continue;
            if (spell == SoulwellSpell && (dpsfsm::PartyInCombat(bot, false)
                || (portalOnly && OpeningWindow(bot)))) return false;
            if (owner == bot) return true;
            if (spell == SoulwellSpell)
            {
                if (portal->HasUniqueUser(bot->GetObjectGuid())) return true;
                if (!IsSoulPortalHelper(bot, portal)) continue;
            }
            else
            {
                uint32 helpers = 0;
                bool selected = false;
                for (auto const& candidate : bot->GetGroup()->GetMemberSlots())
                {
                    Player* member = sObjectMgr.GetPlayer(candidate.guid);
                    if (member == owner || !Available(member) || member->isRealPlayer()
                        || !member->GetPlayerbotAI() || !owner->IsInMap(member)
                        || !owner->IsWithinDistInMap(member, 40.0f)) continue;
                    if (++helpers > 2) break;
                    if (member == bot) { selected = true; break; }
                }
                if (!selected) continue;
                if (Spell* current = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
                    if (current->m_spellInfo && current->m_spellInfo->Id == spell) return true;
            }
            if (bot->IsNonMeleeSpellCasted(false, false, true) || bot->HasGCD(nullptr)) return false;
            if (spell == SoulwellSpell ? !portal->IsAtInteractDistance(bot)
                : !bot->IsWithinDistInMap(portal, portal->GetInteractionDistance()))
            {
                ApproachRitualAction approach(ai);
                return approach.Approach(portal);
            }
            ai->StopMoving();
            portal->Use(bot);
            return true;
        }
        return !portalOnly && TakeHealthstone(ai);
    }

    struct EmergencyConsumable
    {
        Item* item = nullptr;
        ItemPrototype const* proto = nullptr;
        uint8 spellIndex = 0;
    };

    // Read-only selection is shared with reaction admission so an unavailable
    // consumable does not occupy the emergency action slot.
    inline EmergencyConsumable SelectEmergencyConsumable(PlayerbotAI* ai, bool allowCastInterrupt = false, bool earlyStoneOnly = false)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || bot->isRealPlayer() || !bot->IsAlive() || !bot->IsInCombat() || bot->IsStunned()
            || (!allowCastInterrupt && bot->IsNonMeleeSpellCasted(false, false, true)) || healingpause::Active(ai)
            || (!earlyStoneOnly && bot->GetHealthPercent() > 50.0f)) return {};
        // Native item spells replace the generic cast before their effect lands.
        // The reaction selector and the direct survival tick must agree here.
        if (allowCastInterrupt)
            for (CurrentSpellTypes slot : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
                if (Spell* cast = bot->GetCurrentSpell(slot); cast && cast->m_spellInfo
                    && cast->getState() != SPELL_STATE_FINISHED && PlayerbotAI::IsHealSpell(cast->m_spellInfo))
                    return {};
        if (!earlyStoneOnly && dpsfsm::policy::WaitForHeal(bot)) return {};
        EmergencyConsumable stone, potion, seed;
        auto consider = [&](ItemPrototype const* proto, Item* item)
        {
            if (!proto || (item ? bot->CanUseItem(item) : bot->CanUseItem(proto)) != EQUIP_ERR_OK) return;
            for (uint8 index = 0; index < MAX_ITEM_PROTO_SPELLS; ++index)
            {
                auto const& use = proto->Spells[index];
                if (!use.SpellId || use.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE
                    || !bot->IsSpellReady(use.SpellId, proto)) continue;
                SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(use.SpellId);
                if (!spell) continue;
                EmergencyConsumable const candidate{item, proto, index};
                if (proto->ItemId == NightmareSeed && !bot->HasAura(use.SpellId)) seed = candidate;
                bool heals = false;
                for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                    if (spell->Effect[effect] == SPELL_EFFECT_HEAL) heals = true;
                if (!heals) continue;
                // Check the same self-heal gate before replacing any offensive
                // cast. Native resolution still verifies it at effect time.
                if (auto gate = Spell::BotTargetGateProvider(); gate && !gate(bot, spell, bot, EFFECT_MASK_ALL, true, bot))
                    continue;
                if (use.SpellCategory == 1153 && (!stone.proto || proto->ItemLevel > stone.proto->ItemLevel)) stone = candidate;
                if (proto->ItemId == potions::Healing && potions::CanUse(ai, proto->ItemId)) potion = candidate;
            }
        };
        VisitInventory(bot, [&](Item* item) { if (item) consider(item->GetProto(), item); });
        if (earlyStoneOnly) return stone;
        // The existing item-cheat path retains native item/category cooldowns
        // without requiring or consuming a seed in the inventory.
        if (ai->HasCheat(BotCheatMask::item))
        {
            consider(sObjectMgr.GetItemPrototype(NightmareSeed), nullptr);
            consider(sObjectMgr.GetItemPrototype(potions::Healing), nullptr);
        }
        return stone.proto ? stone : (seed.proto ? seed : potion);
    }

    inline bool CanUseEmergencyConsumable(PlayerbotAI* ai, bool allowCastInterrupt = false)
    {
        return SelectEmergencyConsumable(ai, allowCastInterrupt).proto != nullptr;
    }

    class UseSupplyItemAction : public UseAction
    {
    public:
        explicit UseSupplyItemAction(PlayerbotAI* ai) : UseAction(ai, "emergency consumable") {}
        bool UseOnItem(uint32 itemId, Item* target)
        {
            MakeVerbose(false);
            return UseItem(nullptr, itemId, target);
        }

        bool Use(uint32 itemId)
        {
            MakeVerbose(false);
            return UseItem(nullptr, itemId, bot);
        }
    };

    inline bool TryEmergencyConsumable(PlayerbotAI* ai, bool earlyStoneOnly = false)
    {
        // Native item admission now precedes cast replacement, including in reactions.
        EmergencyConsumable const selected = SelectEmergencyConsumable(ai, !earlyStoneOnly, earlyStoneOnly);
        if (!selected.proto) return false;
        Player* bot = ai->GetBot();
        static std::mutex mutex;
        static std::unordered_map<uint32, time_t> lastFailedTry;
        {
            std::lock_guard<std::mutex> lock(mutex);
            time_t const now = time(nullptr);
            time_t& last = lastFailedTry[bot->GetGUIDLow()];
            if (last && now - last < 1) return false;
        }
        // Stone first, then the seed at the same health threshold. A ready potion has its
        // own category and remains available on the next tick after either one.
        ItemPrototype const* proto = selected.proto;
        uint32 const itemId = proto->ItemId;
        uint32 const health = bot->GetHealth(), maxHealth = bot->GetMaxHealth();
        uint32 const count = bot->GetItemCount(itemId);
        bool const itemCheat = (itemId == NightmareSeed || potions::IsFixed(itemId)) && ai->HasCheat(BotCheatMask::item);
        if (itemCheat)
        {
            UseSupplyItemAction use(ai);
            if (!use.Use(itemId))
            {
                std::lock_guard<std::mutex> lock(mutex);
                lastFailedTry[bot->GetGUIDLow()] = time(nullptr);
                return false;
            }
        }
        else
        {
            SpellCastTargets targets;
            targets.setUnitTarget(bot);
            bot->CastItemUseSpell(selected.item, targets, 0, selected.spellIndex);
        }
        bool used = bot->GetHealth() != health || bot->GetMaxHealth() != maxHealth || bot->GetItemCount(itemId) < count;
        for (uint8 index = 0; index < MAX_ITEM_PROTO_SPELLS; ++index)
            if (proto->Spells[index].SpellId && proto->Spells[index].SpellTrigger == ITEM_SPELLTRIGGER_ON_USE
                && !bot->IsSpellReady(proto->Spells[index].SpellId, proto)) used = true;
        if (!used)
        {
            std::lock_guard<std::mutex> lock(mutex);
            lastFailedTry[bot->GetGUIDLow()] = time(nullptr);
            return false;
        }
        sLog.outString("[PB-SUPPLY] bot=%s item=%u spell=%u slot=%u mode=%s used=1 hp=%u->%u maxhp=%u->%u count=%u->%u",
            bot->GetName(), itemId, proto->Spells[selected.spellIndex].SpellId, uint32(selected.spellIndex),
            itemCheat ? "item_cheat" : "inventory", health, bot->GetHealth(), maxHealth, bot->GetMaxHealth(), count, bot->GetItemCount(itemId));
        return true;
    }
}}
