#include "task.hpp"
#include <iostream>
using namespace lab;
#define CHECK(x) if(!(x)) throw std::runtime_error(#x)
struct Fake : Source {
    ksp::Inputs values{};
    int writes=0;
    std::optional<ksp::State> poll() override{return {};}
    void write(ksp::Command c) override {++writes;ksp::apply(values,c);}
};
int main(){
    try {
        Timeline clock;
        ksp::State sample;sample.ut=100;
        CHECK(clock.stamp(sample));CHECK(!clock.stamp(sample));
        sample.ut+=.25;CHECK(clock.stamp(sample)&&sample.dt==.25);
        sample.ut=10;
        bool rejected=false;
        try {clock.stamp(sample);} catch(const Lost&){rejected=true;}
        CHECK(rejected);
        Bus b;Status status;status.demo=true;
        Task task{b,status,fs::current_path()};
        for(auto action:{"stop","release","disconnect","cut","invalid","hang","crash"}) {
            std::string a=action;
            Fake src;Values v;sample.dt=.05;
            task.load(prepare(task.root,{"bad_script.exe","observe.exe"},b));task.start(&src);
            task.tick(src,sample,v);
            CHECK(src.values.throttle==.7);
            if(a=="disconnect") task.stop(nullptr,"lost",false);
            else if(a=="invalid"||a=="crash"||a=="hang") {
                if(a=="hang"||a=="crash") task.parameter({"param","set","bad_script.mode",a=="hang"?"1":"2"});
                bool caught=false;
                try{task.tick(src,sample,v);}catch(const std::exception& e){
                    std::cout<<e.what()<<"\n";caught=true; task.stop(&src,"failure",false);
                }
                CHECK(caught);
            } else task.stop(&src,a);
            CHECK(!task.running());
            CHECK(src.values.throttle==((a=="release"||a=="disconnect")?.7:0));
            if(a=="disconnect")CHECK(src.writes==1);
        }
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what();return 1;}
}
