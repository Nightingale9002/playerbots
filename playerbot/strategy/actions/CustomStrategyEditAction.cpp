
#include "playerbot/playerbot.h"
#include "CustomStrategyEditAction.h"
#include "playerbot/strategy/CustomStrategy.h"

using namespace ai;

bool CustomStrategyEditAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    int pos = text.find(" ");
    if (pos == std::string::npos) return PrintHelp(requester);
    std::string name = text.substr(0, pos);
    text = text.substr(pos + 1);

    pos = text.find(" ");
    if (pos == std::string::npos) pos = text.size();
    std::string idx = text.substr(0, pos);
    text = pos >= text.size() ? "" : text.substr(pos + 1);

    return idx == "?" ? Print(name, requester) : Edit(name, atoi(idx.c_str()), text, requester);
}

bool CustomStrategyEditAction::PrintHelp(Player* requester)
{
    ai->TellPlayer(requester,BOT_TEXT("=== Custom strategies ==="));
    uint32 owner = (uint32)ai->GetBot()->GetGUIDLow();
    auto results = CustomStrategy::DatabaseForOwner(owner).PQuery("SELECT distinct name FROM ai_playerbot_custom_strategy WHERE owner = '%u'", owner);
    if (results)
    {
        do
        {
            Field* fields = results->Fetch();
            std::string name = fields[0].GetString();
            ai->TellPlayer(requester, name);
        } 
        while (results->NextRow());
    }

    ai->TellPlayer(requester,BOT_TEXT("Usage: cs <name> <idx> <command>"));
    return false;
}

bool CustomStrategyEditAction::Print(std::string name, Player* requester)
{
    std::ostringstream out; out << "=== " << name << " ===";
    ai->TellPlayer(requester, out.str());

    uint32 owner = (uint32)ai->GetBot()->GetGUIDLow();
    auto results = CustomStrategy::DatabaseForOwner(owner).PQuery("SELECT idx, action_line FROM ai_playerbot_custom_strategy WHERE name = '%s' and owner = '%u' order by idx", name.c_str(), owner);
    if (results)
    {
        do
        {
            Field* fields = results->Fetch();
            uint32 idx = fields[0].GetUInt32();
            std::string action = fields[1].GetString();
            PrintActionLine(idx, action, requester);
        } 
        while (results->NextRow());
    }

    return true;
}

bool CustomStrategyEditAction::Edit(std::string name, uint32 idx, std::string command, Player* requester)
{
    uint32 owner = (uint32)ai->GetBot()->GetGUIDLow();
    auto results = CustomStrategy::DatabaseForOwner(owner).PQuery("SELECT action_line FROM ai_playerbot_custom_strategy WHERE name = '%s' and owner = '%u' and idx = '%u'", name.c_str(), owner, idx);
    if (results)
    {
        if (command.empty())
        {
            CustomStrategy::DatabaseForOwner(owner).DirectPExecute("DELETE FROM ai_playerbot_custom_strategy WHERE name = '%s' and owner = '%u' and idx = '%u'", name.c_str(), owner, idx);
        }
        else
        {
            CustomStrategy::DatabaseForOwner(owner).DirectPExecute("UPDATE ai_playerbot_custom_strategy SET action_line = '%s' WHERE name = '%s' and owner = '%u' and idx = '%u'", command.c_str(), name.c_str(), owner, idx);
        }
    }
    else
    {
        CustomStrategy::DatabaseForOwner(owner).DirectPExecute("INSERT INTO ai_playerbot_custom_strategy (name, owner, idx, action_line) VALUES ('%s', '%u', '%u', '%s')", name.c_str(), owner, idx, command.c_str());
    }

    PrintActionLine(idx, command, requester);

    std::ostringstream ss; ss << "custom::" << name;
    Strategy* strategy = ai->GetAiObjectContext()->GetStrategy(ss.str());
    if (strategy)
    {
        CustomStrategy *cs = dynamic_cast<CustomStrategy*>(strategy);
        if (cs)
        {
            cs->Reset();
            ai->ReInitCurrentEngine();
        }
    }
    return true;
}

bool CustomStrategyEditAction::PrintActionLine(uint32 idx, std::string command, Player* requester)
{
    std::ostringstream out; out << "#" << idx << " " << command;
    ai->TellPlayer(requester, out.str());
    return true;
}
