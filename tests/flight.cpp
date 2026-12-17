#include "task.hpp"
#include "attitude.hpp"
#include <iostream>
using namespace lab;
#define CHECK(x) if(!(x)) throw std::runtime_error(#x)
int main() {
    try {
        Bus b;Status s;s.demo=true;auto src=simulation();
        Task task{b,s,fs::current_path()};
        task.load(prepare(task.root,{"ascent.exe","hold_speed.exe"},b));task.start(src.get());
        ksp::State state;state.dt=.05;state.mass=1000;state.gravity=9.81;
        state.available_thrust=24000;state.input.throttle=.42;
        int count=0;double last=0;
        while(task.running() && count<850) {
            state.ut+=state.dt;
            Values v;
            task.tick(*src,state,v);
            double t=v.at("cmd.throttle");
            CHECK(t>=0 && t<=1);
            if(s.task=="hold_speed" && count<205) CHECK(std::abs(t-last)<.1);
            state.input.throttle=t;last=t;
            state.vertical_speed+=(24*t-state.gravity-.1*state.vertical_speed)*state.dt;
            ++count;
        }
        std::cout<<count<<" samples. Final simulated speed "<<state.vertical_speed<<" m/s\n";
        CHECK(s.run==1 && s.metrics.contains("ascent.speed_rmse") && s.metrics.contains("hold_speed.peak_error"));
        CHECK(count>=798 && count<=803 && !task.running());
        CHECK(std::abs(state.vertical_speed-20)<.1);
        auto v=local(demoRotation(0,90,0),{0,0,1});
        CHECK(std::abs(v[1]-1)<1e-6);
        v=local(demoRotation(90,0,0),{1,0,0});
        CHECK(std::abs(v[1]-1)<1e-6);
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what();return 1;}
}
