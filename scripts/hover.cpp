// KSP 1 + kRPC 0.8.0. No staging. Use an upright throttleable vessel.
// After qualification KSP stays in hover until release/stop. See FLIGHT.md.
#define KSP_DIRECT
#include <ksp/script.hpp>
#include <ksp/hover.hpp>

class Hover final : public ksp::Script {
    using SC=krpc::services::SpaceCenter;
    SC::Vessel ship;
    SC::AutoPilot pilot;
    std::vector<SC::LaunchClamp> clamps;
    ksp::hover::Controller loop;
    double pad=0;
    bool steering=false;
    void declare_parameters() override {
        ksp::hover::Settings c;
        param("target_height",c.target,1,5000,"m");
        param("height_kp",c.heightKp,.01,2,"1/s");
        param("max_up",c.up,1,100,"m/s");
        param("max_down",c.down,.1,30,"m/s");
        param("kp",c.kp,0,10,"1/s");
        param("ki",c.ki,0,5,"1/s^2");
        param("kd",c.kd,0,2);
        param("band",c.band,.1,50,"m");
        param("hold_s",c.hold,1,600,"s");
    }
    void setup() override {
        auto& s=state();
        pad=s.altitude;
        if(is_demo())return;
        if(!(s.input.throttle<.01 && s.pitch>=85 && std::abs(s.vertical_speed)<1 &&
             s.mass>0 && s.gravity>0 && s.available_thrust>s.mass*s.gravity))
            throw std::runtime_error("Start upright at rest, active liquid engines, TWR > 1, throttle zero");
        auto active=space_center().active_vessel();
        if(!active)throw std::runtime_error("No active KSP vessel");
        ship=*active;
        clamps=ship.parts().launch_clamps();
        pilot=ship.auto_pilot();
        if(pilot.engaged() || ship.control().sas())
            throw std::runtime_error("Switch off SAS and existing autopilot");
        pilot.set_reference_frame(ship.surface_reference_frame());
        pilot.set_target_direction({1,0,0});
        steering=true;
        pilot.set_engaged(true);
        log("Holding local up. Use release to take over without cutting throttle.");
    }
    void update(double dt) override {
        const auto& s=state();
        if(steering && !(s.pitch>60))throw std::runtime_error("Lost upright attitude");
        ksp::hover::Settings c{param("target_height"),param("height_kp"),param("max_up"),
            param("max_down"),param("kp"),param("ki"),param("kd"),param("band"),param("hold_s")};
        double height=s.altitude-pad,error=c.target-height;
        if(!(s.mass>0 && c.target>c.band))
            throw std::runtime_error("Check vessel mass and set target_height above band");
        bool wasQualified=loop.qualified;
        auto cmd=loop.step(c,dt,height,s.vertical_speed,s.gravity,s.available_thrust/s.mass,!clamps.empty());
        if(!clamps.empty()) {
            if(s.elapsed>8)throw std::runtime_error("Insufficient thrust; clamps retained");
            if(s.input.throttle>.01 && ship.thrust()>s.mass*s.gravity) {
                if(space_center().active_vessel()!=ship)throw std::runtime_error("Active vessel changed");
                for(auto& clamp:clamps)clamp.release();
                clamps.clear();
                log("Clamps released");
            }
        }
        throttle(cmd.throttle);
        record("height_above_pad",height);record("target_height",c.target);
        record("height_error",error);record("target_speed",cmd.targetSpeed);
        record("pid.p",cmd.p);record("pid.i",cmd.i);record("pid.d",cmd.d);
        record("hover_bias",cmd.bias);record("stable_s",loop.stable);
        metric("qualified",loop.qualified?1:0);
        metric("best_hold_s",loop.stable,ksp::Stat::Max);
        metric("overshoot_m",std::max(0.,-error),ksp::Stat::Max);
        metric("height_error_m",error);
        if(loop.stable>0)metric("in_band_rmse_m",error,ksp::Stat::RMS);
        if(loop.qualified && !wasQualified) {
            if(is_demo()) {log("Hover target achieved");finish();}
            else log("Hover target achieved. Still hovering. Type release for manual takeover.");
        }
    }
    void on_stop() override {
        if(steering)pilot.set_engaged(false);
    }
};
KSP_SCRIPT(Hover)
