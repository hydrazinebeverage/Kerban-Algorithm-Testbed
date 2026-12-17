#include <ksp/script.hpp>
struct Stats: ksp::Script {
    double initial{};
    void declare_parameters() override {param("bias",0,-5,5,"m");}
    void setup() override {
        initial=param("bias");
        consumed("bias");
    }
    void update(double) override {
        double x=state().altitude+initial;
        metric("last",x);
        metric("max",x,ksp::Stat::Max);
        metric("min",x,ksp::Stat::Min);
        metric("mean",x,ksp::Stat::Mean);
        metric("rms",x,ksp::Stat::RMS);
    }
};
KSP_SCRIPT(Stats)
