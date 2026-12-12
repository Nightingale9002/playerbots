#pragma once
#include <string>
class Player;
namespace playerbot
{
std::string RecruitBot(Player* master, std::string const& argument);
// Explicit chat command, handled once on the world thread, including when no bot is online yet.
bool HandleRaidFillCommand(Player* master, std::string const& text);
std::string RespecializeGroupBot(Player* master, std::string const& argument);
// True while an asynchronous recruitment owns this bot guid (world thread only).
// Kept here so SimScenario can exclude reserved candidates without including its state.
bool IsBotRecruitmentReserved(unsigned int guid);
// 0: ordinary login; 1: completed recruitment; -1: reject and let callback clean up.
int FinishBotRecruitment(Player* bot);
// Reattach persisted recruitment lifetime after an ordinary bot login.
void RestoreBotRecruitment(Player* bot);
void UpdateBotRecruitment();
void CancelBotRecruitmentForMaster(unsigned int masterGuid, Player* master = nullptr);
}
