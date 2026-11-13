#pragma once

#include "playerbot/strategy/Action.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/SimScenario.h"

namespace ai
{
    class AcceptInvitationAction : public Action 
    {
    public:
        AcceptInvitationAction(PlayerbotAI* ai) : Action(ai, "accept invitation") {}

        virtual bool Execute(Event& event) override
        {
            Group* grp = bot->GetGroupInvite();
            if (!grp)
                return false;

            Player* inviter = sObjectMgr.GetPlayer(grp->GetLeaderGuid());
            if (!inviter)
                return false;

            bool humanPresent = inviter->isRealPlayer();
            if (!humanPresent)
                for (GroupReference* ref = grp->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->getSource())
                        humanPresent |= member->isRealPlayer();
            bool const fixedBotOnlyInvite = !humanPresent && playerbot::UsesFixedBotGear(bot)
                && sRandomPlayerbotMgr.GetValue(bot, "always") == uint32(BotAlwaysOnline::ACTIVE)
                && !simscenario::IsBotReserved(bot->GetGUIDLow());

            if (fixedBotOnlyInvite || !ai->GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE, false, inviter))
            {
                WorldPacket data(SMSG_GROUP_DECLINE, 10);
                data << bot->GetName();
                sServerFacade.SendPacket(inviter, data);
                bot->UninviteFromGroup();
                return false;
            }
            
            if (bot->isAFK())
                bot->ToggleAFK();

            WorldPacket p;
            uint32 roles_mask = 0;
            p << roles_mask;
            bot->GetSession()->HandleGroupAcceptOpcode(p);

            if (!bot->GetGroup() || !bot->GetGroup()->IsMember(inviter->GetObjectGuid()))
                return false;

            // [roster 2026-10-16] 站长口径：组 bot 时用中文报出自己的职业+专精（私聊给邀请者）
            {
                uint8 cls = bot->getClass();
                uint32 stored = sRandomPlayerbotMgr.GetValue(bot->GetGUIDLow(), "specNo");
                uint32 specNo = stored > 0 ? stored - 1 : 0;
                std::string line;
                if (playerbot::BotSpecialization const* spec = playerbot::GearSpecialization(bot))
                {
                    line = std::string("我是") + spec->name;
                    line += spec->role == playerbot::Tank ? "，负责拉怪（坦克）" :
                        spec->role == playerbot::Healer ? "，负责治疗" : "，负责输出";
                }
                else if (stored > 0 && cls < MAX_CLASSES && specNo < 10 && !sPlayerbotAIConfig.specSayCn[cls][specNo].empty())
                    line = sPlayerbotAIConfig.specSayCn[cls][specNo];
                else if (ChrClassesEntry const* ce = sChrClassesStore.LookupEntry(cls))
                    line = std::string("我是") + ce->name[sWorld.GetDefaultDbcLocale()];
                if (!line.empty())
                    bot->Whisper(line, LANG_UNIVERSAL, inviter->GetObjectGuid());
            }

            ai->InitializeGroupBehavior(inviter);

            sPlayerbotAIConfig.logEvent(ai, "AcceptInvitationAction", grp->GetLeaderName(), std::to_string(grp->GetMembersCount()));

            Player* master = inviter;

            if (master->GetPlayerbotAI()) //Copy formation from bot master.
            {
                if (sPlayerbotAIConfig.inviteChat && (sRandomPlayerbotMgr.IsFreeBot(bot) || !ai->HasActivePlayerMaster()))
                {
                    std::map<std::string, std::string> placeholders;
                    placeholders["%name"] = master->GetName();
                    std::string reply;
                    if (urand(0, 3))
                        reply = BOT_TEXT2("Send me an invite %name!", placeholders);
                    else
                        reply = BOT_TEXT2("Sure I will join you.", placeholders);

                    Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId());

                    if (guild && master->IsInGuild(bot))
                        guild->BroadcastToGuild(bot->GetSession(), reply, LANG_UNIVERSAL);
                    else if (sServerFacade.GetDistance2d(bot, master) < sPlayerbotAIConfig.spellDistance * 1.5)
                        bot->Say(reply, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                }

                // Formation is copied by the shared group initialization above.
            }

            ai->TellPlayer(inviter, BOT_TEXT("hello"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);

            ai->DoSpecificAction("reset raids", event, true);
            ai->DoSpecificAction("update gear", event, true);

            return true;
        }

        virtual bool isUsefulWhenStunned() override { return true; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "accept invitation"; }
        virtual std::string GetHelpDescription()
        {
            return "This action makes the bot accept group invitations.\n"
                   "It will automatically handle AFK status and update strategies.\n"
                   "For free bots, the inviter becomes the bot's master.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {"reset raids", "update gear"}; }
        virtual std::vector<std::string> GetUsedValues() { return {"formation"}; }
#endif 
    };

}
