#include <ksp/staging.hpp>
#include "runner.hpp"
#include <iostream>

using namespace ksp::staging;
#define CHECK(x) do { if(!(x))throw std::runtime_error(#x); } while(0)
template<class F> void reject(F f) {
    try {f();} catch(const std::exception&){return;}
    throw std::runtime_error("Expected refusal");
}

// KSP stack: 5 fires two boosters and a central engine, 4 drops both boosters,
// 3 drops core, 2 lights upper stage. 1 separates payload and 0 deploys chutes.
static Inventory rocket() {
    return {6,{{5,{3,2}},{4,{0,0,2}},{3,{0,0,1}},{2,{1}},
               {1,{0,0,1}},{0,{0,0,0,1}}},{{5,4},{5,4},{5,3},{2,1}}};
}
int main(){
    try {
        auto inv=rocket();
        Sequencer s(inv,0);
        CHECK(s.events.size()==4);
        CHECK(s.events[1].kind==Kind::Boosters && s.events[1].drop.size()==2);
        CHECK(s.events[2].kind==Kind::Core && s.events[2].drop.size()==1);
        CHECK(s.events[3].kind==Kind::Ignite);
        Reading live{100,false,true},dry{0,true,false};
        Reading motors[]={live,live,live,live};
        auto ready=[&](double now,bool armed=true,bool release=true){
            return s.ready(now,.4,.6,armed,release,[&](int i){return motors[i];});
        };
        CHECK(!ready(0,false) && ready(1));s.sent(1);
        CHECK(!s.sync(6,1.1) && !ready(1.2));reject([&]{s.sent(1.3);});
        CHECK(s.sync(5,1.4));
        CHECK(!ready(2));
        motors[0]=dry;
        CHECK(!ready(3) && !ready(4)); // one booster still burning
        motors[1]={0,false,true};
        CHECK(!ready(5) && !ready(6)); // throttled down, still has fuel
        motors[1]=dry;
        CHECK(!ready(7));motors[1]=live;
        CHECK(!ready(7.2));motors[1]=dry;
        CHECK(!ready(8) && !ready(8.2) && ready(8.5)); // core stays lit
        s.sent(8.5);CHECK(s.sync(4,8.6));
        CHECK(!ready(10));motors[2]=dry;
        CHECK(!ready(40) && ready(40.5));
        s.sent(40.5);CHECK(s.sync(3,40.6));
        CHECK(!ready(40.9) && ready(41.5));
        s.sent(41.5);CHECK(s.sync(2,41.6));
        CHECK(!s.next() && !ready(300));
        reject([&]{s.sync(1,300);}); // unexpected manual staging

        auto staggered=rocket();
        staggered.slots[5].engines=2;
        staggered.slots[4].engines=1;
        staggered.motors[2].ignite=4; // light the core as both strap-ons drop
        auto delayed=plan(staggered,0);
        CHECK(delayed[1].drop.size()==2 && delayed[1].ignite==1);
        Inventory pairs{5,{{4,{5}},{3,{0,0,2}},{2,{0,0,2}},{1,{1,0,1}}},
                        {{4,3},{4,3},{4,2},{4,2},{4,1},{1,-1}}};
        auto twoPairs=plan(pairs,0);
        CHECK(twoPairs.size()==4 && twoPairs[1].kind==Kind::Boosters &&
            twoPairs[2].kind==Kind::Boosters && twoPairs[3].kind==Kind::Core);
        auto combined=rocket();
        combined.slots[3].engines=1;combined.slots.erase(2);
        combined.motors[3].ignite=3;
        auto together=plan(combined,0);
        CHECK(together.size()==3 && together.back().ignite==1);
        auto separate=rocket();
        separate.current=7;separate.slots[6]={3};separate.slots[5]={0,2};
        for(auto& m:separate.motors)if(m.ignite==5)m.ignite=6;
        Sequencer clamps(separate,0);
        CHECK(clamps.events[1].kind==Kind::Release);
        clamps.sent(0);clamps.sync(6,.1);
        auto unused=[](int){return Reading{};};
        CHECK(!clamps.ready(.2,.4,.6,true,true,unused));
        CHECK(!clamps.ready(.8,.4,.6,true,false,unused));
        CHECK(clamps.ready(.9,.4,.6,true,true,unused));
        reject([&]{plan(separate,6);});
        reject([&]{plan(separate,-1);});
        auto mixed=rocket();mixed.slots[4].other=1;
        reject([&]{plan(mixed,0);});
        CHECK(plan(mixed,5).size()==1);
        auto empty=rocket();empty.slots.erase(4);
        reject([&]{plan(empty,0);});
        auto misordered=rocket();misordered.motors[0].detach=5;
        reject([&]{plan(misordered,0);});
        CHECK(plan(inv,3).size()==2); // stop before discarding last engine
        CHECK(plan(inv,4).size()==2);
        Sequencer pending(inv,0);pending.sent(0);
        reject([&]{pending.sync(6,2.1);});
        Sequencer neverLit(inv,0);neverLit.sent(0);neverLit.sync(5,.1);
        auto cold=[&](int){return dry;};
        CHECK(!neverLit.ready(1,.2,.5,true,true,cold) && !neverLit.ready(2,.2,.5,true,true,cold));
        Inventory onlyBoosters{3,{{2,{3}},{1,{0,0,2}},{0,{0,0,0,1}}},{{2,1},{2,1},{2,-1}}};
        CHECK(plan(onlyBoosters,0).size()==2);
        Inventory single{1,{{0,{1}}},{{0,-1}}};
        CHECK(plan(single,0).size()==1);
        lab::Bus b;
        auto q=lab::prepare(lab::fs::current_path(),{"orbit.exe"},b);
        auto fields=q.front().schema.fields;
        CHECK(fields.count>=10 && fields.items[0].value==1);
        lab::Child child(q.front().exe);
        ksp::wire::Request req;req.demo=true;req.params=fields;
        try {child.request(req);return 3;}
        catch(const std::exception& e){CHECK(std::string(e.what()).find("requires KSP")!=std::string::npos);}
        std::cout<<"KSP staging and read-only defaults OK\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
