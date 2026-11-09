
#include "playerbot/playerbot.h"
#include "CheckMailAction.h"
#include "Mails/Mail.h"

#include "playerbot/PlayerbotAIConfig.h"
#include <set>
#include <vector>

using namespace ai;

namespace
{
    char const* const ReturnedItemSubject = "Item(s) you've sent me";

    bool IsAutomaticItemMail(Mail const& mail)
    {
        // Preserve both historical generated subjects and explicitly returned mail.
        return (mail.checked & MAIL_CHECK_MASK_RETURNED) ||
            mail.subject.find(ReturnedItemSubject) != std::string::npos ||
            mail.subject.find("Item(s) you asked for") != std::string::npos;
    }
}

bool CheckMailAction::Execute(Event& event)
{
    WorldPacket p;
    bot->GetSession()->HandleQueryNextMailTime(p);   

    std::list<uint32> ids;

    PlayerMails mails;

    // Sending a reply can change an online recipient's mailbox; iterate a snapshot.
    for (PlayerMails::iterator i = bot->GetMailBegin(); i != bot->GetMailEnd(); ++i)
    {
        mails.push_back(*i);
    }

    for (auto & mail : mails)
    {
        if (!mail || mail->state == MAIL_STATE_DELETED)
            continue;

        Player* owner = sObjectMgr.GetPlayer(ObjectGuid(HIGHGUID_PLAYER, mail->sender));
        if (!owner)
            continue;

        uint32 account = sObjectMgr.GetPlayerAccountIdByGUID(owner->GetObjectGuid());
        if (sPlayerbotAIConfig.IsInRandomAccountList(account))
            continue;

        if (!ProcessMail(mail, owner))
            continue;

        ids.push_back(mail->messageID);
        mail->state = MAIL_STATE_DELETED;
    }

    for (std::list<uint32>::iterator i = ids.begin(); i != ids.end(); ++i)
    {
        uint32 id = *i;
        bot->SendMailResult(id, MAIL_DELETED, MAIL_OK);
        CharacterDatabase.PExecute("DELETE FROM mail WHERE id = '%u'", id);
        CharacterDatabase.PExecute("DELETE FROM mail_items WHERE mail_id = '%u'", id);
        bot->RemoveMail(id);
    }

    return true;
}

bool CheckMailAction::isUseful()
{
    if (ai->GetMaster() || !bot->GetMailSize() || bot->InBattleGround())
        return false;

    return true;
}


bool CheckMailAction::ProcessMail(Mail* mail, Player* owner)
{
    // Unhandled mail must remain intact: Execute only deletes after true.
    if (!mail || !owner || owner->GetObjectGuid() == bot->GetObjectGuid() ||
        mail->sender == bot->GetGUIDLow() || IsAutomaticItemMail(*mail))
        return false;

    if (mail->messageType != MAIL_NORMAL || mail->stationery == MAIL_STATIONERY_AUCTION ||
        mail->money || mail->COD || mail->items.empty() || mail->items.size() > MAX_MAIL_ITEMS)
        return false;

    // Validate every attachment before constructing a draft or changing ownership.
    // AddItem is keyed by GUID, so duplicate GUIDs must not be silently collapsed.
    std::set<uint32> guids;
    std::vector<Item*> items;
    items.reserve(mail->items.size());
    for (auto const& attachment : mail->items)
    {
        if (!guids.insert(attachment.item_guid).second)
            return false;

        Item* item = bot->GetMItem(attachment.item_guid);
        if (!item || item->GetGUIDLow() != attachment.item_guid ||
            item->GetEntry() != attachment.item_template)
            return false;

        items.push_back(item);
    }

    std::ostringstream body;
    body << "Hello, " << owner->GetName() << ",\n\n";
    body << "Here are the item(s) you've sent me by mistake\nThanks,\n";
    body << bot->GetName() << "\n";

    MailDraft draft(ReturnedItemSubject, body.str());
    for (Item* item : items)
        draft.AddItem(item);
    for (auto const& attachment : mail->items)
        bot->RemoveMItem(attachment.item_guid);

    // One complete draft, with a durable return marker as well as the legacy subject.
    // SendMailTo is void/asynchronous; true means handed to that API, not DB commit ack.
    draft.SendMailTo(MailReceiver(owner), MailSender(bot), MAIL_CHECK_MASK_RETURNED);
    return true;
}
