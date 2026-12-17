#include "runner.hpp"
#include <iostream>
int main() {
    using namespace lab;
    using namespace ksp::wire;
    try {
        Child c(fs::current_path()/"scripts"/"observe.exe");
        Request r; r.demo=true;
        auto start=c.request(r);
        if(start.fields.count!=1) return 2;
        r.params=start.fields; r.params.items[0].value=0.1;
        r.op=Op::Tick; r.state.dt=.1; r.state.altitude=1234;
        auto v=c.request(r);
        if(!v.done||v.fields.items[0].value!=1.234) return 3;
        r.op=Op::Stop; c.request(r);
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<std::endl;return 1;}
}
