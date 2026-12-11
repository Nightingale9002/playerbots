#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <utility>

namespace ai::encounterstate
{
    struct Key
    {
        std::uintptr_t map;
        std::uint32_t instance,owner;
        bool operator<(Key const& other) const
        {return std::tie(map,instance,owner)<std::tie(other.map,other.instance,other.owner);}
    };

    // Map updates can migrate between workers. A lease keeps one encounter's
    // state alive and locked, including native callbacks made during a cast.
    template<class State> class Store
    {
        struct Entry { std::recursive_mutex mutex;State state; };
        struct Record { std::shared_ptr<Entry> entry;std::uint32_t touched; };
    public:
        class Access
        {
            friend class Store;
            std::shared_ptr<Entry> entry;
            std::unique_lock<std::recursive_mutex> lock;
            explicit Access(std::shared_ptr<Entry> value):entry(std::move(value)),lock(entry->mutex) {}
        public:
            Access()=default;
            Access(Access&&)=default;
            Access& operator=(Access&&)=delete;
            explicit operator bool() const {return bool(entry);}
            State* operator->() const {return &entry->state;}
            State& operator*() const {return entry->state;}
        };

        Access Find(Key const& key,std::uint32_t now) {return Acquire(key,now,false);}
        Access Get(Key const& key,std::uint32_t now) {return Acquire(key,now,true);}
        std::uint64_t NextToken() {return tokens.fetch_add(1,std::memory_order_relaxed)+1;}

    private:
        static constexpr std::uint32_t lifetime=30000;
        std::mutex mutex;
        std::map<Key,Record> entries;
        std::atomic<std::uint64_t> tokens{0};

        Access Acquire(Key const& key,std::uint32_t now,bool create)
        {
            std::shared_ptr<Entry> entry;
            {
                std::lock_guard<std::mutex> guard(mutex);
                if(create)
                {
                    for(auto it=entries.begin();it!=entries.end();)
                        if(std::int32_t(now-it->second.touched)>=std::int32_t(lifetime) && it->second.entry.use_count()==1)
                            it=entries.erase(it);
                        else ++it;
                }
                auto it=entries.find(key);
                if(it!=entries.end() && std::int32_t(now-it->second.touched)>=std::int32_t(lifetime) && it->second.entry.use_count()==1)
                {entries.erase(it);it=entries.end();}
                if(it==entries.end())
                {
                    if(!create)return {};
                    it=entries.emplace(key,Record{std::make_shared<Entry>(),now}).first;
                }
                if(std::int32_t(now-it->second.touched)>0)it->second.touched=now;
                entry=it->second.entry;
            }
            // Never wait for an encounter while holding the registry lock:
            // other instances must remain independent and callbacks reenter.
            return Access(std::move(entry));
        }
    };

    template<class State> inline Store<State>& SharedStore()
    {
        static Store<State> store;
        return store;
    }
}
