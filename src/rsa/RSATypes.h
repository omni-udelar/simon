#pragma once
#include <string>
#include <vector>
#include <bitset>
#include "common.h"

// Number of 12.5 GHz spectral slots in the C-band (191.6–195.9 THz).
// (195.9 - 191.6) THz / 0.0125 THz = 344 slots.
constexpr int NUM_SPECTRAL_SLOTS = 344;

// ---------------------------------------------------------------------
// Inline Element Along a Link (e.g., EDFA between fiber spans)
// ---------------------------------------------------------------------
struct IntermediateElement {
    std::string moduleName;          // e.g., "edfaLannionRennes1"
    std::string moduleType;          // "OpticalAmplifier"
    int gateIndex = 0;               // its in[i]/out[i] on this link
    double fiberLengthBefore;        // km — fiber segment before this element
    double fiberAttenuationBefore;   // dB/km for that segment
    double engineeredSpanlossBefore; // dB, planning value of that span (OpenROADM engineered-spanloss)
};

// ---------------------------------------------------------------------
// Physical Link Representation
// ---------------------------------------------------------------------
/**
 * Represents a directed optical link between two network modules.
 * Tracks spectral slot occupancy for RSA algorithms.
 * May contain inline elements (EDFAs) recorded as metadata for GNPy.
 */
// Operational state of a link as seen by the controller (from device alarms)
enum class LinkOperState { IN_SERVICE, OUT_OF_SERVICE };

struct Link {
    std::string srcModule;        // Source module name
    std::string srcGate;          // Source output gate name
    std::string dstModule;        // Destination module name
    std::string dstGate;          // Destination input gate name
    double length;                // Physical length in kilometers (total, including all segments)
    std::bitset<NUM_SPECTRAL_SLOTS> slots;  // Slot occupancy (0 = free)
    Link* reverseLink = nullptr;  // Pointer to the reverse direction link (paired ports)
    std::vector<IntermediateElement> intermediates;  // Inline EDFAs along this link
    double lastSegmentLength = 0;        // km — fiber segment after last intermediate to dst
    double lastSegmentAttenuation = 0.2; // dB/km for the final segment
    double lastSegmentEngineeredSpanloss = 0; // dB, planning value of the final span
    LinkOperState operState = LinkOperState::IN_SERVICE; // OUT_OF_SERVICE links are not routable
};

// ---------------------------------------------------------------------
// Lightpath Configuration Step
// ---------------------------------------------------------------------
/**
 * Represents a single hop in a computed lightpath.
 * Used by the controller to configure OXCs and transponders.
 */
struct PathStep {
    std::string moduleName;       // Module to configure (OXC or transponder)
    std::string inputGate;        // Input gate for incoming optical signal
    std::string outputGate;       // Output gate for outgoing optical signal
    int wavelength;               // Assigned slot/frequency index (absolute low-edge startSlot)
    int slotsUsed = 1;            // Number of 12.5 GHz slots for this channel
    double rateGbps = 0.0;        // Demand bitrate this lightpath must carry
    std::string modulation;       // Modulation format name (e.g., "8QAM")
    std::string operationalMode;  // OpenROADM operational-mode name (transponder steps)
    double preFecBerTcaHigh = 0;  // receiver TCA on pre-FEC BER: raised above, 0 = none (transponder steps)
    double preFecBerTcaLow = 0;   // cleared below
    LinkType connectionType = EXPRESS; // Connection type (EXPRESS, ADD, DROP, TURNBACK)
    int direction = 0;            // 0 = forward, 1 = backward (for bidirectional demands)
};
