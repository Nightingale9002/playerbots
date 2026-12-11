#include "playerbot/EncounterStateStore.h"
#include <condition_variable>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

struct SharedStatePayload
{
    struct Clock { std::uint64_t token=0;unsigned edges=0; };
    int goal=-1;
    unsigned visits=0;
    std::shared_ptr<Clock> opening;
};
using StateStore=ai::encounterstate::Store<SharedStatePayload>;
using StateKey=ai::encounterstate::Key;

std::uintptr_t PeerTouch(StateKey const& key,std::uint32_t now);
#ifdef MAULGAR_STATE_PEER
std::uintptr_t PeerTouch(StateKey const& key,std::uint32_t now)
{
    auto state=ai::encounterstate::SharedStore<SharedStatePayload>().Find(key,now);
    if(!state || state->goal!=71 || !state->opening)return 0;
    ++state->visits;++state->opening->edges;
    return reinterpret_cast<std::uintptr_t>(&*state);
}
#else
int MaulgarPolicyMain();
unsigned checks=0;
void CheckState(bool value,char const* message)
{
    ++checks;
    if(!value)throw std::runtime_error(message);
}

int main()
{
    try
    {
        auto& shared=ai::encounterstate::SharedStore<SharedStatePayload>();
        StateKey const key{0x565,3,181};
        std::uintptr_t original=0;std::uint64_t openingToken=0;
        {
            auto state=shared.Get(key,1000);
            state->goal=71;state->opening=std::make_shared<SharedStatePayload::Clock>();
            openingToken=state->opening->token=shared.NextToken();
            original=reinterpret_cast<std::uintptr_t>(&*state);
        }
        std::mutex gate;std::condition_variable changed;unsigned ready=0,turn=0;
        std::vector<std::uintptr_t> addresses(14);std::vector<std::thread> workers;
        for(unsigned i=0;i<14;++i)
            workers.emplace_back([&,i]
            {
                {
                    std::unique_lock<std::mutex> lock(gate);++ready;changed.notify_all();
                    changed.wait(lock,[&]{return ready==14 && turn==i;});
                }
                if(i%2)addresses[i]=PeerTouch(key,1001+i);
                else
                {
                    auto state=shared.Find(key,1001+i);
                    if(state && state->goal==71 && state->opening && state->opening->token==openingToken)
                    {++state->visits;++state->opening->edges;addresses[i]=reinterpret_cast<std::uintptr_t>(&*state);}
                }
                {std::lock_guard<std::mutex> lock(gate);++turn;}changed.notify_all();
            });
        for(auto& worker:workers)worker.join();
        workers.clear();
        for(auto address:addresses)CheckState(address==original,"worker/TU handoff lost the preparation or opening");
        {
            auto state=shared.Find(key,1100);
            CheckState(state->visits==14 && state->opening->edges==14,"combat edges were split across workers");
            auto nested=shared.Find(key,1100);
            CheckState(&*nested==&*state && nested->opening->token==openingToken,"native callback could not reenter the same session");
        }
        for(unsigned i=0;i<14;++i)
            workers.emplace_back([&,i]
            {
                for(unsigned n=0;n<1000;++n)
                    if(i%2)PeerTouch(key,1200);
                    else {auto state=shared.Find(key,1200);++state->visits;++state->opening->edges;}
            });
        for(auto& worker:workers)worker.join();
        workers.clear();
        {
            auto state=shared.Find(key,1300);
            CheckState(state->visits==14014 && state->opening->edges==14014,"concurrent callbacks lost updates");
        }
        for(StateKey other:std::vector<StateKey>{{0x566,3,181},{0x565,4,181},{0x565,3,182}})
        {
            CheckState(!shared.Find(other,1400),"map, instance or raid leaked another session");
            auto state=shared.Get(other,1400);
            CheckState(state->goal==-1 && !state->opening,"new scope inherited old goals or clock");
        }
        std::promise<void> independent;auto completed=independent.get_future();std::thread different;
        bool progressed=false;
        {
            auto held=shared.Find(key,1500);
            different=std::thread([&]{auto other=shared.Get({0x777,9,42},1500);other->goal=99;independent.set_value();});
            progressed=completed.wait_for(std::chrono::seconds(2))==std::future_status::ready;
        }
        different.join();CheckState(progressed,"one encounter locked unrelated instances");

        StateStore lifecycle;
        std::uint64_t oldToken=0;
        {
            auto state=lifecycle.Get(key,100);state->goal=95;
            state->opening=std::make_shared<SharedStatePayload::Clock>();
            oldToken=state->opening->token=lifecycle.NextToken();
        }
        CheckState(!lifecycle.Find(key,30100),"inactive session survived its lifetime");
        {
            auto state=lifecycle.Get(key,30100);
            CheckState(state->goal==-1 && !state->opening,"expired encounter reused an old target or clock");
            CheckState(lifecycle.NextToken()!=oldToken,"old scheduled callback matched a new opening");
        }
        {
            auto held=lifecycle.Get({0x888,8,8},100);
            auto callback=lifecycle.Find({0x888,8,8},30100);
            CheckState(callback && &*callback==&*held,"cleanup invalidated an active lease");
        }
        CheckState(!lifecycle.Find({0x888,8,8},60100),"released lease prevented expiration");
        {
            auto state=lifecycle.Get({0x999,9,9},0xfffffff0u);state->goal=71;
        }
        {auto state=lifecycle.Find({0x999,9,9},0x3d8u);CheckState(state && state->goal==71,"timer wrap discarded a fresh session");}
        CheckState(!lifecycle.Find({0x999,9,9},0x7cf0u),"timer wrap prevented expiration");
        {auto state=lifecycle.Get({0xaaa,10,10},10000);state->goal=71;}
        {auto state=lifecycle.Find({0xaaa,10,10},9990);CheckState(state && state->goal==71,"late worker timestamp expired current state");}
        CheckState(!lifecycle.Find({0xaaa,10,10},40000),"late timestamp extended or rewound the lifetime");
        CheckState(MaulgarPolicyMain()==0,"production Maulgar policy fixture failed");
        std::cout<<"MaulgarSharedState: "<<checks<<" checks passed; 14 workers, two translation units, 14014 shared updates\n";
        return 0;
    }
    catch(std::exception const& error)
    {std::cerr<<"MaulgarSharedState failed at check "<<checks<<": "<<error.what()<<'\n';return 1;}
}
#endif
