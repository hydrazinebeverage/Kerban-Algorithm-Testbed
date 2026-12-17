#pragma once
#include "archive.hpp"
#include <algorithm>
#include <charconv>
namespace lab {
using namespace ksp::wire;
inline int number(std::string word) {
    if(word.starts_with('v')) word.erase(0,1);
    size_t n;
    int i=std::stoi(word,&n);
    if(n!=word.size() || i<1) throw std::runtime_error("Expected positive ID");
    return i;
}
inline std::string describe(const Values& values) {
    std::ostringstream out;
    for(auto& [k,v]:values) {
        char buf[64];
        auto [end,ec]=std::to_chars(buf,buf+sizeof(buf),v);
        out<<k<<"="<<std::string_view(buf,end)<<" ";
    }
    return out.str();
}
Values readPreset(const fs::path& path);
void writePreset(const fs::path& path,const Values& values);

struct Task {
    Bus& bus;
    Status& status;
    fs::path root;
    Archive* db=nullptr;
    std::future<Queue> building;
    bool startAfter=false, buildOnly=false;
    Queue plan,queue;
    std::unique_ptr<Child> child;
    Request request;
    uint32_t owned=0;
    std::vector<Values> versions;
    Values pending;
    bool trial=false;
    double startUT=0,stageUT=0,lastUT=0;
    int sequence=0;

    bool running() const {return bool(child)||!queue.empty();}
    void log(std::string text) {
        bus.log(text);
        if(db && trial) db->event(status.run,lastUT,"log",text,status.version);
    }
    void newGroup(const std::string& name) {
        if(status.groupId) throw std::runtime_error("Use exp end first");
        status.groupId=db?db->newGroup(name):1;
        status.group=name;
        log("Experiment "+std::to_string(status.groupId)+" / "+name);
    }
    void endGroup() {
        if(!status.groupId) return;
        int id=std::exchange(status.groupId,0);
        status.group.clear();
        if(db) db->review(id);
        log("Group ended. Loaded script and edits remain available.");
    }
    void schema(const Program& p) {
        auto& f=p.schema.fields;
        for(int i=0;i<f.count;i++) {
            auto& x=f.items[i];
            std::string key=p.alias+"."+x.name;
            if(!(x.min<=x.value && x.value<=x.max)) throw std::runtime_error("Invalid bounds: "+key);
            pending.try_emplace(key,x.value);
            status.ranges[key]={x.min,x.max,p.schema.units[i]};
        }
    }
    void load(Queue prepared) {
        if(running()) throw std::runtime_error("Stop before replacing queue");
        plan=std::move(prepared);
        pending.clear();status.ranges.clear();versions.clear();status.consumed.clear();
        status.loaded.clear();status.metrics.clear();
        for(auto& p:plan) {
            schema(p);
            if(!status.loaded.empty())status.loaded+=" > ";
            status.loaded+=p.alias;
        }
        status.debug=true;
        status.version=0;status.params=pending;
        if(!pending.empty()) snapshot();
        log("Loaded "+status.loaded+" | param list / run");
    }
    void start(Source* src) {
        if(!src)throw std::runtime_error("Use demo or connect first");
        if(plan.empty())throw std::runtime_error("Load a script first");
        if(running()||building.valid())throw std::runtime_error("Already busy");
        if(!status.groupId)newGroup(status.loaded);
        queue=plan;
        status.consumed.clear();status.metrics.clear();
    }
    void build(Words w,Source* src) {
        if(building.valid()||running()) throw std::runtime_error("Already busy");
        auto op=w[0]; w.erase(w.begin());
        std::erase(w,"--debug");
        if(w.empty() && (op=="run"||op=="retry")) {start(src);return;}
        if(w.empty()||op=="retry"||((op=="run"||op=="build") && w.size()!=1))
            throw std::runtime_error("Use load file [as alias] ... or run file");
        buildOnly=op=="build";startAfter=op=="run"||op=="queue";
        if(startAfter && !src) throw std::runtime_error("Use demo or connect first");
        status.busy=true;
        building=std::async(std::launch::async,prepare,root,w,std::ref(bus));
    }
    void pollBuild(Source* src=nullptr) {
        if(building.valid() && building.wait_for(0ms)==std::future_status::ready) {
            status.busy=false;
            auto result=building.get();
            if(buildOnly){log("Build OK");return;}
            load(std::move(result));
            if(std::exchange(startAfter,false))start(src);
        }
        if(child && !child->alive()) throw std::runtime_error("Script exited unexpectedly");
    }
    void snapshot() {
        versions.push_back(pending);
        status.version=int(versions.size());
        status.params=pending;
        if(trial)publish(lastUT);
        log("v"+std::to_string(status.version)+" "+describe(pending));
    }
    void publish(double ut) {
        if(db && !pending.empty())db->event(status.run,ut,"params",describe(pending),status.version);
    }
    std::string resolve(const std::string& input) const {
        if(pending.contains(input))return input;
        if(plan.size()==1) {
            auto key=plan.front().alias+"."+input;
            if(pending.contains(key)) return key;
        }
        throw std::runtime_error("Use script.key from param list: "+input);
    }
    std::string bounds(const std::string& key) const {
        auto& r=status.ranges.at(key);
        std::ostringstream o;o<<"["<<r.low<<", "<<r.high<<"] "<<r.unit;
        return o.str();
    }
    fs::path preset(std::string path) {
        auto p=file(path);
        if(p.extension()!=".toml")throw std::runtime_error("Use a .toml filename");
        fs::create_directories(root/"presets");
        return p.is_absolute()?p:root/"presets"/p;
    }
    void parameter(const Words& w) {
        if(building.valid())throw std::runtime_error("Wait for Loaded before editing parameters");
        if(pending.empty())throw std::runtime_error("No parameters yet. Load an SDK 1.1 script or run a legacy script once.");
        auto get=[&](int at)->Values {return versions.at(number(w.at(at))-1);};
        if(w.size()<2)throw std::runtime_error("Use param list");
        auto op=w.at(1);
        if(op=="list") {
            for(auto& [key,v]:pending)log(describe({{key,v}})+bounds(key));
            return;
        }
        if(op=="history") {
            int id=0;
            for(auto& v:versions)log("v"+std::to_string(++id)+" "+describe(v));
            return;
        }
        if(op=="diff") {
            auto a=get(2),b=get(3);
            for(auto& [k,v]:b)if(!a.contains(k)||a.at(k)!=v)
                log(k+" "+(a.contains(k)?std::to_string(a[k]):"unset")+" -> "+std::to_string(v));
            return;
        }
        if(op=="export"&&w.size()==3) {
            auto p=preset(w[2]);writePreset(p,pending);log("Saved "+utf8(p));return;
        }
        Values edits;
        if(op=="rollback" && (w.size()==3 || w.size()==4)) {
            edits=(w.size()==4 && db)?db->parameters(number(w[3]),number(w[2])):get(2);
            if(edits.size()!=pending.size())throw std::runtime_error("Parameter set differs");
        } else if(op=="import"&&w.size()==3) edits=readPreset(preset(w[2]));
        else if(op=="set"&&w.size()==4) {
            size_t n;double x=std::stod(w[3],&n);
            if(n!=w[3].size()) throw std::runtime_error("Invalid number");
            edits[w[2]]=x;
        } else throw std::runtime_error("Use param set script.key value, import file.toml or rollback vN");
        auto next=pending;
        for(auto& [name,value]:edits) {
            auto key=resolve(name);
            auto& r=status.ranges.at(key);
            if(!std::isfinite(value)||value<r.low||value>r.high)
                throw std::runtime_error(key+" allowed "+bounds(key)+" current "+std::to_string(pending.at(key)));
            next[key]=value;
        }
        for(auto& key:status.consumed) if(next.at(key)!=pending.at(key))
            log(key+" already used. Change applies on retry.");
        pending=std::move(next);snapshot();
    }
    void collect(const Reply& r) {
        const auto& alias=queue.front().alias;
        for(int i=0;i<r.metrics.count;++i) {
            auto& f=r.metrics.items[i];
            status.metrics[alias+"."+f.name]=f.value;
        }
        for(int i=0;i<r.consumed.count;++i) {
            auto key=alias+"."+r.consumed.items[i].name;
            if(pending.contains(key) && std::find(status.consumed.begin(),status.consumed.end(),key)==status.consumed.end())
                status.consumed.push_back(key);
        }
        if(*r.log)log(r.log);
    }
    void closeChild(bool graceful) {
        if(child && graceful) {
            try {request.op=Op::Stop;collect(child->request(request));}
            catch(const std::exception& e){log(std::string("! on_stop: ")+e.what());}
        }
        child.reset();status.task.clear();
    }
    void stop(Source* src,std::string reason,bool graceful=true) {
        startAfter=false;
        closeChild(graceful && src);
        if(trial) {
            log("Trial #"+std::to_string(status.run)+" "+reason+" "+describe(status.metrics));
            if(db)db->end(status.run,reason,status.metrics,lastUT-startUT);
        }
        trial=false;queue.clear();
        uint32_t reset=std::exchange(owned,0u);
        if(reason=="release")reset&=~ksp::Throttle;
        if(reason=="cut")reset|=ksp::Throttle;
        if(src && reset) {
            try {src->write({reset,{}});}
            catch(const std::exception& e){throw Lost(std::string("Control handoff unconfirmed: ")+e.what());}
        }
    }
    void fill() {
        for(int i=0;i<request.params.count;++i) {
            auto& f=request.params.items[i];
            f.value=pending.at(queue.front().alias+"."+f.name);
        }
    }
    void begin(const ksp::State& s) {
        auto& p=queue.front();
        if(!trial) {
            Program manifest;
            manifest.name=status.loaded;
            for(auto& item:plan) {
                manifest.source+="// "+item.alias+" / "+item.name+"\n"+item.source+"\n";
                manifest.build+=item.alias+" "+item.build+"\n";
            }
            status.run=db?db->begin(status,manifest,s.ut):++sequence;
            trial=true;startUT=s.ut;
            publish(s.ut);
        }
        status.task=p.alias;stageUT=s.ut;
        log("Trial #"+std::to_string(status.run)+" / "+p.alias);
        request={};request.state=s;request.state.elapsed=0;request.demo=status.demo;
        if(p.modern){request.params=p.schema.fields;fill();}
        child=std::make_unique<Child>(p.exe);
        auto reply=child->request(request);
        if(reply.direct)log("! Direct kRPC writes bypass host handoff");
        collect(reply);
        request.params=reply.fields;
        auto old=pending.size();
        p.schema=reply;
        schema(p);
        if(pending.size()!=old)snapshot();
    }
    void tick(Source& src,const ksp::State& s,Values& v) {
        if(!running()||s.dt<=0)return;
        lastUT=s.ut;
        if(!child)begin(s);
        fill();
        request.op=Op::Tick;request.state=s;
        request.state.elapsed=s.ut-stageUT;
        auto reply=child->request(request);
        collect(reply);
        auto c=reply.command;
        for(int i=0;i<reply.fields.count;++i) {
            auto f=reply.fields.items[i];
            if(v.contains(f.name)||std::string_view(f.name).starts_with("cmd.")||
               std::string_view(f.name)=="ut"||std::string_view(f.name)=="version")
                throw std::runtime_error("Reserved channel name");
            v[f.name]=f.value;
        }
        if(c.mask) {
            if(c.mask & ksp::Throttle)v["cmd.throttle"]=c.values.throttle;
            if(c.mask & ksp::Pitch)v["cmd.pitch"]=c.values.pitch;
            if(c.mask & ksp::Yaw)v["cmd.yaw"]=c.values.yaw;
            if(c.mask & ksp::Roll)v["cmd.roll"]=c.values.roll;
            try {src.write(c);}
            catch(const std::exception& e) {throw Lost(e.what());}
            owned|=c.mask;
        }
        if(db) db->sample(status.run,s.ut,s.ut-startUT,status.version,v);
        if(reply.done) {
            if(queue.size()==1) stop(&src,"completed");
            else {
                closeChild(true);
                for(int i=0;i<request.params.count;++i) {
                    auto key=queue.front().alias+"."+request.params.items[i].name;
                    if(std::find(status.consumed.begin(),status.consumed.end(),key)==status.consumed.end())
                        status.consumed.push_back(key);
                }
                queue.pop_front();
                auto axes=owned&~ksp::Throttle;
                if(axes) src.write({axes,{}});
                owned&=ksp::Throttle;
            }
        }
    }
};
}
