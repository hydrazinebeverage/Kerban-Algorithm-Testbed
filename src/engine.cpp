#include "task.hpp"

namespace lab {
class Engine {
    Bus& bus;
    fs::path root;
    Connector openFlight;
    std::unique_ptr<Source> src,watch;

    Status status;
    Timeline time;
    Archive archive{bus,root};
    Task task{bus,status,root,&archive};
    Clock::time_point since;
    int samples=0;
    void log(std::string s){ bus.log(std::move(s)); }
    void endGroup() {
        task.endGroup();
        watch.reset();
    }
    void disconnect(std::string reason,bool manual=false) {
        task.stop(nullptr,reason,false);
        if(!manual && src && !src->demo && status.groupId) watch=std::move(src);
        else if(manual || src) watch.reset();
        src.reset(); time={};status.vessel.clear();status.body.clear();
        status.s={};status.demo=status.paused=false;status.hz=0;
        if(watch && watch->atCenter())endGroup();
        log(reason+" | No throttle reset sent. Throttle may remain active.");
    }
    void command(const Words& w) {
        if(w.empty()) return;
        auto op=w.front();
        if(op=="connect" || op=="demo") {
            if(src) throw std::runtime_error("Disconnect the current source first");
            log(op=="demo"?"Starting offline simulation":"Connecting to 127.0.0.1:50000 ...");
            if(watch && watch->atCenter())endGroup();
            src=op=="demo"? simulation():openFlight();
            watch.reset();
            status.vessel=src->vessel; status.body=src->body; status.demo=src->demo;
            since=Clock::now(); samples=0;
            log(status.vessel+" / "+status.body+(src->demo?" | OFFLINE":" | kRPC 0.8.0"));
            std::lock_guard lock(bus.mutex);
            bus.events.rows.clear(); bus.events.reset=true;
        } else if(op=="disconnect") disconnect("Disconnected",true);
        else if(op=="exp") {
            if(w.size()==3 && w[1]=="new")task.newGroup(w[2]);
            else if(w.size()==2 && w[1]=="end"){
                task.stop(src.get(),"experiment ended");endGroup();
            } else if(w.size()==2 && w[1]=="review"){
                if(status.groupId)throw std::runtime_error("Use exp end first");
                archive.review();
            } else throw std::runtime_error("exp new name | exp end | exp review");
        }
        else if(op=="build"||op=="run"||op=="queue"||op=="load"||op=="retry") {
            if(op=="retry" && !src && watch) {
                if(watch->atCenter()){endGroup();throw Center("At Space Center");}
                command({"connect"});
            }
            task.build(w,src.get());
        }
        else if(op=="stop" || op=="release" || op=="cut") task.stop(src.get(),op);
        else if(op=="param" && w.size()==3 && w[1]=="history") archive.query({"history",w[2]});
        else if(op=="param") task.parameter(w);
        else if(op=="runs"||op=="compare"||op=="replay"||op=="export"||op=="events") archive.query(w);
        else if(op=="status") log(src?status.vessel+" | UT "+std::to_string(status.s.ut)+" | Hz "+std::to_string(status.hz):"Offline");
        else throw std::runtime_error("Unknown command. Type help");
    }
    void step() {
        if(src && !src->demo && src->paused) status.hz=0;
        if(watch && watch->atCenter())endGroup();
        try {task.pollBuild(src.get());}
        catch(const std::exception& e) {task.stop(src.get(),"script failure",false);log(std::string("! ")+e.what());}
        if(!src) return;
        auto s=src->poll();
        status.paused=src->paused;
        if(!s || !time.stamp(*s)) return;
        auto now=Clock::now();
        ++samples;
        double span=std::chrono::duration<double>(now-since).count();
        if(span>=1) { status.hz=samples/span; samples=0; since=now; }
        status.s=*s;
        auto v=channels(*s);
        try {task.tick(*src,*s,v);}
        catch(const Lost&){throw;}
        catch(const std::exception& e) {task.stop(src.get(),"script failure",false);log(std::string("! ")+e.what());}
        std::lock_guard lock(bus.mutex);
        bus.events.rows.push_back({s->elapsed,std::move(v)});
    }
public:
    Engine(Bus& b,fs::path path,Connector connect):bus(b),root(std::move(path)),openFlight(connect) {}
    void loop() {
        archive.review();
        while(!bus.quit) {
            for(auto& [group,selected]:bus.takeDecisions()) {
                if(group!=status.groupId)archive.save(group,std::move(selected));
            }
            for(auto& cmd:bus.drain()) {
                try { command(split(cmd)); }
                catch(const Center& e){endGroup();log(e.what());}
                catch(const Lost& e){ disconnect(std::string("! ")+e.what()); }
                catch(const std::exception& e){ log(std::string("! ")+e.what()); }
            }
            try { step(); }
            catch(const std::exception& e){ disconnect(std::string("! ")+e.what()); }
            status.armed=task.running();status.waiting=bool(watch);
            { std::lock_guard lock(bus.mutex); bus.status=status; }
            std::this_thread::sleep_for(2ms);
        }
        for(auto& [group,selected]:bus.takeDecisions())
            if(group!=status.groupId)archive.save(group,std::move(selected));
        task.stop(src.get(),"shutdown");
    }
};
void engine(Bus& b,fs::path p) {runEngine(b,p,connectGame);}
void runEngine(Bus& b,fs::path p,Connector connect) {
    try { Engine(b,p,connect).loop(); }
    catch(const std::exception& e) { b.log(std::string("! Engine: ")+e.what()); }
}
}
