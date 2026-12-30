#include "rsa/Modulation.h"
#include <algorithm>
#include <cmath>

std::vector<Modulation> getModulationTable() {
    // RSA heuristics, sorted by decreasing spectral efficiency: SimON's reach and hop limits,
    // not OpenROADM values. The QoT a format needs comes from the OpenROADM operational mode
    // (rsa/OperationalMode.cc). Slots are sized from rate / spectral efficiency, wider than the
    // 87.5 GHz OpenROADM spacing for the 63.1 GBd modes.
    //                  name    specEff  reach   hops
    return {
        {"16QAM", 4.0,  500.0, 4},
        {"8QAM",  3.0, 1000.0, 6},
        {"QPSK",  2.0, 2000.0, 10},
        {"BPSK",  1.0, 4000.0, 15}
    };
}

double getModulationOrder(const std::string& name)
{
    for (const auto& mod : getModulationTable())
        if (mod.name == name)
            return mod.spectralEff;   // bits/symbol == spectralEff for these formats
    return -1.0;
}

/// Standard flexi-grid slot bandwidth (ITU-T: 12.5 GHz).
static const double SLOT_BW_GHZ = 12.5;

double getSlotBandwidthGHz() {
    return SLOT_BW_GHZ;
}

