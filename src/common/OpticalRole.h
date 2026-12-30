//
// OMNeT Optical Network Simulator
//

#pragma once

#include <omnetpp.h>

using namespace omnetpp;

// Role of a module in the optical network, declared in NED with @opticalRole(<role>).
// NED subtypes inherit it, so code MUST read the role instead of matching type names.
enum class OpticalRole { None, Transponder, Oxc, Roadm, Amplifier };

OpticalRole opticalRole(const cModule *mod);

// OXC or ROADM: a node with WSS degrees and a switch matrix
inline bool isSwitchingNode(OpticalRole role) { return role == OpticalRole::Oxc || role == OpticalRole::Roadm; }
