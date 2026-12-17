// Run in a flight scene only. This example opens a SECOND kRPC connection.
#define KSP_DIRECT
#include <ksp/script.hpp>
class DirectRead : public ksp::Script {
    void update(double) override {
        auto ship=context().space_center().active_vessel();
        if(ship) log("Direct connection: "+ship->name());
        finish();
    }
};
KSP_SCRIPT(DirectRead)
