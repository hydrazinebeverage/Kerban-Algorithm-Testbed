#pragma once
#include <ksp/types.hpp>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>

namespace lab {
struct Lost : std::runtime_error { using runtime_error::runtime_error; };
struct Center : Lost {using Lost::Lost;};
struct Source {
    virtual bool atCenter(){return false;}
    std::string vessel, body;
    bool paused=false, demo=false;
    virtual std::optional<ksp::State> poll()=0;
    virtual void write(ksp::Command cmd)=0;
    virtual ~Source()=default;
};
std::unique_ptr<Source> connectGame();
std::unique_ptr<Source> simulation();
struct Timeline {
    std::optional<ksp::State> first, last;
    bool stamp(ksp::State& s) {
        if (!std::isfinite(s.ut) || !std::isfinite(s.vertical_speed) ||
            !std::isfinite(s.altitude)) throw Lost("Invalid telemetry");
        if (last && s.ut < last->ut) throw Lost("UT decreased: possible save change");
        if (last && s.ut == last->ut) return false;
        if (!first) first=s;
        s.dt=last ? s.ut-last->ut : 0;
        s.elapsed=s.ut-first->ut;
        for(int i=0;i<3;++i) s.displacement[i]=s.position[i]-first->position[i];
        last=s;
        return true;
    }
};
}
