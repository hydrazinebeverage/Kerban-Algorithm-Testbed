#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace ksp {
using Vec3 = std::array<double, 3>;
using Quaternion = std::array<double, 4>; // x y z w, vessel relative to local surface
struct Inputs {
    double pitch{}, yaw{}, roll{}, throttle{};
};
struct State {
    double ut{}, elapsed{}, dt{};
    double altitude{}, surface_altitude{}, latitude{}, longitude{};
    double speed{}, vertical_speed{}, horizontal_speed{};
    Vec3 position{}, velocity{}, displacement{}; // body-fixed, metres, m/s
    double pitch{}, heading{}, roll{}; // degrees
    Quaternion rotation{0,0,0,1};
    Inputs input{};
    double mass{}, available_thrust{}, gravity{};
};
enum Channel : uint32_t { Pitch=1, Yaw=2, Roll=4, Throttle=8, All=15 };
struct Command {
    uint32_t mask{};
    Inputs values{};
};
inline bool valid(const Command& c) {
    auto [p,y,r,t]=c.values;
    return !(c.mask & ~All) && std::abs(p)<=1 && std::abs(y)<=1 &&
           std::abs(r)<=1 && t>=0 && t<=1;
}
inline void apply(Inputs& v, const Command& c) {
    if (c.mask & Pitch) v.pitch=c.values.pitch;
    if (c.mask & Yaw) v.yaw=c.values.yaw;
    if (c.mask & Roll) v.roll=c.values.roll;
    if (c.mask & Throttle) v.throttle=c.values.throttle;
}
}
