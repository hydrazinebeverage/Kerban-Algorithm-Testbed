// KSP 1 + kRPC 0.8.0. Start on an unstaged KSC launch pad.
// The default run is an inventory report only. See FLIGHT.md before arming.
#define KSP_DIRECT
#include <ksp/script.hpp>
#include <ksp/orbit.hpp>
#include <ksp/staging.hpp>
#include <krpc/function_stream.hpp>
#include <set>

namespace stage=ksp::staging;
namespace orbit=ksp::orbit;
using SC=krpc::services::SpaceCenter;
using std::to_string;

class OrbitLaunch final : public ksp::Script {
    // Monitor each motor separately. Streams on discarded parts can end,
    // so never sample a motor again after its actual decouple stage.
    struct EngineCheck {
        krpc::Stream<float> thrust;
        krpc::Stream<bool> out,fuel;
        explicit EngineCheck(SC::Engine e):thrust(e.thrust_stream()),
            out(e.flameout_stream()),fuel(e.has_fuel_stream()) {}
        stage::Reading read(){return {thrust(),out(),fuel()};}
    };
    using Snapshot=std::tuple<double,double,double,double,float>;
    krpc::Stream<Snapshot> telemetry;
    SC::Vessel ship;
    SC::Control control;
    SC::AutoPilot pilot;
    SC::Orbit path;
    stage::Inventory inventory;
    std::vector<SC::Stage> pending;
    std::vector<SC::Part> parts;
    std::map<int,std::set<uint64_t>> members;
    std::vector<SC::Engine> engines;
    std::vector<EngineCheck> checks;
    std::optional<stage::Sequencer> sequence;
    orbit::Flight flight{};
    int floor=0,scanning=-1;
    bool inspect=true,steering=false,prepared=false;
    double armedAt=0,launchedAt=-1,lastPitch=90,noPower=-1;
    int clampCount=0;
    size_t reported=0;
    void declare_parameters() override {
        orbit::Settings c;
        param("inspect_only",1,0,1,"0/1");
        param("stage_floor",0,0,99,"stage");
        param("dry_confirm",.4,.1,5,"s");
        param("stage_gap",.6,.2,5,"s");
        param("target_alt",c.target,71000,300000,"m ASL");
        param("tolerance",c.tolerance,200,10000,"m");
        param("turn_height",c.turnStart,10,10000,"m");
        param("turn_end",c.turnEnd,15000,90000,"m");
        param("turn_power",c.exponent,.35,1.5);
        param("max_throttle",c.maxThrottle,.3,1);
        param("trim_band",c.trim,200,15000,"m");
        param("burn_lead",c.lead,.1,1);
        param("timeout",c.timeout,180,3600,"s");
    }
    orbit::Settings settings() const {
        return {param("target_alt"),param("tolerance"),param("turn_height"),param("turn_end"),
            param("turn_power"),param("max_throttle"),param("trim_band"),param("burn_lead"),param("timeout")};
    }
    void sameShip() {
        if(space_center().active_vessel()!=ship)throw std::runtime_error("Active vessel changed");
    }
    void setup() override {
        if(is_demo())throw std::runtime_error("orbit requires KSP flight; demo has no native staging");
        if(param("stage_floor")!=std::floor(param("stage_floor"))||
            (param("inspect_only")!=0 && param("inspect_only")!=1))
            throw std::runtime_error("Use an integer stage_floor and inspect_only 0 or 1");
        floor=int(param("stage_floor"));inspect=param("inspect_only")==1;
        consumed("inspect_only");consumed("stage_floor");
        auto active=space_center().active_vessel();
        if(!active)throw std::runtime_error("No active KSP vessel");
        ship=*active;control=ship.control();pilot=ship.auto_pilot();path=ship.orbit();
        inventory.current=control.current_stage();
        pending=ship.stages();
        clampCount=int(ship.parts().launch_clamps().size());
        if(!inspect) {
            auto expr=krpc::services::KRPC::Expression::bind(path._connection);
            auto data=expr.create_tuple({expr.call(space_center().ut_call()),expr.call(path.apoapsis_altitude_call()),
                expr.call(path.periapsis_altitude_call()),expr.call(path.time_to_apoapsis_call()),
                expr.call(ship.specific_impulse_call())});
            telemetry=krpc::add_stream<Snapshot>(data);
            telemetry.set_rate(20);
        }
        log(ship.name()+" | current stage "+to_string(inventory.current)+
            " | next "+to_string(inventory.current-1)+(inspect?" | INSPECT ONLY":" | LAUNCH after scan"));
    }
    // Spread RPCs over multiple updates instead of scanning an entire rocket
    // inside the host's 500 ms tick budget. No control writes during this scan.
    bool scan() {
        if(!parts.empty()) {
            auto p=parts.back();parts.pop_back();
            int n=p.stage();
            if(n==-1)return false;
            if(n!=scanning)throw std::runtime_error("Staging changed while scanning");
            auto& slot=inventory.slots.at(n);
            if(auto e=p.engine()) {
                int drop=p.decouple_stage();
                inventory.motors.push_back({n,drop});
                engines.push_back(*e);++slot.engines;
                log("S"+to_string(n)+" engine "+p.title()+" | drop "+
                    (drop<0?"never":"S"+to_string(drop)));
            } else if(p.launch_clamp())++slot.clamps;
            else if(auto d=p.decoupler();d && d->staged())++slot.separators;
            else {++slot.other;log("S"+to_string(n)+" protected: "+p.title());}
            return false;
        }
        if(scanning>=0) {
            auto& slot=inventory.slots.at(scanning);
            log("S"+to_string(scanning)+" ignition="+to_string(slot.engines)+
                " clamps="+to_string(slot.clamps)+" decouplers="+to_string(slot.separators)+
                " protected="+to_string(slot.other));
            scanning=-1;
        }
        if(pending.empty())return true;
        auto group=pending.back();pending.pop_back();
        int n=group.number();
        if(n>=inventory.current || n<0)return false;
        scanning=n;inventory.slots.try_emplace(n);
        parts=group.parts();
        for(auto& p:parts)members[n].insert(krpc::get_object_id(p));
        return false;
    }
    void preflight() {
        if(!sequence) {
            if(!scan())return;
            int listed=0;
            for(auto& [n,s]:inventory.slots)listed+=s.clamps;
            if(listed!=clampCount)throw std::runtime_error("Unstaged clamp(s); assign all to launch");
            sequence.emplace(inventory,floor);
            metric("planned_stages",double(sequence->events.size()));
        }
        // Keep even long plans within the SDK's per-reply log buffer.
        if(reported<sequence->events.size()) {
            auto& e=sequence->events[reported++];
            log("S"+to_string(e.number)+" "+e.label()+" | drop "+to_string(e.drop.size())+
                ", ignite "+to_string(e.ignite));
            if(reported<sequence->events.size())return;
            if(inspect) {
                log("Read-only scan complete. Check plan, then param set inspect_only 0 and retry.");
                finish();
            }
            return;
        }
        if(checks.size()<engines.size()) {
            checks.emplace_back(engines[checks.size()]);
            return;
        }
        if(!prepared) {
            auto body=path.body();
            if(body.name()!="Kerbin")throw std::runtime_error("This example expects Kerbin");
            flight={body.equatorial_radius(),body.gravitational_parameter(),body.atmosphere_depth(),state().altitude};
            flight.validate(settings());
            prepared=true;
            return;
        }
        sameShip();
        orbitSample();
        if(control.current_stage()!=inventory.current || control.stage_lock())
            throw std::runtime_error("Staging changed or locked");
        if(ship.situation()!=SC::VesselSituation::pre_launch || !(state().pitch>=85 &&
            std::abs(state().latitude)<=2 && state().input.throttle<=.01 && state().dt<=.5))
            throw std::runtime_error("Fresh KSC pad, upright, 1x, throttle zero required");
        if(pilot.engaged() || control.sas())throw std::runtime_error("Switch off SAS and existing autopilot");
        pilot.set_reference_frame(ship.surface_reference_frame());
        pilot.set_target_direction({1,0,0});
        steering=true;
        pilot.set_engaged(true);
        armedAt=state().elapsed;
        throttle(param("max_throttle"));
        log("Autopilot engaged; awaiting throttle feedback");
    }
    void fire(const stage::Event& e) {
        // Check a fresh copy of the actual next KSP stage, not just the slot number.
        std::set<uint64_t> now;
        for(auto& p:ship.stage_at(e.number).parts())now.insert(krpc::get_object_id(p));
        if(now!=members.at(e.number))throw std::runtime_error("Stage membership changed; abort");
        if(control.stage_lock() || control.current_stage()!=e.number+1)
            throw std::runtime_error("Stage locked or already changed");
        sameShip();
        sequence->sent(state().elapsed);
        control.activate_next_stage();
        sameShip();
        log("Requested S"+to_string(e.number)+" "+e.label());
    }
    Snapshot orbitSample() {
        auto data=telemetry();
        auto ut=std::get<0>(data);
        if(!std::isfinite(ut) || std::abs(ut-state().ut)>.75)
            throw std::runtime_error("Stale orbit telemetry");
        return data;
    }
    void update(double dt) override {
        auto& s=state();
        if(!steering) {preflight();return;}
        if(dt>.5)throw std::runtime_error("Use 1x; large telemetry gap");
        auto& seq=*sequence;
        int current=control.current_stage();
        if(seq.sync(current,s.elapsed)) {
            sameShip();
            metric("stages_fired",double(seq.index));
            if(!pilot.engaged())throw std::runtime_error("Autopilot disengaged after staging");
            log("Confirmed S"+to_string(current));
            if(seq.index==1)launchedAt=s.elapsed;
        }
        record("ksp_stage",current);
        bool onPad=launchedAt<0 || (seq.next() && seq.next()->kind==stage::Kind::Release);
        auto read=[&](int i){return checks.at(i).read();};
        for(size_t i=0;i<checks.size();++i) {
            auto m=inventory.motors[i];
            if(!seq.waiting && m.ignite>=current && current>m.detach && !seq.lit[i] &&
                checks[i].thrust()>1)seq.lit[i]=true;
        }
        if(onPad && s.elapsed-armedAt>12)throw std::runtime_error("Pad timeout; check stage plan and thrust");
        auto e=seq.next();
        bool releaseReady=false;
        if(!seq.waiting && e && e->kind==stage::Kind::Release) {
            auto thrust=ship.thrust();
            releaseReady=thrust>s.mass*s.gravity || (e->ignite>0 && thrust>1);
        }
        auto stageIfReady=[&]{
            if(e && seq.ready(s.elapsed,param("dry_confirm"),param("stage_gap"),
                              s.input.throttle>=param("max_throttle")-.02,releaseReady,read))
                fire(*e);
        };
        if(onPad) {
            orbitSample(); // require a live stream before touching the launch stage
            stageIfReady();
            throttle(param("max_throttle"));record("orbit_phase",0);
            return;
        }
        auto [ut,ap,pe,eta,isp]=orbitSample();
        auto old=flight.phase;
        auto cmd=flight.update({s.elapsed-launchedAt,s.altitude,s.vertical_speed,ap,pe,eta,s.mass,
                                s.available_thrust,isp},settings());
        using Phase=orbit::Phase;
        if(old!=flight.phase) {
            if(flight.phase==Phase::Turn)log("Pitch program started");
            if(flight.phase==Phase::Coast)log("Coasting to apoapsis");
            if(flight.phase==Phase::Circularize)log("Circularizing");
        }
        if(std::abs(cmd.pitch-lastPitch)>.05) {
            pilot.target_pitch_and_heading(float(cmd.pitch),90);
            lastPitch=cmd.pitch;
        }
        if(cmd.throttle>0 && s.available_thrust<1) {
            if(noPower<0)noPower=s.elapsed;
            if(s.elapsed-noPower>std::max(10.,param("dry_confirm")+2*param("stage_gap")+2))throw std::runtime_error("No thrust; check fuel and remaining stages");
        } else noPower=-1;
        // Validate this tick before any irreversible action. Don't ignite
        // another stage on a coast or after meeting the orbit target.
        if(cmd.throttle>0)stageIfReady();
        else seq.drySince=-1;
        throttle(cmd.throttle);
        record("orbit_phase",int(flight.phase));
        record("orbit_pitch",cmd.pitch);
        record("apoapsis",ap);record("periapsis",pe);
        record("time_to_ap",eta);record("target_orbit",param("target_alt"));
        record("circularize_dv",cmd.remaining);
        metric("ap_m",ap);metric("pe_m",pe);metric("mass_kg",s.mass);
        metric("elapsed_s",s.elapsed-launchedAt);
        if(flight.phase==Phase::Complete) {
            metric("in_orbit",1);
            log("Kerbin orbit within tolerance");
            finish();
        }
    }
    void on_stop() override {
        if(steering)pilot.set_engaged(false);
    }
};
KSP_SCRIPT(OrbitLaunch)
