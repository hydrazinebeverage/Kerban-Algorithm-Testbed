#include "view.hpp"
#include <iostream>
#include <sqlite3.h>
#include <cstring>
using namespace lab;
#define CHECK(x) do{if(!(x))throw std::runtime_error(#x);}while(0)

static void checkHistory(View& view,const Series& points) {
    CHECK(!points.empty());
    auto& e=view.bus.events;
    e.reset=true;
    for(auto [t,v]:points) {
        e.rows.push_back({t,{{"altitude",v}}});
        if(e.rows.size()>=73)view.receive();
    }
    view.receive();
    auto& series=view.live.at("altitude");
    CHECK(series==points);
    // Simulate the zeroed status after disconnect. The final frame remains visible.
    view.command("time 30");view.trackTime();
    CHECK(view.high==points.back().first && view.low==view.high-30);
    view.command("time all");view.trackTime();
    CHECK(view.low==0 && view.high==points.back().first);
    auto full=plotSamples(series,view.low,view.high,view.cutoff(),350);
    CHECK(full.size()<=702 && full.front()==points.front() && full.back()==points.back());
    auto extremes=[](auto& data){
        auto [lo,hi]=std::minmax_element(data.begin(),data.end(),[](auto& a,auto& b){return a.second<b.second;});
        return std::pair{lo->second,hi->second};
    };
    CHECK(extremes(full)==extremes(points));
    auto start=plotSamples(series,0,5,view.cutoff(),500);
    CHECK(start.front()==points.front());
    view.pauseCharts();
    auto last=points.back().first;
    e.rows.push_back({last+600,{{"altitude",1e7}}});
    view.receive();view.trackTime();
    CHECK(view.high==last && view.freeze);
    CHECK(*nearest(series,last+600,view.cutoff())==points.back());
    CHECK(plotSamples(series,0,last,view.cutoff(),350)==full);
    CHECK(plotSamples(series,0,last+600,view.cutoff(),350).back()==points.back());
    view.followLive();view.trackTime();
    CHECK(view.high==last+600 && view.low==0 && view.live.at("altitude").front()==points.front());
    CHECK(nearest(series,last+600,view.cutoff())->second==1e7);
    e.reset=true;view.receive();
    CHECK(view.live.empty() && view.liveEnd==0);
}

// Optional integration check against an existing lab, opened strictly read-only.
static void recorded(View& view,const char* file) {
    sqlite3* db=nullptr;
    CHECK(sqlite3_open_v2(file,&db,SQLITE_OPEN_READONLY,nullptr)==SQLITE_OK);
    sqlite3_stmt* stmt=nullptr;
    CHECK(sqlite3_prepare_v2(db,
        "SELECT run,t,channels,data FROM curves JOIN layouts ON layout=layouts.id "
        "WHERE run IN (SELECT run FROM trials WHERE duration>300) ORDER BY run,t",
        -1,&stmt,nullptr)==SQLITE_OK);
    std::map<int,Series> runs;
    int rc;
    while((rc=sqlite3_step(stmt))==SQLITE_ROW) {
        auto fields=split(reinterpret_cast<const char*>(sqlite3_column_text(stmt,2)));
        auto index=std::find(fields.begin(),fields.end(),"altitude")-fields.begin();
        CHECK(index<int(fields.size()) && sqlite3_column_bytes(stmt,3)==int(fields.size()*sizeof(double)));
        double value;
        std::memcpy(&value,static_cast<const char*>(sqlite3_column_blob(stmt,3))+index*sizeof(value),sizeof(value));
        runs[sqlite3_column_int(stmt,0)].emplace_back(sqlite3_column_double(stmt,1),value);
    }
    sqlite3_finalize(stmt);sqlite3_close(db);
    CHECK(rc==SQLITE_DONE && !runs.empty());
    for(auto& [id,data]:runs) {
        checkHistory(view,data);
        std::cout<<"#"<<id<<"  "<<data.size()<<" frames  "<<data.front().first<<" to "<<data.back().first<<" s OK\n";
    }
}

int main(int argc,char** argv) {
    try {
        Bus b;
        View v(b,fs::current_path()/"scratch"/"chart-test");
        v.command("plot altitude");v.command("plot speed");
        v.command("pop 2");v.command("pop 4");
        v.plots[1].manual=true;v.plots[1].min=-17;
        auto slots=v.dockedSlots();
        CHECK((slots==std::vector<int>{0,2}));
        v.reorder(slots,3,0);
        CHECK(v.plots[0].id==3 && v.plots[2].id==1);
        v.command("pop 1");v.command("pop 3");
        CHECK(v.dockedSlots().empty());
        v.command("pop 2");
        CHECK(v.dockedSlots()==std::vector<int>{1});
        CHECK(v.plots[1].id==2 && v.plots[1].manual && v.plots[1].min==-17);
        v.command("pop 1");v.command("pop 3");v.command("pop 4");
        CHECK(v.dockedSlots().size()==4);
        Series points;
        for(int i=0;i<=144000;++i)points.emplace_back(i/20.,i==10?10000:i==11?-10000:std::sin(i*.01));
        checkHistory(v,points);
        auto clipped=plotSamples(points,5.01,5.04,10,10);
        CHECK(clipped.size()==2 && clipped.front()==points[100] && clipped.back()==points[101]);
        CHECK(plotSamples(points,11,12,10,10).empty());
        CHECK(!nearest(points,1,-1));
        double lo=INFINITY,hi=-INFINITY;
        fitVisible({{1000,500},{1060,1100}},1010,1040,lo,hi);
        CHECK(std::abs(lo-600)<1e-9 && std::abs(hi-900)<1e-9);
        b.events.replay.emplace();
        b.events.replay->runs[1]={{0,{{"altitude",1}}},{7200,{{"altitude",2}}}};
        v.receive();
        CHECK(!v.follow && v.low==0 && v.high==7200);
        v.low=6000;v.command("time all");
        CHECK(!v.follow && v.low==0 && v.high==7200);
        v.command("live");
        if(argc==2)recorded(v,argv[1]);
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what();return 1;}
}
