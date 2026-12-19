#include "runner.hpp"
#include <iostream>
#include <fstream>
using namespace lab;
int main() {
    Bus b;
    try {
        auto root=fs::current_path();
        auto first=prepare(root,{"observe.cpp"},b);
        auto next=prepare(root,{"observe.cpp"},b);
        if(first.front().exe!=next.front().exe) return 2;
        Child script(next.front().exe);
        ksp::wire::Request r;
        if(script.request(r).fields.count!=1) return 3;
        r.op=ksp::wire::Op::Stop;script.request(r);
        // Compilation only. The test never contacts a server.
        prepare(root,{"direct_read.cpp"},b);
        prepare(root,{"hover.cpp","orbit.cpp"},b);
        // Compile exactly what a beginner copies from the guide.
        std::ifstream guide(root.parent_path().parent_path()/"USER_GUIDE.md");
        auto example=root/"scratch"/"guide"/"my_test.cpp";
        fs::create_directories(example.parent_path());
        std::ofstream code(example);
        bool copying=false;
        for(std::string line;std::getline(guide,line);) {
            if(line=="```cpp"){copying=true;continue;}
            if(copying && line=="```")break;
            if(copying)code<<line<<'\n';
        }
        code.close();
        if(!copying)return 4;
        auto q=prepare(root,{utf8(example)},b);
        Child test(q.front().exe);
        ksp::wire::Request req;
        req.demo=true;
        req.params=q.front().schema.fields;
        req.params.items[0].value=1.5;
        test.request(req);
        req.op=ksp::wire::Op::Tick;
        req.state.elapsed=5;req.state.dt=.05;req.state.vertical_speed=7;
        auto reply=test.request(req);
        if(!reply.done || reply.fields.items[0].value!=8.5 || reply.metrics.items[0].value!=8.5)return 5;
        req.op=ksp::wire::Op::Stop;test.request(req);
        for(auto& m:b.events.messages)std::cout<<m<<"\n";
        return std::find(b.events.messages.begin(),b.events.messages.end(),"Cache hit")==b.events.messages.end();
    } catch(const std::exception& e) {
        for(auto& m:b.events.messages)std::cerr<<m<<"\n";
        std::cerr<<e.what();return 1;
    }
}
