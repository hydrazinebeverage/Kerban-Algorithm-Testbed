#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace ksp::staging {
// KSP counts down. current_stage() is the last fired number, not the next one.
// Motor indices refer to the immutable preflight inventory.
struct Motor { int ignite,detach; };
struct Slot {
    int engines=0,clamps=0,separators=0,other=0;
};
struct Inventory {
    int current=0;
    std::map<int,Slot> slots;
    std::vector<Motor> motors;
};
enum class Kind { Launch, Release, Boosters, Core, Ignite };
struct Event {
    int number;
    Kind kind;
    std::vector<int> drop;
    int ignite=0;
    std::string label() const {
        switch(kind) {
        case Kind::Launch:return "launch";
        case Kind::Release:return "release clamps";
        case Kind::Boosters:return "strap-on separation";
        case Kind::Core:return "core separation";
        case Kind::Ignite:return "upper ignition";
        }
        throw std::logic_error("Invalid event");
    }
};
using Plan=std::vector<Event>;
inline Plan plan(const Inventory& inv,int floor) {
    if(inv.current<=0 || floor<0 || floor>=inv.current)
        throw std::runtime_error("Check stage_floor and current stage");
    int lowest=inv.current,clamps=0;
    for(auto& [n,s]:inv.slots) {
        if(n<inv.current && n>=floor && s.engines)lowest=std::min(n,lowest);
        clamps+=s.clamps;
    }
    Plan events;
    int live=0;
    for(int n=inv.current-1;n>=floor;--n) {
        auto fail=[&](std::string why){
            throw std::runtime_error("Stage "+std::to_string(n)+": "+why);
        };
        Slot slot;
        if(auto it=inv.slots.find(n);it!=inv.slots.end())slot=it->second;
        Event event{n,Kind::Launch,{},slot.engines};
        int starts=0;
        for(int i=0;i<int(inv.motors.size());++i) {
            auto m=inv.motors[i];
            if(m.ignite==n) {
                ++starts;
                if(m.detach>=n)fail("invalid engine separation order");
            }
            if(m.detach==n && m.ignite>n && m.ignite<inv.current)event.drop.push_back(i);
        }
        int dropped=int(event.drop.size());
        // Never pursue a final payload separation. A late strap-on release
        // remains valid if at least one previously ignited motor stays attached.
        bool onPad=clamps>0;
        if(n<lowest && !onPad && !events.empty() && (!dropped || live<=dropped))break;
        if(starts!=slot.engines)fail("engine inventory changed");
        if(slot.other)fail("unknown or mixed actions; edit KSP staging or raise stage_floor");
        if(slot.clamps && slot.clamps!=clamps)fail("put all launch clamps in one stage");
        if(events.empty()) {
            if(!starts || dropped || slot.separators)fail("start from a fresh engine ignition stage");
        } else if(onPad) {
            if(!slot.clamps || dropped || slot.separators)fail("release clamps with or immediately after ignition");
            event.kind=Kind::Release;
        } else if(dropped) {
            if(dropped>live)fail("invalid motor inventory");
            if(!slot.separators || slot.separators>dropped)fail("unmatched decoupler(s)");
            event.kind=live>dropped?Kind::Boosters:Kind::Core;
        } else if(!live && starts && !slot.separators) {
            event.kind=Kind::Ignite;
        } else fail("unrecognized staging action; do not skip or combine payload events");
        live+=starts-dropped;
        clamps-=slot.clamps;
        events.push_back(event);
    }
    if(clamps || !live)throw std::runtime_error("No complete launch sequence above stage_floor");
    return events;
}

struct Reading { double thrust=0;bool flameout=false,hasFuel=true; };
struct Sequencer {
    Plan events;
    size_t index=0;
    std::vector<bool> lit;
    double drySince=-1,issued=-1,lastConfirmed=-1;
    bool waiting=false;
    int expected;
    Sequencer(const Inventory& inv,int floor)
        :events(plan(inv,floor)),lit(inv.motors.size()),expected(inv.current) {}
    const Event* next() const {return index<events.size()?&events[index]:nullptr;}
    // A write is never retried. Only an observed decrement enables the next action.
    bool sync(int current,double now) {
        if(waiting && current==expected-1) {
            waiting=false;expected=current;++index;
            lastConfirmed=now;drySince=-1;
            return true;
        }
        if(current!=expected)throw std::runtime_error("KSP stage changed outside script");
        if(waiting && now-issued>2)throw std::runtime_error("Stage not confirmed; no retry");
        return false;
    }
    void sent(double now) {
        if(waiting || !next() || next()->number!=expected-1)throw std::logic_error("Invalid stage request");
        waiting=true;issued=now;
    }
    template<class Read>
    bool ready(double now,double confirm,double gap,bool padReady,bool releaseReady,Read read) {
        auto e=next();
        if(waiting || !e)return false;
        if(e->kind==Kind::Launch)return padReady;
        bool spaced=now-lastConfirmed>=gap;
        if(e->kind==Kind::Release)return spaced && releaseReady;
        if(e->kind==Kind::Ignite)return spaced;
        bool dry=true;
        for(int i:e->drop) {
            auto r=read(i);
            if(!std::isfinite(r.thrust))throw std::runtime_error("Invalid engine reading");
            if(r.thrust>1)lit.at(i)=true;
            if(!lit.at(i) || r.thrust>1 || (!r.flameout && r.hasFuel))dry=false;
        }
        if(!dry)drySince=-1;
        else if(drySince<0)drySince=now;
        return dry && spaced && now-drySince>=confirm;
    }
};
}
