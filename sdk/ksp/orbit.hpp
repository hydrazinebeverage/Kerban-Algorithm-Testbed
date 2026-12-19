#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ksp::orbit {
// Kerbin launch from the KSC, eastbound. Altitudes are ASL except for the
// pitch program, which starts relative to the pad. All times are KSP UT.
struct Settings {
    double target=80000,tolerance=2000;
    double turnStart=150,turnEnd=42000,exponent=.65;
    double maxThrottle=1,trim=3000,lead=.5,timeout=900;
};
struct Sample {
    double time,alt,vs,ap,pe,eta,mass,available,isp;
};
enum class Phase { Rise=1, Turn, Coast, Circularize, Complete };
struct Demand {
    double pitch=90,throttle=0,remaining=0;
};
struct Flight {
    double radius,mu,atmosphere,pad;
    Phase phase=Phase::Rise;
    void validate(const Settings& c) const {
        if(!(radius>0 && mu>0 && atmosphere>=0 && c.target-c.tolerance>atmosphere &&
             c.target>pad+c.turnEnd && c.turnStart<c.turnEnd && c.tolerance>0 &&
             c.maxThrottle>0 && c.maxThrottle<=1 && c.trim>0 && c.exponent>0))
            throw std::runtime_error("Check target, tolerance, atmosphere and turn heights");
    }
    Demand update(const Sample& s,const Settings& c) {
        validate(c);
        if(!std::isfinite(s.ap) || !std::isfinite(s.pe) || !std::isfinite(s.eta) ||
           !std::isfinite(s.alt) || !std::isfinite(s.vs) || !(s.mass>0) || !std::isfinite(s.mass) ||
           !(s.time>=0) || !std::isfinite(s.available) || !(s.available>=0) ||
           s.pe>s.ap || s.eta<0)
            throw std::runtime_error("Invalid KSP orbit telemetry");
        if(s.time>c.timeout)throw std::runtime_error("Orbit timeout");
        if(s.time>15 && s.alt-pad<10)throw std::runtime_error("No climb; check clamps, TWR and staging");
        if(s.ap<0 || s.ap>c.target*2)throw std::runtime_error("Unexpected apoapsis or escape trajectory");
        if(phase==Phase::Complete)return {0,0,0};
        if(s.pe>=c.target-c.tolerance && s.ap<=c.target+c.tolerance) {
            phase=Phase::Complete;
            return {0,0,0};
        }
        if(phase==Phase::Rise || phase==Phase::Turn) {
            if(s.vs < -30)throw std::runtime_error("Ascent descending; check turn and thrust");
            double fraction=std::clamp((s.alt-pad-c.turnStart)/(c.turnEnd-c.turnStart),0.,1.);
            double angle=90*(1-std::pow(fraction,c.exponent));
            if(fraction>0)phase=Phase::Turn;
            double gap=c.target-s.ap;
            if(gap>std::min(100.,c.tolerance*.2))
                return {angle,c.maxThrottle*std::clamp(gap/c.trim,.10,1.),0};
            phase=Phase::Coast;
        }
        double ra=radius+s.ap,rp=radius+s.pe,r=radius+s.alt;
        if(!(rp>0 && ra>=rp && r>0))throw std::runtime_error("Invalid ellipse");
        // kRPC apsides give orbital speed at Ap without mixing in surface rotation.
        double va=std::sqrt((mu/ra)*(2*rp/(ra+rp)));
        double dv=std::max(0.,std::sqrt(mu/ra)-va);
        double accel=s.available*c.maxThrottle/s.mass;
        // Combined Isp may be undefined on an unpowered stack. The coast
        // estimate can fall back to current acceleration without this field.
        double ve=std::isfinite(s.isp) && s.isp>0 ? s.isp*9.80665 : 0;
        double burn=accel>0 ? (ve>0 ? -ve*std::expm1(-dv/ve) : dv)/accel : 0;
        if(phase==Phase::Coast) {
            if(s.ap<atmosphere || (s.vs < -5 && s.alt<atmosphere))
                throw std::runtime_error("Apoapsis too low or missed; raise target");
            if(s.vs>0 && s.eta>c.lead*burn && s.eta>1)
                return {0,0,dv};
            phase=Phase::Circularize;
        }
        // Finite KSP burns: aim along the local horizon, correcting residual climb.
        double shortfall=std::sqrt(mu/r)-va*ra/r;
        if(shortfall<-.5 || (shortfall<.3 && std::abs(s.vs)<.8))
            throw std::runtime_error("Outside orbit tolerance; check Ap/Pe and adjust burn_lead");
        if(s.vs < -50 && s.alt<atmosphere)throw std::runtime_error("Missed insertion");
        double remaining=std::hypot(std::max(0.,shortfall),s.vs);
        double pitch=std::clamp(std::atan2(-s.vs,std::max(5.,shortfall))*57.295779513,-25.,25.);
        double level=accel>0 ? std::clamp(remaining/(accel*1.4),.02,1.) : 1.;
        return {pitch,c.maxThrottle*level,remaining};
    }
};
}
