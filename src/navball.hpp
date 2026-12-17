#pragma once
#include "attitude.hpp"
#include <imgui.h>
#include <algorithm>
namespace lab {
inline void navball(const ksp::State& s,float radius) {
    namespace I=ImGui;
    auto* draw=I::GetWindowDrawList();
    auto origin=I::GetCursorScreenPos();
    ImVec2 c{origin.x+I::GetContentRegionAvail().x/2,origin.y+radius+9};
    I::Dummy({radius*2,radius*2+18});
    auto q=s.rotation;
    double length=0;
    for(auto n:q) length+=n*n;
    if(!std::isfinite(length)||length<1e-8) return;
    for(auto& n:q) n/=std::sqrt(length);
    auto up=local(q,{1,0,0});
    auto pixel=[&](double x,double z){return ImVec2(c.x+radius*x,c.y+radius*z);};
    draw->AddCircleFilled(c,radius+6,IM_COL32(8,16,24,255),100);
    // Split each scan line at the projected horizon.
    for(int row=-int(radius);row<=int(radius);++row) {
        double z=row/radius, half=std::sqrt(std::max(0.,1-z*z));
        double a=up[0],b=up[1],d=up[2]*z,k=a*a+b*b;
        double disc=k*half*half-d*d;
        std::array<double,4> cuts{-half,half,half,half};
        if(k>1e-10 && disc>0) {
            for(int i:{1,2}) cuts[i]=std::clamp((-a*d+(2*i-3)*std::abs(b)*std::sqrt(disc))/k,-half,half);
        }
        for(int i=0;i<3;++i) {
            if(cuts[i+1]<=cuts[i]) continue;
            double x=(cuts[i]+cuts[i+1])/2, y=std::sqrt(std::max(0.,half*half-x*x));
            bool sky=a*x+b*y+d>=0;
            ImU32 color=sky?IM_COL32(36,100+int(y*35),166+int(y*32),255):IM_COL32(121+int(y*29),78,55,255);
            draw->AddRectFilled(pixel(cuts[i],z),pixel(cuts[i+1],z+1/radius),color);
        }
    }
    auto pos=[&](double lat,double lon){return local(q,{sin(lat),cos(lat)*cos(lon),cos(lat)*sin(lon)});};
    auto segment=[&](ksp::Vec3 a,ksp::Vec3 b,ImU32 col,float width) {
        if(a[1]>=0 && b[1]>=0) draw->AddLine(pixel(a[0],a[2]),pixel(b[0],b[2]),col,width);
    };
    for(int p=-75;p<=75;p+=15) for(int h=0;h<360;h+=3)
        segment(pos(p*rad,h*rad),pos(p*rad,(h+3)*rad),p?IM_COL32(245,249,255,96):IM_COL32_WHITE,p?1:2);
    for(int h=0;h<360;h+=30) {
        for(int p=-90;p<90;p+=3)
            segment(pos(p*rad,h*rad),pos((p+3)*rad,h*rad),IM_COL32(245,249,255,70),1);
        auto v=pos(0,h*rad);
        if(v[1]>.4 && h%90==0) {
            std::string label(1,"NESW"[h/90]);
            draw->AddText(pixel(v[0]-.04,v[2]-.21),IM_COL32_WHITE,label.c_str());
        }
    }
    draw->AddCircle(c,radius+2,IM_COL32(88,119,140,255),100,2);
    const ImU32 amber=IM_COL32(255,202,89,255);
    draw->AddCircle(c,5,amber,18,2);
    for(int sign:{-1,1}) {
        draw->AddLine(pixel(sign*.06,0),pixel(sign*.30,0),amber,3);
        draw->AddLine(pixel(sign*.30,0),pixel(sign*.30,-.08),amber,3);
    }
}
}
