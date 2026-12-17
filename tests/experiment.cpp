#include "task.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <windows.h>

using namespace lab;
#define CHECK(x) do{if(!(x)) throw std::runtime_error(#x);}while(0)
template<class F> void rejected(F f) {
    try {f();}catch(const std::exception&){return;}
    throw std::runtime_error("Expected rejection");
}

int main() {
    Bus b;Status s;
    try {
        auto root=fs::current_path();
        auto folder=root/"scratch"/("exp-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        auto src=simulation();
        s.demo=true;
        int gid,first,second;
        {
            Archive a(b,folder);
            rejected([&]{Archive duplicate(b,folder);});
            Task t{b,s,folder,&a};
            auto cmd=[&](std::string c){t.parameter(split("param "+c));};
            t.load(prepare(root,{"sounding.exe"},b)); // describe never calls setup
            CHECK(s.params.at("sounding.turn_height")==50);
            auto& r=s.ranges.at("sounding.turn_height");
            CHECK(r.unit=="m" && r.low==10 && r.high==10000);
            cmd("set turn_height 2000");
            rejected([&]{cmd("set turn_height 9");});
            rejected([&]{cmd("set turn_height 10001");});
            rejected([&]{cmd("set turn_height nan");});
            CHECK(s.params.at("sounding.turn_height")==2000 && s.version==2);
            rejected([&]{prepare(root,{"observe.exe","observe.exe"},b);});
            t.newGroup("读档与重试");gid=s.groupId;
            t.load(prepare(root,split("observe.exe as low observe.exe as high"),b));
            rejected([&]{cmd("set duration 2");});
            cmd("set low.duration 2");
            cmd("set high.duration 3");
            cmd("export 测试.toml");
            auto expected=s.params;
            cmd("rollback v1");
            cmd("import 测试.toml");
            CHECK(s.params==expected);
            std::ofstream(folder/"presets"/"bad.toml")<<"[high]\nduration=1\n[low]\nduration=10000\n";
            rejected([&]{cmd("import bad.toml");});
            CHECK(s.params==expected && s.version==5);
            ksp::State st;st.dt=1;st.ut=100;
            auto tick=[&](double height){
                Values v;st.altitude=height;st.ut++;
                t.tick(*src,st,v);
                CHECK(v.at("height_km")==height/1000);
            };
            t.start(src.get());tick(900);
            first=s.run;
            cmd("set low.duration 1");
            t.stop(nullptr,"UT decreased",false);
            CHECK(!t.running() && !t.trial && s.groupId==gid && s.version==6);
            cmd("set high.duration 2");
            st.ut=10;
            t.build({"retry"},src.get());
            tick(50);second=s.run;
            CHECK(second!=first && s.groupId==gid && s.metrics.at("low.max_altitude")==50);
            tick(70);tick(40);
            CHECK(!t.running() && s.metrics.at("high.max_altitude")==70);
            CHECK(a.parameters(first,5).at("low.duration")==2);
            CHECK(a.parameters(first,6).at("low.duration")==1);
            CHECK(a.parameters(second,7).at("high.duration")==2);
            cmd("rollback v5 "+std::to_string(first));
            CHECK(s.params==expected);
            t.endGroup();
            CHECK(!s.groupId);
        }
        Status copy;
        auto e=b.receive(copy);
        CHECK(e.review && e.review->group==gid && e.review->trials.size()==2);
        auto& last=e.review->trials.back();
        CHECK(last.keep && last.duration==2 && last.frames==3);
        CHECK(last.params.at("low.duration")==1 && last.metrics.at("high.max_altitude")==70);
        {
            Archive a(b,folder);
            a.save(gid,{first,second+1}); // bad selection must roll back
            a.review();
            a.query({"compare",std::to_string(first),std::to_string(second),"height_km"});
        }
        e=b.receive(copy);
        CHECK(e.review && e.review->trials.size()==2 && e.replay && e.replay->runs.size()==2);
        CHECK(e.replay->runs.at(second).back().time==2);
        {
            Archive a(b,folder);
            a.save(gid,{second});
            a.review();
            a.query({"replay",std::to_string(first)});
            a.query({"runs"});
        }
        e=b.receive(copy);
        CHECK(e.resolved==gid && !e.review && !e.replay);
        auto has=[&](std::string key){
            return std::any_of(e.messages.begin(),e.messages.end(),[&](auto& m){return m.find(key)!=m.npos;});
        };
        CHECK(has("No samples") && has("[summary]") && has("low.max_altitude=900") && has("[saved]"));
        {
            Archive a(b,folder);
            CHECK(a.parameters(first,6).at("low.duration")==1);
            a.query({"replay",std::to_string(second)});
        }
        e=b.receive(copy);
        CHECK(e.replay && e.replay->runs.at(second).size()==3);
        // Only run a legacy binary when the developer explicitly supplies one.
        if(auto legacy=std::getenv("KAT_LEGACY_OBSERVE")) {
            auto old=file(legacy);
            Task t{b,s,folder};
            t.load(prepare(root,{utf8(old)},b));
            CHECK(!t.plan.front().modern && s.params.empty());
            ksp::State sample;sample.dt=1;sample.ut=100;
            Values values;
            t.start(src.get());t.tick(*src,sample,values);
            CHECK(s.params.at("observe.duration")==5 && values.contains("height_km"));
            t.stop(src.get(),"stop");
            std::cout<<"1.0 script compatibility passed\n";
        }
    }catch(const std::exception& e){
        for(auto& m:b.events.messages)std::cerr<<m<<"\n";
        std::cerr<<e.what();return 1;
    }
}
