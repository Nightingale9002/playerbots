
#include "playerbot/playerbot.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "PartyMemberToResurrect.h"

#include "playerbot/ServerFacade.h"
using namespace ai;

class IsTargetOfResurrectSpell : public SpellEntryPredicate
{
public:
    virtual bool Check(SpellEntry const* spell) override
    {
        for (int i=0; i<3; i++)
        {
            if (spell->Effect[i] == SPELL_EFFECT_RESURRECT ||
                spell->Effect[i] == SPELL_EFFECT_RESURRECT_NEW ||
                spell->Effect[i] == SPELL_EFFECT_SELF_RESURRECT)
                return true;
        }
        return false;
    }

};

class FindDeadPlayer : public FindPlayerPredicate, public PlayerbotAIAware
{
public:
    FindDeadPlayer(PlayerbotAI* ai, PartyMemberValue* value, bool humansOnly = false)
        : PlayerbotAIAware(ai), value(value), humansOnly(humansOnly) {}

    virtual bool Check(Unit* unit) override
    {
        Player* player = dynamic_cast<Player*>(unit);

        if (player)
        {
			if (player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) && player->InBattleGround())
				return false;
		}

        // [2026-12-10 站长口径] 优先救真人：第一轮只收真人尸体，没有才退回 bot。
        if (humansOnly && (!player || (player->GetPlayerbotAI() && !player->GetPlayerbotAI()->IsRealPlayer())))
            return false;

        // The enclosing party search already enforces sight and actual map/instance.
        // Do not discard out-of-spell-range corpses before their reach prerequisite.
        return player && !player->isRessurectRequested() && sServerFacade.GetDeathState(player) == CORPSE
            && !value->IsTargetOfSpellCast(player, predicate);
    }

private:
    PartyMemberValue* value;
    bool humansOnly;
    IsTargetOfResurrectSpell predicate;
};

ObjectGuid PartyMemberToResurrect::Calculate()
{
    // 先真人、后 bot：两次搜索都在同一套 PartyMemberValue 判据里，不放松距离/地图条件。
    FindDeadPlayer humans(ai, this, true);
    if (Unit* human = FindPartyMember(humans))
        return human->GetObjectGuid();
    FindDeadPlayer bots(ai, this, false);
    if (hyjal::HoldingGate(bot))
        if (Player* mt = bot->GetMap()->GetPlayer(bot->GetGroup()->GetMainTankGuid()))
            if (!mt->IsAlive() && Check(mt) && !mt->GetUInt32Value(PLAYER_SELF_RES_SPELL) && bots.Check(mt))
                return mt->GetObjectGuid();
    // Keep manual targets and real players first. Only reorder eligible
    // corpses during the live encounter, without bypassing reach or pending casts.
    if (bot->getClass()==CLASS_DRUID && bot->IsInCombat() && bot->GetGroup()
        && the_eye_kaelthas::Prince(bot))
    {
        for (GroupReference* ref=bot->GetGroup()->GetFirstMember(); ref; ref=ref->next())
        {
            Player* p=ref->getSource();
            if (p && !p->IsAlive() && Check(p) && the_eye_kaelthas::PriorityRevival(p)
                && !p->GetUInt32Value(PLAYER_SELF_RES_SPELL) && bots.Check(p))
                return p->GetObjectGuid();
        }
    }
    Unit* target = FindPartyMember(bots);
    return target ? target->GetObjectGuid() : ObjectGuid();
}
