#pragma once
#include "runner.hpp"
#include <functional>
#include <condition_variable>
struct sqlite3;
namespace lab {
class Archive {
    Bus& bus;
    fs::path folder;
    sqlite3* db=nullptr;
    void* lockFile=nullptr;
    using Job=std::function<void(sqlite3*)>;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Job> jobs;
    bool closing=false;
    std::thread writer;
    void post(Job fn);
    void work();
public:
    Archive(Bus&,fs::path);
    ~Archive();
    int newGroup(const std::string& name);
    void review(int group=0);
    void save(int group,std::vector<int> selected);
    int begin(const Status&,const Program&,double ut);
    void event(int run,double ut,std::string kind,std::string text,int version=0);
    void end(int run,std::string reason,Values metrics={},double duration=0);
    void sample(int run,double ut,double time,int version,Values values);
    Values parameters(int run,int version);
    void query(Words);
};
}
