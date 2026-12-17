#include "source.hpp"
#include "attitude.hpp"
#include <chrono>
#include <mutex>
#include <krpc.hpp>
#include <krpc/function_stream.hpp>
#include <krpc/services/space_center.hpp>

namespace lab {
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using K=krpc::services::KRPC;
using SC=krpc::services::SpaceCenter;
using V=std::tuple<double,double,double>;
using Q=std::tuple<double,double,double,double>;
// Expression.create_tuple accepts 1..7 elements. Keep the four groups in one
// expression so every field (including UT) is read in the same physics tick.
using Frame=std::tuple<std::tuple<double,double,double,double,double>,
                       std::tuple<double,double,double,V,V>,
                       std::tuple<float,float,float,Q>,
                       std::tuple<float,float,float,float,float,float>>;
static ksp::State unpack(const Frame& f) {
    const auto& [location,motion,attitude,controls]=f;
    const auto& [ut,h,agl,lat,lon]=location;
    const auto& [speed,vs,hs,pos,vel]=motion;
    const auto& [p,hd,r,q]=attitude;
    const auto& [ip,iy,ir,it,m,t]=controls;
    ksp::State s;
    s.ut=ut; s.altitude=h; s.surface_altitude=agl; s.latitude=lat; s.longitude=lon;
    s.speed=speed; s.vertical_speed=vs; s.horizontal_speed=hs;
    auto array=[](auto... x){return std::array{x...};};
    s.position=std::apply(array,pos);
    s.velocity=std::apply(array,vel);
    s.pitch=p; s.heading=hd; s.roll=r;
    s.rotation=std::apply(array,q);
    s.input={ip,iy,ir,it}; s.mass=m; s.available_thrust=t;
    return s;
}
struct Inbox {
    std::mutex mutex;
    std::optional<ksp::State> latest;
    bool paused=false,center=false;
    std::string failure;
};
struct Game final: Source {
    krpc::Connection conn=krpc::connect("KSPController Lab","127.0.0.1",50000,3s,10s,3s);
    K rpc{conn};
    SC sc{conn};
    SC::Vessel ship;
    SC::Control control;
    std::shared_ptr<Inbox> box=std::make_shared<Inbox>();
    krpc::Stream<Frame> frames;
    krpc::Stream<bool> pause;
    krpc::Stream<std::optional<SC::Vessel>> active;
    krpc::Stream<K::GameScene> scene;
    double gravity{};
    Clock::time_point received;
    Game() {
        if(rpc.get_status().version!="0.8.0") throw Lost("Requires kRPC 0.8.0");
        auto current=rpc.game_scene();
        if(current==K::GameScene::space_center) throw Center("At Space Center");
        if(current!=K::GameScene::flight) throw Lost("Enter a flight scene");
        auto a=sc.active_vessel();
        if (!a) throw Lost("No active vessel");
        ship=*a;
        auto planet=ship.orbit().body();
        body=planet.name(); vessel=ship.name(); gravity=planet.surface_gravity();
        auto frame=planet.reference_frame();
        auto f=ship.flight(frame), local=ship.flight(ship.surface_reference_frame());
        control=ship.control();
        auto e=K::Expression::bind(conn);
        auto group=[&](auto... fields) {
            static_assert(sizeof...(fields)>0 && sizeof...(fields)<=7);
            return e.create_tuple({fields...});
        };
        auto expr=group(
            group(e.call(sc.ut_call()), e.call(f.mean_altitude_call()), e.call(f.surface_altitude_call()),
                  e.call(f.latitude_call()),e.call(f.longitude_call())),
            group(e.call(f.speed_call()),e.call(f.vertical_speed_call()),e.call(f.horizontal_speed_call()),
                  e.call(ship.position_call(frame)),e.call(f.velocity_call())),
            group(e.call(local.pitch_call()),e.call(local.heading_call()),e.call(local.roll_call()),
                  e.call(local.rotation_call())),
            group(e.call(control.pitch_call()),e.call(control.yaw_call()),e.call(control.roll_call()),
                  e.call(control.throttle_call()),e.call(ship.mass_call()),e.call(ship.available_thrust_call())));
        auto end=[b=box](std::exception_ptr ex) {
            std::lock_guard guard(b->mutex);
            try { std::rethrow_exception(ex); }
            catch(const std::exception& x) { b->failure=x.what(); }
            catch(...) { b->failure="Stream ended"; }
        };
        active=sc.active_vessel_stream();
        active.add_callback([b=box,id=krpc::get_object_id(ship)](auto a) {
            std::lock_guard guard(b->mutex);
            if(!a || krpc::get_object_id(*a)!=id) b->failure="Active vessel changed";
        });
        scene=rpc.game_scene_stream();
        scene.add_callback([b=box](auto value) {
            std::lock_guard guard(b->mutex);
            if(value==K::GameScene::space_center) b->center=true;
            if(value!=K::GameScene::flight) b->failure="Left flight";
        });
        pause=rpc.paused_stream();
        pause.add_callback([b=box](bool v){
            std::lock_guard guard(b->mutex); b->paused=v;
        });
        frames=krpc::add_stream<Frame>(expr);
        frames.set_rate(20);
        frames.add_callback([b=box,g=gravity](const Frame& f){
            auto s=unpack(f); s.gravity=g;
            std::lock_guard guard(b->mutex); b->latest=s;
        });
        frames.add_end_callback(end); active.add_end_callback(end);
        scene.add_end_callback(end); pause.add_end_callback(end);
        received=Clock::now();
    }
    ~Game() override { try { conn.close(); } catch(...) {} }
    bool atCenter() override {
        std::lock_guard guard(box->mutex);
        return box->center;
    }
    void check() {
        if(!box->failure.empty()) throw Lost(box->failure);
    }
    std::optional<ksp::State> poll() override {
        std::lock_guard guard(box->mutex);
        check();
        paused=box->paused;
        if(paused || box->latest) received=Clock::now();
        if(Clock::now()-received>3s) throw Lost("Telemetry timeout");
        if(paused) return {};
        return std::exchange(box->latest,{});
    }
    void write(ksp::Command c) override {
        { std::lock_guard guard(box->mutex); check(); }
        if(!ksp::valid(c)) throw std::invalid_argument("Invalid control");
        // Always use the bound vessel. Never retarget on a scene or active-vessel change.
        if(sc.active_vessel()!=ship) throw Lost("Active vessel changed");
        if(c.mask & ksp::Throttle) control.set_throttle(c.values.throttle);
        if(c.mask & ksp::Pitch) control.set_pitch(c.values.pitch);
        if(c.mask & ksp::Yaw) control.set_yaw(c.values.yaw);
        if(c.mask & ksp::Roll) control.set_roll(c.values.roll);
    }
};
std::unique_ptr<Source> connectGame(){ return std::make_unique<Game>(); }

// Offline test rig: a vertical point mass, simple drag and a synthetic attitude.
struct Demo final: Source {
    ksp::State s;
    Clock::time_point next=Clock::now();
    Demo() {
        demo=true; vessel="Demo · 坎巴拉X"; body="Kerbin";
        s.gravity=9.81; s.mass=1000; s.available_thrust=24000;
        s.altitude=85; s.input.throttle=0.42;
    }
    std::optional<ksp::State> poll() override {
        if(Clock::now()<next) return {};
        next+=50ms;
        s.ut+=0.05;
        s.vertical_speed+=(24*s.input.throttle-s.gravity-0.1*s.vertical_speed)*0.05;
        s.surface_altitude+=s.vertical_speed*0.05;
        if(s.surface_altitude<0) s.surface_altitude=s.vertical_speed=0;
        s.altitude=85+s.surface_altitude;
        s.speed=std::abs(s.vertical_speed);
        s.position[0]=600000+s.altitude; s.velocity[0]=s.vertical_speed;
        s.pitch=25+10*std::sin(s.ut/5); s.heading=90; s.roll=25*std::sin(s.ut/3);
        s.rotation=demoRotation(s.pitch,s.heading,s.roll);
        return s;
    }
    void write(ksp::Command c) override { ksp::apply(s.input,c); }
};
std::unique_ptr<Source> simulation(){ return std::make_unique<Demo>(); }
}
