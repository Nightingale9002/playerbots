#ifndef PLAYERBOT_PENDING_BOT_LOGINS_H
#define PLAYERBOT_PENDING_BOT_LOGINS_H

#include <cstdint>
#include <map>
#include <memory>

namespace playerbot
{
// World-thread producers/result callbacks only. Retain cancelled requests until
// SQL completion so repeated retries cannot refill a slow database FIFO.
class PendingBotLogins
{
public:
    struct Request
    {
        std::uint32_t guid;
        std::uint64_t owner;
        bool cancelled = false;
    };
    using RequestPtr = std::shared_ptr<Request>;

    bool Contains(std::uint32_t guid) const { return requests.count(guid) != 0; }

    RequestPtr Begin(std::uint32_t guid, std::uint64_t owner)
    {
        if (requests.count(guid))
            return {};
        auto request = std::make_shared<Request>();
        request->guid = guid;
        request->owner = owner;
        requests.emplace(guid, request);
        return request;
    }

    void Cancel(std::uint32_t guid, std::uint64_t owner)
    {
        // Zero denotes the existing non-SIM login API.
        if (!owner)
            return;
        auto it = requests.find(guid);
        if (it != requests.end() && it->second->owner == owner)
            it->second->cancelled = true;
    }

    bool Complete(RequestPtr const& request)
    {
        if (!request)
            return false;
        auto it = requests.find(request->guid);
        if (it == requests.end() || it->second != request)
            return false;
        requests.erase(it);
        return !request->cancelled;
    }

private:
    std::map<std::uint32_t, RequestPtr> requests;
};
}

#endif
