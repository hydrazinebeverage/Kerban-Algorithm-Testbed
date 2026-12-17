#include <ksp/script.hpp>
class TestThrottle : public ksp::Script {
    double seconds=0;
    void declare_parameters() override {
        param("level",0.45,0,1);
        param("duration",2,0.1,60,"s");
    }
    void update(double dt) override {
        throttle(param("level"));
        seconds+=dt;
        if(seconds>=param("duration")) finish();
    }
};
KSP_SCRIPT(TestThrottle)
