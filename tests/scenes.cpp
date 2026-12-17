#include "lab.hpp"
#include <iostream>
#include <windows.h>
using namespace lab;
namespace {
std::atomic_bool center{},rewindUT{},loading{};
std::atomic_int writes{},opens{};
struct Flight final:Source {
    int ut=100;
    Flight(){vessel="test";++opens;}
    bool atCenter() override {return center;}
    std::optional<ksp::State> poll() override {
        if(center)throw Lost("Left flight");
        ksp::State state;
        if(rewindUT.exchange(false))ut=0;
        state.ut=.05*++ut;
        return state;
    }
    void write(ksp::Command) override {++writes;}
};
std::unique_ptr<Source> connectFake() {
    if(loading)throw Lost("Loading save");
    return std::make_unique<Flight>();
}
}
int main(){
    Bus bus;
    auto root=fs::current_path()/"scratch"/("scenes-"+std::to_string(GetTickCount64()));
    std::jthread worker(runEngine,std::ref(bus),root,connectFake);
    Status s;
    std::optional<Review> review;
    auto waitFor=[&](auto condition){
        auto until=Clock::now()+8s;
        while(Clock::now()<until){
            auto e=bus.receive(s);
            if(e.review)review=std::move(e.review);
            for(auto& m:e.messages)std::cout<<m<<"\n";
            if(condition())return;
            Sleep(5);
        }
        throw std::runtime_error("State transition timed out");
    };
    try {
        bus.send("connect"); bus.send("exp new scenes");
        bus.send("load \""+utf8(fs::current_path()/"scripts/throttle.exe")+"\"");
        waitFor([&]{return !s.loaded.empty();});
        int group=s.groupId;
        bus.send("param set duration 60"); bus.send("run");
        waitFor([&]{return s.armed && writes>=2;});
        int first=s.run;
        rewindUT=true;
        waitFor([&]{return s.waiting && !s.armed && s.vessel.empty();});
        auto before=writes.load();
        loading=true;
        bus.send("param set level 0.83");bus.send("retry");
        waitFor([&]{return s.version==3 && s.waiting;});
        if(writes!=before||s.groupId!=group||opens!=1)throw std::runtime_error("Old flight reused");
        loading=false;bus.send("retry");
        waitFor([&]{return s.run!=first && s.armed && writes>before;});
        if(s.groupId!=group||s.params.at("throttle.level")!=.83||opens!=2)
            throw std::runtime_error("Retry state lost");
        rewindUT=true;
        waitFor([&]{return s.waiting;});
        center=true;
        waitFor([&]{return !s.groupId && review && !s.waiting;});
        if(review->group!=group||review->trials.size()!=2||review->trials.back().params.at("throttle.level")!=.83)
            throw std::runtime_error("Unexpected group");
        bus.confirm(group,{first});
        bus.quit=true;worker.join();
        if(bus.receive(s).resolved!=group)throw std::runtime_error("Pending confirmation lost on exit");
        return 0;
    }catch(const std::exception& e){bus.quit=true;std::cerr<<e.what();return 1;}
}
