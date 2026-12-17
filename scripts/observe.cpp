#include <ksp/script.hpp>
class Observe : public ksp::Script {
    double seconds=0;
    void declare_parameters() override { param("duration",5,0.1,600,"s"); }
    void update(double dt) override {
        metric("max_altitude",state().altitude,ksp::Stat::Max);
        record("height_km",state().altitude/1000);
        seconds+=dt;
        if(seconds>=param("duration")) finish();
    }
    void on_stop() override { log("Observation finished"); }
};
KSP_SCRIPT(Observe)
