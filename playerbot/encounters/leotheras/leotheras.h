#pragma once

class Player;
class PlayerbotAI;
class Unit;

namespace ai::leotheras
{
    bool Tick(PlayerbotAI* ai);
    bool Whirling(Unit* enemy);
    bool Whispered(Player* bot);
    bool PersonalTarget(Player* bot, Unit* enemy);
    bool AllowsTarget(Player* bot, Unit* caster, Unit* target);
    Player* DemonTank(Player* bot, Unit* enemy);
    Player* HealingAnchor(Player* bot);
}
