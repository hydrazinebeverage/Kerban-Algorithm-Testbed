#pragma once
#include "lab.hpp"
#include <ksp/protocol.hpp>
#include <future>
namespace lab {
struct Program {
    fs::path exe;
    std::string name,source,build;
    std::string alias;
    ksp::wire::Reply schema{};
    bool modern=false;
};
using Queue=std::deque<Program>;
Queue prepare(fs::path root,Words paths,Bus& bus);
class Child {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Child(const fs::path& exe);
    ~Child();
    bool alive();
    ksp::wire::Reply request(const ksp::wire::Request& r);
};
}
