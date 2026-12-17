#include "archive.hpp"
#include <iostream>
#include <windows.h>
using namespace lab;
int main(){
    try {
        auto folder=fs::current_path()/"scratch"/std::to_string(GetCurrentProcessId());
        Bus b; Status s;
        int first=0;
        {
            Archive a(b,folder);
            s.vessel="测试";s.body="Kerbin";
            first=a.begin(s,{{},"one","code","gcc"},100);
            a.sample(first,100,0,1,{{"ref",9.5}});
            a.event(first,100,"params","kp=2",1);
            a.end(first,"ok");
            int second=a.begin(s,{{},"two","code","gcc"},105);
            a.sample(second,105,0,1,{{"ref",8.5}});
            a.end(second,"ok");
        }
        {
            Archive a(b,folder);
            auto id=std::to_string(first);
            if(a.parameters(first,1).at("kp")!=2) return 3;
            a.query({"compare",id,std::to_string(first+1),"ref"});
            a.query({"history",id});a.query({"export",id,"csv"});
        }
        auto events=b.receive(s);
        if(!events.replay || events.replay->runs.at(first).at(0).values.at("ref")!=9.5 ||
            events.replay->runs.size()!=2 || events.messages.size()!=2 ||
            events.messages[0].find("kp=2")==std::string::npos ||
            !fs::exists(folder/"experiments"/("run-"+std::to_string(first)+".csv"))) return 1;
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what();return 2;}
}
