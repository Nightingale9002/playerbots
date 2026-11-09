#pragma once
#include <cstdint>
#include <map>
#include <memory>
namespace playerbot
{
// Serialized on the world thread; request identity outlives an asynchronous login.
class RecruitmentState
{
public:
    struct Request
    {
        std::uint32_t master, bot, account, group;
        std::uint64_t owner;
    };
    using Ptr = std::shared_ptr<Request>;
    Ptr Begin(std::uint32_t master, std::uint32_t bot, std::uint32_t account, std::uint32_t group)
    {
        if (byMaster.count(master) || byBot.count(bot)) return {};
        auto request = std::make_shared<Request>();
        request->master = master; request->bot = bot; request->account = account; request->group = group;
        request->owner = 0x8000000000000000ULL | ++sequence;
        byMaster.emplace(master, request); byBot.emplace(bot, request);
        return request;
    }
    Ptr ForMaster(std::uint32_t master) const
    { auto i = byMaster.find(master); return i == byMaster.end() ? Ptr{} : i->second; }
    Ptr ForBot(std::uint32_t bot) const
    { auto i = byBot.find(bot); return i == byBot.end() ? Ptr{} : i->second; }
    bool Release(Ptr const& request)
    {
        if (!request || ForBot(request->bot) != request || ForMaster(request->master) != request) return false;
        byMaster.erase(request->master); byBot.erase(request->bot); return true;
    }
private:
    std::uint64_t sequence = 0;
    std::map<std::uint32_t, Ptr> byMaster;
    std::map<std::uint32_t, Ptr> byBot;
};
}
