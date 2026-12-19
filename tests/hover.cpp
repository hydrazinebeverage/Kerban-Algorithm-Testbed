#include "task.hpp"
#include <ksp/hover.hpp>
#include <iostream>
using namespace lab;
#define CHECK(x) do { if(!(x))throw std::runtime_error(#x); } while(0)

static void trial(bool retarget) {
    Bus bus; Status status;status.demo=true;
    auto sim=simulation();
    Task task{bus,status,fs::current_path()};
    task.load(prepare(task.root,{"hover.exe"},bus));
    task.start(sim.get());
    ksp::State s;
    s.mass=1000;s.gravity=9.81;s.available_thrust=retarget?16000:24000;
    double start=s.altitude=retarget?1200:85,peak=0,stable=0,since=0;
    int i=0;
    while(task.running() && i++<2500) {
        s.dt=retarget && i%5==0?.1:.05;s.ut+=s.dt;
        if(retarget && i==460)task.parameter({"param","set","hover.target_height","65"});
        if(retarget && i==800)s.vertical_speed-=8;
        Values v;
        task.tick(*sim,s,v);
        double t=v.at("cmd.throttle");
        CHECK(0<=t && t<=1);
        CHECK(std::abs(s.altitude-start-v.at("height_above_pad"))<1e-8);
        bool changed=retarget && i==460;
        if(changed || std::abs(v.at("height_error"))>2)since=0;
        else if(!since)since=s.ut;
        stable=v.at("stable_s");
        if(changed)CHECK(stable==0);
        CHECK(stable<=s.ut-since+1e-6);
        peak=std::max(peak,s.altitude-start);
        s.input.throttle=t;
        s.vertical_speed+=(s.available_thrust/s.mass*t-s.gravity-.1*s.vertical_speed)*s.dt;
        s.altitude+=s.vertical_speed*s.dt;
        if(retarget)s.mass-=.25*t;
    }
    std::cout<<"t="<<s.ut<<" height="<<s.altitude-start<<" peak="<<peak<<" hold="<<stable<<"\n";
    CHECK(!task.running() && stable>=30);
    CHECK(status.metrics.at("hover.qualified")==1 && status.metrics.at("hover.best_hold_s")>=30);
    CHECK(std::abs(s.altitude-start-(retarget?65:100))<.35);
    CHECK(peak<103);
}
int main() {
    try {
        trial(false);trial(true);
        ksp::hover::Controller ctl;
        ksp::hover::Settings cfg;
        for(int i=0;i<300;++i) {
            auto cmd=ctl.step(cfg,.05,0,0,9.81,10.1,i<100);
            CHECK(cmd.i==0 && cmd.throttle==1);
        }
        try {ctl.step(cfg,.05,0,0,9.81,9);return 2;}catch(const std::runtime_error&){}
        try {ctl.step(cfg,1,0,0,9.81,15);return 3;}catch(const std::runtime_error&){}
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
