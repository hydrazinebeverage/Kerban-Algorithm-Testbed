#include "task.hpp"
#include <iostream>
using namespace lab;
#define CHECK(x) if(!(x)) throw std::runtime_error(#x)
int main() {
    try {
        Bus b; Status s; s.demo=true;
        auto src=simulation();
        Task task{b,s,fs::current_path()};
        task.load(prepare(task.root,{"throttle.exe","observe.exe"},b));
        task.start(src.get());
        ksp::State state; state.dt=1;
        auto step=[&](){Values v;state.ut+=1;task.tick(*src,state,v);return v;};
        CHECK(step().at("cmd.throttle")==.45);
        task.parameter(split("param set throttle.level 0.6"));
        CHECK(step().at("cmd.throttle")==.6);
        CHECK(task.running() && task.owned==ksp::Throttle && !task.child);
        CHECK(step().contains("height_km"));
        task.parameter(split("param set observe.duration 3"));
        step();
        task.parameter(split("param rollback v1"));
        step();
        CHECK(s.version==4 && s.params.at("observe.duration")==5);
        step();step();
        CHECK(!task.running() && task.owned==0);
        CHECK(src->poll()->input.throttle==0);
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
}
