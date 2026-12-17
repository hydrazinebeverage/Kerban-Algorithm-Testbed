#include <ksp/script.hpp>
struct Bad : ksp::Script {
    int n=0;
    void setup() override {param("mode",0,0,2);}
    void update(double) override {
        if(n++==0) {throttle(.7);return;}
        if(param("mode")==1) Sleep(5000);
        if(param("mode")==2) ExitProcess(11);
        throttle(2);
    }
};
KSP_SCRIPT(Bad)
