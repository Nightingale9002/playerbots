#pragma once
#include "Entities/Unit.h"
#include "Entities/Player.h"
#include "Groups/Group.h"
#include "playerbot/strategy/DpsFsmPolicy.h"

namespace ai::warlockaura
{
    constexpr uint32 BurningWish = 18789, TouchOfShadow = 18791;
    inline bool PrefersFire(Unit const* unit)
    {
        return unit && unit->HasAura(BurningWish) && !unit->HasAura(TouchOfShadow);
    }

    // 同一套毁灭天赋按团队提供的增伤选择方向，准备宠物和输出共用此判据。
    // 暗牧织影优先；只有火法灼烧时选火；否则多术士维持暗影易伤选暗，单人选火。
    inline bool TeamPrefersFire(Player* bot)
    {
        if (!bot) return false;
        bool weaving = false, scorch = false, otherShadowBolt = false;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !member->IsAlive() || !member->IsInWorld()
                    || !member->IsInMap(bot)) continue;
                if (member->getClass() == CLASS_PRIEST)
                    weaving = weaving || member->HasSpell(15257) || member->HasSpell(15331)
                        || member->HasSpell(15332) || member->HasSpell(15333) || member->HasSpell(15334);
                if (member->getClass() == CLASS_MAGE)
                    scorch = scorch || member->HasSpell(11095) || member->HasSpell(12872) || member->HasSpell(12873);
                if (member->getClass() == CLASS_WARLOCK)
                    otherShadowBolt = otherShadowBolt || member->HasSpell(17793) || member->HasSpell(17796)
                        || member->HasSpell(17801) || member->HasSpell(17802) || member->HasSpell(17803);
            }
        if (weaving) return false;
        if (scorch) return true;
        return !otherShadowBolt;
    }
}
