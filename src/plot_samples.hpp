#pragma once
#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <iterator>
#include <utility>
#include <vector>

namespace lab {
using Point=std::pair<double,double>;
using Series=std::deque<Point>;

// Freezing limits what we can read, without copying or pausing the incoming stream.
inline auto sampleEnd(const Series& a,double until) {
    return std::upper_bound(a.begin(),a.end(),until,[](double t,const Point& p){return t<p.first;});
}

inline const Point* nearest(const Series& a,double t,double until) {
    auto end=sampleEnd(a,until);
    if(end==a.begin())return nullptr;
    auto it=std::lower_bound(a.begin(),end,t,[](const Point& p,double x){return p.first<x;});
    if(it!=a.begin() && (it==end || t-(it-1)->first<it->first-t))--it;
    return &*it;
}

// A time-warp step can span the entire viewport. Include the visible ends
// of the line segment when fitting Y, without inventing stored samples.
inline void fitVisible(const std::vector<Point>& points,double low,double high,double& min,double& max) {
    for(size_t i=0;i<points.size();++i) {
        auto [x,y]=points[i];
        if(x<low || x>high) {
            if((x<low && i+1==points.size()) || (x>high && i==0))continue;
            auto [x2,y2]=points[x<low?i+1:i-1];
            if(x==x2)continue;
            y=std::lerp(y,y2,(std::clamp(x,low,high)-x)/(x2-x));
        }
        if(std::isfinite(y)){
            min=std::min(min,y);max=std::max(max,y);
        }
    }
}

// Limit only the render buffer. Keep both extrema in time order in dense
// pixel columns, and one neighbour at either edge for continuous line clipping.
inline std::vector<Point> plotSamples(const Series& a,double low,double high,double until,int pixels) {
    auto end=sampleEnd(a,until);
    if(end==a.begin() || low>std::prev(end)->first || high<a.front().first || !(low<high))return {};
    auto first=std::lower_bound(a.begin(),end,low,[](const Point& p,double t){return p.first<t;});
    auto last=std::upper_bound(first,end,high,[](double t,const Point& p){return t<p.first;});
    if(first!=a.begin())--first;
    if(last!=end)++last;
    pixels=std::clamp(pixels,1,8192);
    if(last-first<=2*pixels+2)return {first,last};
    std::vector<Point> out;
    out.reserve(2*pixels+2);
    out.push_back(*first++);
    --last;
    double scale=pixels/(high-low);
    auto column=[&](const Point& p){return std::clamp(int((p.first-low)*scale),0,pixels-1);};
    while(first!=last) {
        int x=column(*first);
        auto lo=first,hi=first;
        while(++first!=last && column(*first)==x) {
            if(first->second<lo->second)lo=first;
            if(first->second>hi->second)hi=first;
        }
        if(lo>hi)std::swap(lo,hi);
        out.push_back(*lo);
        if(hi!=lo)out.push_back(*hi);
    }
    out.push_back(*last);
    return out;
}
}
