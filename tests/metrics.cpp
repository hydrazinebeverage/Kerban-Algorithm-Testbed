#include "task.hpp"
#include <iostream>
using namespace lab;
int main() {
    try {
        Bus b; Status s;s.demo=true;
        auto src=simulation();
        Task t{b,s,fs::current_path()};
        t.load(prepare(t.root,{"stats.exe"},b));
        t.parameter(split("param set bias 2"));
        t.start(src.get());
        ksp::State sample;sample.dt=.1;
        auto tick=[&](double x){
            sample.ut+=sample.dt;sample.altitude=x;
            Values v;t.tick(*src,sample,v);
        };
        tick(2);
        if(s.consumed!=Words{"stats.bias"})return 1;
        t.parameter(split("param set bias -2"));
        tick(-5);
        if(s.metrics.at("stats.last")!=-3||s.metrics.at("stats.max")!=4||
           s.metrics.at("stats.min")!=-3||s.metrics.at("stats.mean")!=.5||
           std::abs(s.metrics.at("stats.rms")-std::sqrt(12.5))>1e-10)return 2;
        t.stop(src.get(),"stop");
        t.start(src.get());tick(1);
        if(s.metrics.at("stats.max")!=-1)return 3;
        t.stop(src.get(),"stop");
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what();return 4;}
}
