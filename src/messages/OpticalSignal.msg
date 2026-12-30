//
// OMNeT Optical Network Simulator
//

import inet.common.INETDefs;
import inet.physicallayer.common.Signal;

packet OpticalSignal extends inet::physicallayer::Signal
{
    // Signal Properties
    double power;
    double centralFrequency;
    double bandwidth;
    int modulationOrder;
    double baudRate;

    // Per-demand tracking (set by transmitter, used by elements for GNPy lookup)
    int demandId = -1;

    // Impairments (legacy)
    double dispersion; // Chromatic Dispersion (simplified)
    double kerrEffect; // Nonlinear Kerr effect (simplified)
    double signalQuality; //The Quality of the signal

    // GNPy physical layer impairments
    bool qotValid     = false; // true once an element stamped GNPy metrics (gsnr_db etc. are meaningful)
    double ase_power  = 0.0;   // ASE noise power [dBm]
    double nli_power  = 0.0;   // NLI noise power [dBm]
    double osnr_db    = 0.0;   // OSNR (ASE-only) [dB]
    double gsnr_db    = 0.0;   // Generalized SNR [dB]
    double pmd_ps     = 0.0;   // Accumulated PMD [ps]

    // QoT against the lightpath's OpenROADM operational mode, stamped at the receiver from GNPy
    bool modeQotValid      = false;
    double osnr01nm_db     = 0.0;  // OSNR at the receiver [dB, 0.1 nm]
    double requiredOsnr_db = 0.0;  // the mode's required OSNR [dB, 0.1 nm]
    double cdPenalty_db    = 0.0;  // CD penalty computed by GNPy [dB]; +inf out of spec
    double pmdPenalty_db   = 0.0;  // PMD penalty computed by GNPy [dB]; +inf out of spec
}

// Continuous light on a fiber, modelled as discrete on/off events.
// isOsc marks the Optical Supervisory Channel (out-of-band, ~1510 nm): it is
// terminated and re-launched at every span end (ROADM degree, inline EDFA) and
// never forwarded through an element.
packet LaserStatus extends OpticalSignal
{
    bool isOn;
    bool isOsc = false;
}
