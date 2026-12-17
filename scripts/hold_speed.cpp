#include <ksp/vertical.hpp>
struct Hold : ksp::VerticalSpeed {
    Hold():VerticalSpeed(false){}
};
KSP_SCRIPT(Hold)
