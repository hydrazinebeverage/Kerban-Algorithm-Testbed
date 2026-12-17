#include <ksp/vertical.hpp>
struct Ascent : ksp::VerticalSpeed {
    Ascent():VerticalSpeed(true){}
};
KSP_SCRIPT(Ascent)
