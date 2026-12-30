//
// OMNeT Optical Network Simulator
//

#include "OpticalRole.h"

#include <cstring>

OpticalRole opticalRole(const cModule *mod)
{
    if (mod == nullptr)
        return OpticalRole::None;
    cProperty *prop = mod->getProperties()->get("opticalRole");
    if (prop == nullptr || prop->getNumValues("") == 0)
        return OpticalRole::None;
    const char *role = prop->getValue("", 0);
    if (strcmp(role, "transponder") == 0)
        return OpticalRole::Transponder;
    if (strcmp(role, "oxc") == 0)
        return OpticalRole::Oxc;
    if (strcmp(role, "roadm") == 0)
        return OpticalRole::Roadm;
    if (strcmp(role, "amplifier") == 0)
        return OpticalRole::Amplifier;
    throw cRuntimeError(mod, "Unknown @opticalRole(%s)", role);
}
