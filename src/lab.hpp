#pragma once
#include "source.hpp"
#include <atomic>
#include <utility>
#include <chrono>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <thread>
#include <vector>

namespace lab {
namespace fs=std::filesystem;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using Words=std::vector<std::string>;
using Values=std::map<std::string,double>;
inline Words split(std::string line) {
    Words words;
    std::istringstream in(line);
    for(std::string w; in >> std::quoted(w,'"','|');) words.push_back(w);
    return words;
}
inline std::string utf8(const fs::path& path) {
    auto s=path.u8string(); return {s.begin(),s.end()};
}
inline fs::path file(std::string_view s) { return fs::path(std::u8string(s.begin(),s.end())); }
inline Values channels(const ksp::State& s) {
    Values v={{"altitude",s.altitude},{"agl",s.surface_altitude},{"latitude",s.latitude},
        {"longitude",s.longitude},{"speed",s.speed},{"vertical_speed",s.vertical_speed},
        {"horizontal_speed",s.horizontal_speed},{"pitch",s.pitch},{"heading",s.heading},
        {"roll",s.roll},{"input.pitch",s.input.pitch},{"input.yaw",s.input.yaw},
        {"input.roll",s.input.roll},{"throttle",s.input.throttle},{"dt",s.dt},
        {"mass",s.mass},{"available_thrust",s.available_thrust},{"gravity",s.gravity}};
    int i=0;
    for(auto axis:{"x","y","z"}) {
        v[std::string("position.")+axis]=s.position[i];
        v[std::string("displacement.")+axis]=s.displacement[i];
        v[std::string("velocity.")+axis]=s.velocity[i++];
    }
    v["displacement"]=std::hypot(s.displacement[0],s.displacement[1],s.displacement[2]);
    v["qx"]=s.rotation[0]; v["qy"]=s.rotation[1]; v["qz"]=s.rotation[2]; v["qw"]=s.rotation[3];
    return v;
}
struct Row { double time{}; Values values; };
struct Replay {
    std::map<int,std::vector<Row>> runs;
    Words only;
};
struct Range {
    double low{}, high{};
    std::string unit;
};
struct Trial {
    int id{};
    std::string script, reason;
    double duration{};
    int frames{};
    Values metrics,params;
    bool keep=false;
};
struct Review {
    int group{};
    std::string name;
    std::vector<Trial> trials;
};
struct Status {
    std::string group, loaded;
    int groupId=0;
    bool busy=false,armed=false,waiting=false;
    Values metrics;
    std::map<std::string,Range> ranges;
    Words consumed;
    std::string vessel,body,task;
    bool demo=false,paused=false,debug=false;
    double hz=0;
    ksp::State s;
    int run=0,version=0;
    Values params;
};
struct Events {
    Words messages;
    std::vector<Row> rows;
    std::optional<Replay> replay;
    std::optional<Review> review;
    int resolved=0;
    bool reset=false;
};
struct Bus {
    std::mutex mutex;
    std::atomic_bool quit=false;
    Status status;
    Events events;
    Words requests;
    using Decision=std::pair<int,std::vector<int>>;
    std::vector<Decision> decisions;
    void confirm(int group,std::vector<int> selected) {
        std::lock_guard lock(mutex);
        decisions.emplace_back(group,std::move(selected));
    }
    std::vector<Decision> takeDecisions() {
        std::lock_guard lock(mutex);
        return std::exchange(decisions,{});
    }
    void send(std::string s) { std::lock_guard lock(mutex); requests.push_back(std::move(s)); }
    Words drain() { std::lock_guard lock(mutex); return std::exchange(requests,{}); }
    void log(std::string msg) { std::lock_guard lock(mutex); events.messages.push_back(std::move(msg)); }
    Events receive(Status& s) { std::lock_guard lock(mutex); s=status; return std::exchange(events,{}); }
};
using Connector=std::unique_ptr<Source>(*)();
void runEngine(Bus& bus,fs::path root,Connector connect);
void engine(Bus& bus,fs::path root);
}
