#pragma once
#include "ksp/types.hpp"
#include <numbers>
namespace lab {
constexpr double rad=std::numbers::pi/180;
inline ksp::Quaternion multiply(ksp::Quaternion a,ksp::Quaternion b) {
    auto [x,y,z,w]=a; auto [i,j,k,r]=b;
    return {w*i+x*r+y*k-z*j,w*j+y*r+z*i-x*k,w*k+z*r+x*j-y*i,w*r-x*i-y*j-z*k};
}
inline ksp::Quaternion demoRotation(double pitch,double heading,double roll) {
    auto axis=[](int n,double angle) {
        ksp::Quaternion q{}; q[n]=std::sin(angle*rad/2); q[3]=std::cos(angle*rad/2);
        return q;
    };
    return multiply(multiply(axis(0,heading),axis(2,-pitch)),axis(1,-90+roll));
}
// Surface vector in the vessel's right, forward, down axes.
inline ksp::Vec3 local(ksp::Quaternion q,ksp::Vec3 v) {
    auto [x,y,z,w]=q;
    auto [a,b,c,d]=multiply(multiply({-x,-y,-z,w},{v[0],v[1],v[2],0}),q);
    return {a,b,c};
}
}
