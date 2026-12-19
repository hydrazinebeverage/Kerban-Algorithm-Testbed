#include <ksp/orbit.hpp>
#include <ksp/staging.hpp>
#include <iostream>
#include <numbers>
using namespace ksp::orbit;
namespace stage=ksp::staging;

// Toy KSC flight in Kerbin's equatorial plane. Exercises the guidance with
// changing acceleration, air drag, and a gap between two propulsion stages.
// These are simulation inputs, not assumptions about the player's ship.
struct Toy {
    static constexpr double mu=3.5316e12,radius=600000;
    double r=radius+80,t=0,vr=0,v=174.95,m=30000,pitch=90,upper=0;
    double ap=80,pe=-599000,eta=0;
    double upperThrust=140000;
    // Boosters exhaust at different times, but leave together. Propulsion
    // changes only when the corresponding staging request actually arrives.
    int current=6;
    stage::Inventory ship{6,{{5,{3,2}},{4,{0,0,2}},{3,{0,0,1}},{2,{1}},{1,{0,0,1}}},
                           {{5,4},{5,4},{5,3},{2,1}}};
    stage::Sequencer seq{ship,0};
    double engine(int i) const {
        if(i==3)return current==2?upperThrust:0;
        if(i==2)return current<=5 && current>=4 && t<98?370000:0;
        return current==5 && t<71+i?70000:0;
    }
    double thrust() const {return engine(0)+engine(1)+engine(2)+engine(3);}
    double isp() const {return t<72?278:current>2?300:340;}
    Sample sample()const{return {t,r-radius,vr,ap,pe,eta,m,thrust(),thrust()?isp():std::nan("")};}
    void stageIfReady() {
        auto read=[&](int i){double x=engine(i);return stage::Reading{x,x==0,x>0};};
        if(seq.ready(t,.4,.6,true,true,read)) {
            seq.sent(t);
            --current;
            if(current==4)m-=1400;
            if(current==3)m-=2400;
            seq.sync(current,t);
        }
    }
    void step(double dt,Demand u) {
        double next=t+dt;
        if(u.throttle>0)stageIfReady();
        double force=thrust()*u.throttle;
        double dm=force*dt/(isp()*9.80665);
        if(current==2)upper+=dm;
        if(upper>6000)throw std::runtime_error("Out of fuel");
        pitch+=std::clamp((u.pitch-pitch)*dt/.45,-18*dt,18*dt);
        double a=pitch*std::numbers::pi/180;
        double east=v-174.95*r/radius;
        double drag=1.8*std::exp(-(r-radius)/5600)*std::hypot(east,vr)/m;
        double radial=force*std::sin(a)/m+v*v/r-mu/(r*r)-drag*vr;
        double along=force*std::cos(a)/m-v*vr/r-drag*east;
        r+=dt*(vr+.5*dt*radial);vr+=dt*radial;v+=dt*along;
        t=next;m-=dm;
        double major=1/(2/r-(v*v+vr*vr)/mu);
        double ecc=std::sqrt(std::max(0.,1-(v*r)*(v*r)/(mu*major)));
        ap=major*(1+ecc)-radius;pe=major*(1-ecc)-radius;
        double E=std::atan2(r*vr/std::sqrt(mu*major),1-r/major);
        eta=(std::numbers::pi-E+ecc*std::sin(E))*std::sqrt(major*major*major/mu);
    }
};

#define CHECK(x) do { if(!(x))throw std::runtime_error(#x); } while(0)
static void fly(Settings cfg, double upperThrust, double dt) {
    Toy k;
    k.upperThrust=upperThrust;
    Flight f{k.radius,k.mu,70000,80};
    bool turn=false,coast=false,burn=false,gap=false;
    for(int i=0;i<20000;++i) {
        auto u=f.update(k.sample(),cfg);
        CHECK(u.throttle>=0 && u.throttle<=cfg.maxThrottle && std::abs(u.pitch)<=90);
        if(f.phase==Phase::Rise)CHECK(u.pitch==90);
        if(f.phase==Phase::Turn && u.pitch<90)turn=true;
        if(k.current==3 && !k.thrust())gap=true;
        if(f.phase==Phase::Coast) {
            CHECK(u.throttle==0 && turn && u.remaining>0);
            coast=true;
        }
        if(f.phase==Phase::Circularize) {
            CHECK(coast && u.throttle>0);
            burn=true;
        }
        if(f.phase==Phase::Complete) {
            CHECK(k.current==2 && k.seq.index==4 && !k.seq.next());
            CHECK(gap && burn && u.throttle==0 && k.pe>=cfg.target-cfg.tolerance && k.ap<=cfg.target+cfg.tolerance);
            std::cout<<"t="<<k.t<<" Ap="<<k.ap<<" Pe="<<k.pe<<"\n";
            return;
        }
        k.step(dt,u);
    }
    throw std::runtime_error("Orbit not reached");
}
static void reject(Sample s, Settings c={}) {
    Flight f{Toy::radius,Toy::mu,70000,80};
    try {f.update(s,c);}catch(const std::runtime_error&) {return;}
    throw std::runtime_error("Expected guidance to refuse the sample");
}
int main() {
    try {
        fly({},140000,.05);
        Settings cfg;
        cfg.exponent=.6;
        fly(cfg,160000,.1);
        cfg.exponent=.7;cfg.target=85000;
        fly(cfg,135000,.05);
        auto s=Toy{}.sample();
        cfg.target=72000;reject(s,cfg);
        cfg=Settings{};cfg.turnStart=cfg.turnEnd;reject(s,cfg);
        s.time=1;s.vs=-50;reject(s);
        s.vs=0;s.time=20;reject(s);
        s.time=1000;s.alt=500;reject(s);
        s.time=1;s.ap=200000;reject(s);
        s.ap=std::nan("");reject(s);
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
