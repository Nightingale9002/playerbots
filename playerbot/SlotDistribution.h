#pragma once
#include "playerbot/SpreadGeometry.h"
#include <map>
#include <utility>

// Fixed formation for a positioned encounter. The seats are computed straight
// from the boss fight point and the standing rule: no candidate pool, no route
// prefilter, no per-member domain and no final sweep.
//
// People are then put on those seats: empty seats first, nearest as the tie
// breaker, at most maxOccupants per seat.
namespace ai { namespace spread {
    // `count` equal angles on `radius` around `center`, starting at `anchorRad`.
    inline std::vector<Point> RingSeats(Point const& center,float radius,unsigned count,float anchorRad)
    {
        std::vector<Point> seats;
        if(!count || !(radius>0))return seats;
        for(unsigned k=0;k<count;++k)
        {
            float const angle=anchorRad+2*Pi*float(k)/float(count);
            Point p;
            p.x=center.x+radius*std::cos(angle);
            p.y=center.y+radius*std::sin(angle);
            p.z=center.z;
            seats.push_back(p);
        }
        return seats;
    }
    struct SeatAssignment
    {
        std::map<unsigned,Point> seats;   // guid -> seat
        unsigned overflow=0;              // members that found no seat
    };
    // members: guid and current position. Loading is balanced by always taking an
    // empty seat before a second occupant, then the closest one.
    inline SeatAssignment AssignSeats(std::vector<std::pair<unsigned,Point>> const& members,
        std::vector<Point> const& seats,unsigned maxOccupants,std::vector<unsigned> load={})
    {
        SeatAssignment out;
        if(members.empty())return out;
        load.resize(seats.size(),0);
        for(auto const& member:members)
        {
            std::size_t best=seats.size();
            unsigned bestLoad=maxOccupants;
            float bestDistance=0;
            for(std::size_t s=0;s<seats.size();++s)
            {
                if(load[s]>=maxOccupants)continue;
                float const d=Distance(member.second,seats[s]);
                if(load[s]<bestLoad || (load[s]==bestLoad && d<bestDistance))
                {
                    best=s;bestLoad=load[s];bestDistance=d;
                }
            }
            if(best==seats.size()){++out.overflow;continue;}
            ++load[best];
            out.seats[member.first]=seats[best];
        }
        return out;
    }
} }
