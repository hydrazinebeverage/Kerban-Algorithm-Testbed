// KSPController 1.1 / kRPC 0.8.0. Activate the liquid engines at zero
// throttle first. Keep the launch clamps attached. No staging calls.
#define KSP_DIRECT
#include <ksp/script.hpp>
#include <vector>

class Sounding final : public ksp::Script {
    using SC = krpc::services::SpaceCenter;
    enum class Phase { Zero, Ramp, Thrust, Climb, East, Prograde, Flying };
    Phase phase = Phase::Zero;
    SC::Vessel ship;
    SC::Control control;
    SC::AutoPilot pilot;
    std::vector<SC::LaunchClamp> clamps;
    double pad = 0, since = 0;
    bool steering = false, waitingReported = false;

    void declare_parameters() override {
        param("ramp_s", 1.0, 0.2, 5.0, "s");
        param("turn_height", 50.0, 10.0, 10000.0, "m");
        param("east_pitch", 85.0, 80.0, 89.0, "deg");
    }
    void setup() override {
        auto active = context().space_center().active_vessel();
        if (!active) throw std::runtime_error("No active vessel");
        ship = *active;
        clamps = ship.parts().launch_clamps();
        if (clamps.empty()) throw std::runtime_error("No launch clamps attached");
        control = ship.control();
        pilot = ship.auto_pilot();
        if (pilot.engaged()) throw std::runtime_error("Disengage the existing autopilot first");
        if (!(state().available_thrust > 0))
            throw std::runtime_error("Activate liquid engines at zero throttle first");
        pad = state().altitude;
    }

    void update(double) override {
        const auto& s = state();
        const double age = s.elapsed - since;
        metric("max_height_m",s.altitude-pad,ksp::Stat::Max);
        metric("top_speed_mps",s.speed,ksp::Stat::Max);
        record("height_above_pad", s.altitude - pad);
        record("launch_phase", static_cast<int>(phase));
        switch (phase) {
        case Phase::Zero:
            throttle(0);
            if (s.elapsed > 2) throw std::runtime_error("Zero throttle not confirmed");
            if (s.elapsed > 0 && s.input.throttle < 0.01) {
                since = s.elapsed;
                phase = Phase::Ramp;
            }
            break;
        case Phase::Ramp:
            throttle(std::min(1.0, age / param("ramp_s")));
            if (age >= param("ramp_s")) {
                since = s.elapsed;
                consumed("ramp_s");
                phase = Phase::Thrust;
            }
            break;
        case Phase::Thrust:
            throttle(1);
            if (age > 5) throw std::runtime_error("Insufficient thrust. Clamps retained.");
            if (s.input.throttle < 0.99 || !(ship.thrust() > s.mass * s.gravity)) break;
            if (space_center().active_vessel() != ship) throw std::runtime_error("Vessel changed");
            for (auto& clamp : clamps) clamp.release();
            log("Clamps released");
            phase = Phase::Climb;
            break;
        case Phase::Climb:
            throttle(1);
            if (!steering && s.vertical_speed > 1) {
                pilot.set_reference_frame(ship.surface_reference_frame());
                pilot.set_target_direction({1, 0, 0}); // local up
                pilot.set_engaged(true);
                steering = true;
            }
            if (steering && s.altitude - pad >= param("turn_height")) {
                pilot.target_pitch_and_heading(param("east_pitch"), 90);
                consumed("turn_height");
                consumed("east_pitch");
                metric("turn_at_m",s.altitude-pad);
                phase = Phase::East;
                log("Turning east, heading 090");
            }
            break;
        case Phase::East:
            throttle(1);
            if (s.horizontal_speed >= 1 && std::abs(s.heading - 90) < 10 && s.pitch < 89.5) {
                pilot.set_engaged(false);
                steering = false;
                control.set_speed_mode(SC::SpeedMode::surface);
                control.set_sas(true);
                since = s.elapsed;
                phase = Phase::Prograde;
            }
            break;
        case Phase::Prograde:
            // SAS modes can be unavailable while clamped or during the switch.
            throttle(1);
            if (!control.sas() || !control.available_sas_modes().contains(SC::SASMode::prograde)) {
                if (age >= 2 && !waitingReported) {
                    log("Waiting for prograde SAS. Full throttle active. Use release for manual control.");
                    waitingReported = true;
                }
                break;
            }
            control.set_sas_mode(SC::SASMode::prograde);
            log("Surface prograde SAS. Full throttle until stop or release.");
            // Keep the SDK task alive. finish() would cut the throttle.
            phase = Phase::Flying;
            break;
        case Phase::Flying:
            throttle(1);
            break;
        }
    }

    void on_stop() override {
        if (steering) pilot.set_engaged(false);
    }
};
KSP_SCRIPT(Sounding)
