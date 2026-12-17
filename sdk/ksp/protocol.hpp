#pragma once
#include "types.hpp"
#include <stdexcept>
#include <cstring>
#include <algorithm>
namespace ksp::wire {
constexpr uint32_t abi=0x4b530101;
constexpr int capacity=32;
struct Field {
    char name[48]{};
    double value{},min{},max{};
};
struct Fields {
    int count{};
    Field items[capacity]{};
    void put(std::string_view name,double v,double lo=0,double hi=0) {
        if(name.empty() || name.size()>=48 || !std::isfinite(v) || count>=capacity ||
           name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.")!=name.npos)
            throw std::invalid_argument("Invalid channel or too many fields");
        for(int i=0;i<count;++i) if(name==items[i].name) throw std::invalid_argument("Duplicate field");
        auto& f=items[count++];
        std::copy(name.begin(),name.end(),f.name);
        f.value=v; f.min=lo; f.max=hi;
    }
};
enum class Op : uint32_t { Setup, Tick, Stop, Describe };
struct Request {
    uint32_t version=abi;
    Op op{};
    bool demo{};
    State state{};
    Fields params{};
};
struct LegacyReply {
    uint32_t version=abi;
    bool done{},error{},direct{};
    Command command{};
    Fields fields{};
    char log[1024]{};
};
// v1.0 used exactly LegacyReply. Keep the request and the prefix unchanged.
struct Reply : LegacyReply {
    char units[capacity][24]{};
    Fields metrics{};
    Fields consumed{};
};
static_assert(sizeof(Reply)<16384);
static_assert(std::is_trivially_copyable_v<Request> && std::is_trivially_copyable_v<Reply>);
}
