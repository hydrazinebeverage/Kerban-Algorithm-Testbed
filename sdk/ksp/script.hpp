#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "protocol.hpp"
#include <string>
#include <limits>
#include <map>
#ifdef KSP_DIRECT
#include <krpc.hpp>
#include <krpc/services/space_center.hpp>
#include <optional>
#endif
namespace ksp {
enum class Stat { Last, Max, Min, Mean, RMS };
class Script {
    struct Aggregate { double value{}; unsigned long long n{}; Stat type{}; };
    std::map<std::string,Aggregate> aggregates;
    wire::Request req;
    wire::Reply out;
#ifdef KSP_DIRECT
    std::optional<krpc::Connection> connection;
    std::optional<krpc::services::SpaceCenter> service;
#endif
protected:
    virtual void declare_parameters() {}
    virtual void setup() {}
    virtual void update(double dt)=0;
    virtual void on_stop() {}
    bool is_demo() const { return req.demo; }
    const State& state() const { return req.state; }
    void param(std::string_view key,double value,double lo=-1e100,double hi=1e100,std::string_view unit={}) {
        if((req.op!=wire::Op::Setup && req.op!=wire::Op::Describe) ||
           unit.size()>=24 || !std::isfinite(lo) || !std::isfinite(hi) || !(lo<=value && value<=hi)) throw std::invalid_argument("Invalid parameter declaration");
        out.fields.put(key,value,lo,hi);
        std::copy(unit.begin(),unit.end(),out.units[out.fields.count-1]);
    }
    double param(std::string_view key) const {
        const auto& fields=req.params.count?req.params:out.fields;
        for(int i=0;i<fields.count;i++) if(fields.items[i].name==key) return fields.items[i].value;
        throw std::invalid_argument("Unknown parameter");
    }
    void record(std::string_view key,double value) { out.fields.put(key,value); }
    void consumed(std::string_view key) { out.consumed.put(key,param(key)); }
    void metric(std::string_view key,double v,Stat op=Stat::Last) {
        if(!std::isfinite(v)) throw std::invalid_argument("Non-finite metric");
        auto& a=aggregates[std::string(key)];
        if(a.n && a.type!=op) throw std::invalid_argument("Metric mode changed");
        a.type=op;
        if(op==Stat::RMS) v*=v;
        if(!a.n || op==Stat::Last) a.value=v;
        else if(op==Stat::Max) a.value=std::max(v,a.value);
        else if(op==Stat::Min) a.value=std::min(v,a.value);
        else a.value+=(v-a.value)/(a.n+1);
        ++a.n;
        out.metrics.put(key,op==Stat::RMS?std::sqrt(a.value):a.value);
    }
    void throttle(double v){out.command.mask|=Throttle;out.command.values.throttle=v;}
    void pitch(double v){out.command.mask|=Pitch;out.command.values.pitch=v;}
    void yaw(double v){out.command.mask|=Yaw;out.command.values.yaw=v;}
    void roll(double v){out.command.mask|=Roll;out.command.values.roll=v;}
    void finish(){out.done=true;}
    void log(std::string_view text){
        auto n=std::strlen(out.log);
        if(n && n<sizeof(out.log)-1) out.log[n++]='\n';
        std::copy_n(text.data(),std::min(text.size(),sizeof(out.log)-1-n),out.log+n);
    }
#ifdef KSP_DIRECT
    Script& context(){return *this;}
public:
    krpc::services::SpaceCenter& space_center() {
        if(req.demo) throw std::logic_error("Direct kRPC unavailable in demo");
        if(!service) {
            connection.emplace(krpc::connect("KSP Script","127.0.0.1",50000,std::chrono::seconds(3)));
            service.emplace(*connection);
        }
        return *service;
    }
#endif
public:
    virtual ~Script()=default;
    int serve(int argc,char** argv) {
        if(argc!=2) return 2;
        HANDLE pipe=CreateFileA(argv[1],GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(pipe==INVALID_HANDLE_VALUE) return 3;
        DWORD n;
        while(ReadFile(pipe,&req,sizeof(req),&n,nullptr) && n==sizeof(req) && req.version==wire::abi) {
            out={};
#ifdef KSP_DIRECT
            out.direct=!req.demo;
#endif
            try {
                if(req.op==wire::Op::Describe) declare_parameters();
                else if(req.op==wire::Op::Setup) {
                    declare_parameters();
                    if(req.params.count) {
                        if(req.params.count!=out.fields.count) throw std::invalid_argument("Reload changed script");
                        for(int i=0;i<req.params.count;i++) {
                            auto& a=out.fields.items[i];auto& b=req.params.items[i];
                            if(std::strcmp(a.name,b.name)||!(a.min<=b.value&&b.value<=a.max))
                                throw std::invalid_argument("Parameter schema changed, reload script");
                        }
                    }
                    setup();
                }
                else if(req.op==wire::Op::Tick) update(req.state.dt);
                else on_stop();
            } catch(const std::exception& e) {out.error=true; log(e.what());}
              catch(...) {out.error=true; log("Unhandled script error");}
            // A script error normally ends the child without a Stop request.
            // Give a direct controller one chance to relinquish its own autopilot.
#ifdef KSP_DIRECT
            if(out.error && !req.demo && (req.op==wire::Op::Setup || req.op==wire::Op::Tick)) {
                try { on_stop(); } catch(...) { log("Direct cleanup failed"); }
            }
#endif
            if(!WriteFile(pipe,&out,sizeof(out),&n,nullptr)||n!=sizeof(out)) break;
            if(req.op==wire::Op::Describe || req.op==wire::Op::Stop || out.error) break;
        }
        CloseHandle(pipe);
        return 0;
    }
};
}
#define KSP_SCRIPT(T) extern "C" __declspec(dllexport) int ksp_describe_1_1(){return 1;} \
    int main(int argc,char** argv){return T{}.serve(argc,argv);}
