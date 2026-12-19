#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ksp::hover {
// Outer loop in metres. Inner PID acts on vertical speed, with derivative
// on the measured speed so changing the height target causes no D kick.
struct Settings {
    double target=100, heightKp=.42, up=12, down=5;
    double kp=1.9, ki=.38, kd=.12;
    double band=2, hold=30;
};
struct Command {
    double throttle, targetSpeed, p, i, d, bias;
};
struct Controller {
    double integral=0, acceleration=0, previous=0, stable=0;
    Settings last{};
    bool started=false, qualified=false;
    Command step(const Settings& c, double dt, double height, double speed,
                 double gravity, double maxAccel, bool clamped=false) {
        if(!(dt>0 && dt<=.5 && gravity>0 && maxAccel>gravity &&
             std::isfinite(height) && std::isfinite(speed) && std::isfinite(maxAccel)))
            throw std::runtime_error("Hover requires 1x, valid telemetry and TWR > 1");
        double error=c.target-height;
        double target=std::clamp(c.heightKp*error,-c.down,c.up);
        double dv=target-speed;
        bool changed=c.target!=last.target || c.band!=last.band || c.hold!=last.hold;
        if(!started || changed || clamped || std::abs(error)>c.band)stable=0;
        else if(std::abs(last.target-previousHeight)<=last.band)stable+=dt;
        if(changed)qualified=false;
        qualified=qualified || stable>=c.hold;
        if(started)acceleration+=dt/(.2+dt)*((speed-previous)/dt-acceleration);
        previous=speed;previousHeight=height;started=true;last=c;
        // Work in acceleration units, then normalize by current thrust/mass.
        // Do not wind up on the clamps, during a saturated climb or a target edit.
        if(changed || c.ki==0 || clamped)integral=0;
        double p=c.kp*dv,d=-c.kd*acceleration;
        double next=std::clamp(integral+c.ki*dv*dt,-.3*gravity,.3*gravity);
        double raw=gravity+p+d+next;
        if(!clamped && !((raw>maxAccel && dv>0) || (raw<0 && dv<0)))integral=next;
        return {std::clamp((gravity+p+d+integral)/maxAccel,0.,1.),target,
                p/maxAccel,integral/maxAccel,d/maxAccel,gravity/maxAccel};
    }
private:
    double previousHeight=0;
};
}
