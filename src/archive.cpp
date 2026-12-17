#include "archive.hpp"
#include "task.hpp"
#include <sqlite3.h>
#include <fstream>
#include <set>
#include <cstring>
#include <windows.h>
namespace lab {
namespace {
struct Statement {
    sqlite3* db;
    sqlite3_stmt* p=nullptr;
    Statement(sqlite3* d,const char* sql):db(d) {
        if(sqlite3_prepare_v2(d,sql,-1,&p,nullptr)!=SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
    }
    ~Statement(){sqlite3_finalize(p);}
    void bind(int i,const std::string& v){sqlite3_bind_text(p,i,v.data(),int(v.size()),SQLITE_TRANSIENT);}
    void bind(int i,double v){sqlite3_bind_double(p,i,v);}
    template<class... Args> void args(const Args&... a){int i=0;(bind(++i,a),...);}
    bool next(){
        int r=sqlite3_step(p);
        if(r==SQLITE_ROW)return true;
        if(r!=SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
        return false;
    }
    std::string text(int i) {
        auto s=sqlite3_column_text(p,i);
        return s?reinterpret_cast<const char*>(s):"";
    }
};
void exec(sqlite3* db,const char* sql) {
    if(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)!=SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
}
Values parse(const std::string& str) {
    Values v;
    for(auto& w:split(str)) {
        auto pos=w.find('=');
        if(pos!=w.npos)v[w.substr(0,pos)]=std::stod(w.substr(pos+1));
    }
    return v;
}
// Each channel schema is stored once. Frame data is packed little-endian
// binary64 on Windows x64. Old 1.0 text samples remain readable.
std::vector<Row> load(sqlite3* db,int id) {
    Statement q(db,"SELECT t,values_text,ut,version FROM samples WHERE run=? ORDER BY t");
    q.args(id);std::vector<Row> out;
    while(q.next()) {
        auto v=parse(q.text(1));
        v["ut"]=sqlite3_column_double(q.p,2);
        v["version"]=sqlite3_column_int(q.p,3);
        out.push_back({sqlite3_column_double(q.p,0),std::move(v)});
    }
    if(out.empty()) {
        Statement rows(db,R"sql(
            SELECT t,data,ut,version,channels FROM (
                SELECT * FROM curves WHERE run=?
                UNION ALL SELECT * FROM scratch.curves WHERE run=?
            ) JOIN layouts ON layout=layouts.id ORDER BY t
        )sql");
        rows.args(id,id);
        std::string previous;
        Words keys;
        while(rows.next()) {
            auto schema=rows.text(4);
            if(schema!=previous){keys=split(schema);previous=std::move(schema);}
            int size=sqlite3_column_bytes(rows.p,1);
            if(!size || size!=int(keys.size()*sizeof(double))) throw std::runtime_error("Invalid frame size");
            auto ptr=static_cast<const char*>(sqlite3_column_blob(rows.p,1));
            Row r{sqlite3_column_double(rows.p,0)};
            for(auto& key:keys) {
                std::memcpy(&r.values[key],ptr,sizeof(double));ptr+=sizeof(double);
            }
            r.values["ut"]=sqlite3_column_double(rows.p,2);
            r.values["version"]=sqlite3_column_int(rows.p,3);
            out.push_back(std::move(r));
        }
    }
    if(out.empty())throw std::runtime_error("No samples in run #"+std::to_string(id));
    return out;
}
void writeCsv(fs::path path,const std::vector<Row>& rows) {
    std::ofstream f(path);
    f.exceptions(std::ios::badbit|std::ios::failbit);
    std::set<std::string> keys;
    for(auto& r:rows) for(auto& [k,v]:r.values) keys.insert(k);
    f<<"time_s";
    for(auto& k:keys) f<<','<<k;
    f<<'\n'<<std::setprecision(17);
    for(auto& r:rows) {
        f<<r.time;
        for(auto& k:keys) {
            f<<',';
            if(auto it=r.values.find(k);it!=r.values.end())f<<it->second;
        }
        f<<'\n';
    }
    f.close();
}
}
Archive::Archive(Bus& b,fs::path root):bus(b),folder(root/"experiments") {
    fs::create_directories(folder);
    lockFile=CreateFileW((folder/"lab.lock").c_str(),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(lockFile==INVALID_HANDLE_VALUE) throw std::runtime_error("Experiments folder already in use or not writable");
    try {
        if(sqlite3_open(utf8(folder/"lab.sqlite3").c_str(),&db)!=SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db));
        sqlite3_busy_timeout(db,2000);
        {
            Statement attach(db,"ATTACH DATABASE ? AS scratch");
            attach.args(utf8(folder/"pending.sqlite3"));attach.next();
        }
        exec(db,R"sql(
            PRAGMA journal_mode=DELETE;
            PRAGMA scratch.journal_mode=DELETE;
            PRAGMA scratch.synchronous=NORMAL;
            PRAGMA scratch.auto_vacuum=FULL;
            CREATE TABLE IF NOT EXISTS experiments(id INTEGER PRIMARY KEY,name TEXT,closed INTEGER DEFAULT 0);
            CREATE TABLE IF NOT EXISTS trials(run INTEGER PRIMARY KEY,group_id INTEGER,metrics TEXT DEFAULT '',duration REAL DEFAULT 0,kept INTEGER);
            CREATE TABLE IF NOT EXISTS sources(id INTEGER PRIMARY KEY,content TEXT);
            CREATE TABLE IF NOT EXISTS run_sources(run INTEGER PRIMARY KEY,source_id INTEGER);
            CREATE TABLE IF NOT EXISTS layouts(id INTEGER PRIMARY KEY,channels TEXT UNIQUE);
            CREATE TABLE IF NOT EXISTS curves(run INTEGER,t REAL,ut REAL,version INTEGER,layout INTEGER,data BLOB,PRIMARY KEY(run,t)) WITHOUT ROWID;
            CREATE TABLE IF NOT EXISTS scratch.curves(run INTEGER,t REAL,ut REAL,version INTEGER,layout INTEGER,data BLOB,PRIMARY KEY(run,t)) WITHOUT ROWID;
            PRAGMA synchronous=NORMAL;
            CREATE TABLE IF NOT EXISTS runs(
              id INTEGER PRIMARY KEY,created TEXT DEFAULT CURRENT_TIMESTAMP,
              vessel TEXT,body TEXT,script TEXT,source TEXT,build TEXT,start_ut REAL,
              initial TEXT,reason TEXT DEFAULT 'open');
            CREATE TABLE IF NOT EXISTS events(
              run INTEGER,ut REAL,kind TEXT,detail TEXT,version INTEGER);
            CREATE INDEX IF NOT EXISTS events_per_run ON events(run,kind);
            CREATE INDEX IF NOT EXISTS trials_per_group ON trials(group_id);
            CREATE TABLE IF NOT EXISTS samples(
              run INTEGER,ut REAL,t REAL,version INTEGER,values_text TEXT,
              PRIMARY KEY(run,t));
        )sql");
        exec(db,"UPDATE runs SET reason='interrupted' WHERE reason='open'");
        writer=std::thread(&Archive::work,this);
    } catch(...) {sqlite3_close(db);CloseHandle(lockFile);throw;}
}
Archive::~Archive(){
    {std::lock_guard lock(mutex);closing=true;}
    ready.notify_all();writer.join();sqlite3_close(db);CloseHandle(lockFile);
}
void Archive::post(Job fn) {
    {std::lock_guard lock(mutex);jobs.push_back(std::move(fn));}
    ready.notify_one();
}
void Archive::work() {
    for(;;) {
        Job job;
        {
            std::unique_lock lock(mutex);
            ready.wait(lock,[&]{return closing||!jobs.empty();});
            if(jobs.empty()) return;
            job=std::move(jobs.front());jobs.pop_front();
        }
        try {job(db);} catch(const std::exception& e){bus.log(std::string("! Archive: ")+e.what());}
    }
}
int Archive::newGroup(const std::string& name) {
    std::promise<int> promise;
    auto result=promise.get_future();
    post([&](sqlite3* d){
        try {
            Statement q(d,"INSERT INTO experiments(name) VALUES(?)");
            q.args(name);q.next();promise.set_value(int(sqlite3_last_insert_rowid(d)));
        } catch(...) {promise.set_exception(std::current_exception());}
    });
    return result.get();
}

void Archive::review(int group) {
    post([this,group](sqlite3* d){
        Review result;
        Statement find(d,"SELECT id,name FROM experiments WHERE closed=0 AND (?=0 OR id=?) AND EXISTS(SELECT 1 FROM trials WHERE group_id=experiments.id) ORDER BY id LIMIT 1");
        find.args(group,group);
        if(!find.next()) {if(group)bus.log("No unsaved trials in group");return;}
        result.group=sqlite3_column_int(find.p,0);result.name=find.text(1);
        Statement q(d,R"sql(SELECT run,script,reason,duration,metrics,
            (SELECT count(*) FROM scratch.curves c WHERE c.run=t.run),
            (SELECT detail FROM events WHERE run=t.run AND kind='params' ORDER BY rowid DESC LIMIT 1)
            FROM trials t JOIN runs ON t.run=runs.id WHERE group_id=? ORDER BY run)sql");
        q.args(result.group);
        while(q.next()) {
            Trial t;
            t.id=sqlite3_column_int(q.p,0); t.script=q.text(1);t.reason=q.text(2);
            t.duration=sqlite3_column_double(q.p,3);t.metrics=parse(q.text(4));
            t.frames=sqlite3_column_int(q.p,5);t.params=parse(q.text(6));
            t.keep=t.frames>0;
            result.trials.push_back(std::move(t));
        }
        std::lock_guard lock(bus.mutex); bus.events.review=std::move(result);
    });
}

void Archive::save(int group,std::vector<int> selected) {
    post([this,group,selected=std::move(selected)](sqlite3* d){
        exec(d,"BEGIN IMMEDIATE");
        try {
            Statement close(d,"UPDATE experiments SET closed=1 WHERE id=? AND closed=0");
            close.args(group);close.next();
            if(!sqlite3_changes(d)) throw std::runtime_error("Group already closed or unknown");
            for(int run:selected) {
                Statement tag(d,"UPDATE trials SET kept=1 WHERE group_id=? AND run=? AND kept IS NULL");
                tag.args(group,run);tag.next();
                if(!sqlite3_changes(d)) throw std::runtime_error("Selection does not belong to group");
                Statement copy(d,"INSERT INTO curves SELECT * FROM scratch.curves WHERE run=?");
                copy.args(run);copy.next();
            }
            Statement drop(d,"DELETE FROM scratch.curves WHERE run IN(SELECT run FROM trials WHERE group_id=?)");
            drop.args(group);drop.next();
            Statement tag(d,"UPDATE trials SET kept=0 WHERE group_id=? AND kept IS NULL");
            tag.args(group);tag.next();
            exec(d,"COMMIT");
        } catch(...) {exec(d,"ROLLBACK");throw;}
        bus.log("Group "+std::to_string(group)+": kept "+std::to_string(selected.size())+" curves. All summaries retained.");
        std::lock_guard lock(bus.mutex);bus.events.resolved=group;
    });
}
int Archive::begin(const Status& s,const Program& p,double ut) {
    std::promise<int> id;
    auto result=id.get_future();
    post([&](sqlite3* d){
        try {
            exec(d,"BEGIN");
            Statement q(d,"INSERT INTO runs(vessel,body,script,source,build,start_ut,initial) VALUES(?,?,?,?,?,?,?)");
            q.args(s.vessel,s.body,p.name,std::string{},p.build,ut,describe(channels(s.s)));q.next();
            int run=int(sqlite3_last_insert_rowid(d));
            // Keep one source snapshot for repeated trials of the same queue.
            if(!p.source.empty()) {
                int sourceId=0;
                Statement lookup(d,"SELECT id FROM sources WHERE content=? ORDER BY id DESC LIMIT 1");
                lookup.args(p.source);
                if(lookup.next())sourceId=sqlite3_column_int(lookup.p,0);
                else {
                    Statement add(d,"INSERT INTO sources(content) VALUES(?)");
                    add.args(p.source);add.next();sourceId=int(sqlite3_last_insert_rowid(d));
                }
                Statement link(d,"INSERT INTO run_sources VALUES(?,?)");
                link.args(run,sourceId);link.next();
            }
            Statement trial(d,"INSERT INTO trials(run,group_id,kept) VALUES(?,?,?)");
            trial.args(run,s.groupId);
            if(!s.groupId)trial.bind(3,1);
            trial.next();
            exec(d,"COMMIT");
            id.set_value(run);
        } catch(...) {sqlite3_exec(d,"ROLLBACK",nullptr,nullptr,nullptr);id.set_exception(std::current_exception());}
    });
    return result.get();
}
void Archive::end(int run,std::string reason,Values metrics,double duration) {
    post([=](sqlite3* d){
        Statement q(d,"UPDATE runs SET reason=? WHERE id=?");q.args(reason,run);q.next();
        Statement t(d,"UPDATE trials SET metrics=?,duration=? WHERE run=?");
        t.args(describe(metrics),duration,run);t.next();
    });
}
void Archive::event(int run,double ut,std::string kind,std::string text,int version) {
    post([=](sqlite3* d){Statement q(d,"INSERT INTO events VALUES(?,?,?,?,?)");q.args(run,ut,kind,text,version);q.next();});
}
void Archive::sample(int run,double ut,double t,int version,Values values) {
    post([=,v=std::move(values)](sqlite3* d){
        std::string names;
        std::vector<double> data;
        for(auto& [k,x]:v){names+=k+" ";data.push_back(x);}
        Statement lookup(d,"SELECT id FROM layouts WHERE channels=?");
        lookup.args(names);
        int layout=0;
        if(lookup.next()) layout=sqlite3_column_int(lookup.p,0);
        else {
            Statement insert(d,"INSERT INTO layouts(channels) VALUES(?)");
            insert.args(names);insert.next();layout=int(sqlite3_last_insert_rowid(d));
        }
        Statement mode(d,"SELECT group_id FROM trials WHERE run=?");
        mode.args(run);
        if(!mode.next()) throw std::runtime_error("Unknown trial");
        Statement q(d,sqlite3_column_int(mode.p,0)?
            "INSERT INTO scratch.curves VALUES(?,?,?,?,?,?)":"INSERT INTO curves VALUES(?,?,?,?,?,?)");
        q.args(run,t,ut,version,layout);
        sqlite3_bind_blob(q.p,6,data.data(),int(data.size()*sizeof(double)),SQLITE_TRANSIENT);
        q.next();
    });
}
Values Archive::parameters(int run,int version) {
    std::promise<Values> result;
    auto future=result.get_future();
    post([&](sqlite3* d) {
        try {
            Statement q(d,"SELECT detail FROM events WHERE kind='params' AND run=? AND version=?");
            q.args(run,version);
            if(!q.next()) throw std::runtime_error("Unknown run or parameter version");
            result.set_value(parse(q.text(0)));
        } catch(...) {result.set_exception(std::current_exception());}
    });
    return future.get();
}
void Archive::query(Words w) {
    post([this,w](sqlite3* d) {
        if(w[0]=="runs") {
            Statement q(d,R"sql(SELECT r.id,created,script,reason,coalesce(e.id||' / '||e.name,'v1.0'),metrics,
                CASE WHEN t.run IS NULL OR kept=1 THEN 'saved' WHEN kept=0 THEN 'summary' ELSE 'pending' END,printf('%.2f',duration)
                FROM runs r LEFT JOIN trials t ON t.run=r.id LEFT JOIN experiments e ON e.id=t.group_id
                ORDER BY r.id DESC LIMIT 100)sql");
            while(q.next()) bus.log("#"+q.text(0)+"  "+q.text(4)+"  "+q.text(2)+"  "+q.text(3)+"  "+q.text(7)+" s  ["+q.text(6)+"] "+q.text(5));
            return;
        }
        int id=number(w.at(1));
        if(w[0]=="history"||w[0]=="events") {
            Statement q(d,"SELECT ut,kind,detail,version FROM events WHERE run=? ORDER BY rowid");
            q.args(id);
            while(q.next()) if(w[0]=="events"||q.text(1)=="params")
                bus.log("UT "+q.text(0)+"  "+q.text(1)+" v"+q.text(3)+"  "+q.text(2));
            return;
        }
        if(w[0]=="export") {
            if(w.size()>2&&w[2]!="csv") throw std::runtime_error("Use export ID csv");
            auto path=folder/("run-"+std::to_string(id)+".csv");
            writeCsv(path,load(d,id));bus.log("Saved "+utf8(path));return;
        }
        Replay replay;
        replay.runs.emplace(id,load(d,id));
        if(w[0]=="compare") {
            auto other=number(w.at(2));
            if(id==other) throw std::runtime_error("Choose two different runs");
            replay.runs.emplace(other,load(d,other));
            replay.only={w.at(3)};
        }
        std::lock_guard lock(bus.mutex);bus.events.replay=std::move(replay);
    });
}
}
