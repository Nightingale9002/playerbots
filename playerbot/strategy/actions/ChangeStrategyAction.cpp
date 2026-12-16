
#include "playerbot/playerbot.h"
#include "ChangeStrategyAction.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/BotSpecialization.h"

using namespace ai;

namespace
{
    bool RejectFixedSpecEdit(PlayerbotAI* ai, Event& event, std::string const& text)
    {
        if (!ai || !playerbot::HasExplicitBotSpecialization(ai->GetBot()))
            return false;
        bool const readOnly = text.find('?') != std::string::npos
            && text.find_first_not_of("? \t\r\n,") == std::string::npos;
        if (readOnly)
            return false;
        Player* requester = event.getOwner() ? event.getOwner() : ai->GetMaster();
        if (requester)
            ai->TellPlayerNoFacing(requester, "该机器人策略已按专精锁定，不能单独调整；请切换专精。");
        return true;
    }
}

bool ChangeCombatStrategyAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    text = text.empty() ? getName() : text;

    if (RejectFixedSpecEdit(ai, event, text))
        return true;

    ai->ChangeStrategy(text, BotState::BOT_STATE_COMBAT);

    if (!sPlayerbotAIConfig.bExplicitDbStoreSave)
    {
       if (event.getSource() == "co")
       {
          std::vector<std::string> splitted = split(text, ',');
          CharacterDatabase.BeginTransaction();
          for (std::vector<std::string>::iterator i = splitted.begin(); i != splitted.end(); i++)
          {
             const char* name = i->c_str();
             switch (name[0])
             {
             case '+':
             case '-':
             case '~':
                sPlayerbotDbStore.Save(ai);
                break;
             }
          }
          CharacterDatabase.CommitTransaction();
       }
    }

    if (text.find("?") != std::string::npos)
    {
        ai->PrintStrategies(requester, BotState::BOT_STATE_COMBAT);
    }
    
    return true;
}

bool ChangeNonCombatStrategyAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    text = text.empty() ? getName() : text;

    if (RejectFixedSpecEdit(ai, event, text))
        return true;

    ai->ChangeStrategy(text, BotState::BOT_STATE_NON_COMBAT);

    if (!sPlayerbotAIConfig.bExplicitDbStoreSave)
    {
       if (event.getSource() == "nc")
       {
          std::vector<std::string> splitted = split(text, ',');
          CharacterDatabase.BeginTransaction();
          for (std::vector<std::string>::iterator i = splitted.begin(); i != splitted.end(); i++)
          {
             const char* name = i->c_str();
             switch (name[0])
             {
             case '+':
             case '-':
             case '~':
                sPlayerbotDbStore.Save(ai);
                break;
             }
          }
          CharacterDatabase.CommitTransaction();
       }
    }

    if (text.find("?") != std::string::npos)
    {
        ai->PrintStrategies(requester, BotState::BOT_STATE_NON_COMBAT);
    }

    return true;
}

bool ChangeDeadStrategyAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    text = text.empty() ? getName() : text;

    if (RejectFixedSpecEdit(ai, event, text))
        return true;

    ai->ChangeStrategy(text, BotState::BOT_STATE_DEAD);

    if (text.find("?") != std::string::npos)
    {
        ai->PrintStrategies(requester, BotState::BOT_STATE_DEAD);
    }

    return true;
}

bool ChangeReactionStrategyAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    text = text.empty() ? getName() : text;

    if (RejectFixedSpecEdit(ai, event, text))
        return true;

    ai->ChangeStrategy(text, BotState::BOT_STATE_REACTION);

    if (text.find("?") != std::string::npos)
    {
        ai->PrintStrategies(requester, BotState::BOT_STATE_REACTION);
    }

    return true;
}

bool ChangeAllStrategyAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string text = event.getParam();
    std::string strategyName = text.empty() ? strategy : text;

    ai->ChangeStrategy(strategyName, BotState::BOT_STATE_ALL);

    if (!sPlayerbotAIConfig.bExplicitDbStoreSave)
    {
       if (event.getSource() == "nc" || event.getSource() == "co")
       {
          std::vector<std::string> splitted = split(text, ',');
          CharacterDatabase.BeginTransaction();
          for (std::vector<std::string>::iterator i = splitted.begin(); i != splitted.end(); i++)
          {
             const char* name = i->c_str();
             switch (name[0])
             {
             case '+':
             case '-':
             case '~':
             {
                sPlayerbotDbStore.Save(ai);
                break;
             }
             }
          }
          CharacterDatabase.CommitTransaction();
       }
    }

    if (text.find("?") != std::string::npos)
    {
        ai->PrintStrategies(requester, BotState::BOT_STATE_ALL);
    }

    return true;
}
