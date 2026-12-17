#pragma once
#include "script.hpp"

// Only for an upright KSP vessel with engines already enabled.
// The feed-forward term estimates hover throttle using surface gravity.
namespace ksp {
class VerticalSpeed : public Script {
    double seconds=0, integral=0, lastSpeed=0, initial=0, slope=0;
    bool first=true;
    const bool ramp;
public:
    explicit VerticalSpeed(bool ramp):ramp(ramp){}
    void declare_parameters() override {
        param("target_speed",20,-50,150,"m/s");
        param("duration",ramp?10:30,0.1,1800,"s");
        param("kp",0.065,0,1);
        param("ki",0.02,0,1);
        param("kd",0.008,0,1);
    }
    void setup() override {
        initial=state().vertical_speed;
    }
    void update(double dt) override {
        const auto& s=state();
        if(dt<=0 || dt>0.5) throw std::runtime_error("Bad dt: run at 1x");
        if(!(s.available_thrust>0 && s.mass>0 && s.gravity>0))
            throw std::runtime_error("Prepare an upright vessel with active engines first");
        seconds+=dt;
        double target=param("target_speed");
        if(ramp) target=std::lerp(initial,target,std::min(1.,seconds/param("duration")));
        const double speed=s.vertical_speed, error=target-speed;
        const double bias=s.mass*s.gravity/s.available_thrust;
        const double p=param("kp")*error;
        if(first) {
            integral=std::clamp(s.input.throttle-bias-p,-0.5,0.5);
            first=false;
        } else slope+=dt/(0.2+dt)*((speed-lastSpeed)/dt-slope);
        lastSpeed=speed;
        const double d=-param("kd")*slope;
        const double next=std::clamp(integral+param("ki")*error*dt,-0.5,0.5);
        const double raw=bias+p+next+d;
        if(!((raw>1&&error>0)||(raw<0&&error<0))) integral=next;
        throttle(std::clamp(bias+p+integral+d,0.,1.));
        record("target_speed",target);
        record("speed_error",error);
        metric("speed_rmse",error,Stat::RMS);
        metric("peak_error",std::abs(error),Stat::Max);
        record("pid.p",p);record("pid.i",integral);record("pid.d",d);
        if(seconds>=param("duration")) finish();
    }
};
}
