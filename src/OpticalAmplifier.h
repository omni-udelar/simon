//
// OMNeT Optical Network Simulator
//
// OpticalAmplifier.h — EDFA module with dual-mode operation.
//
// Two modes:
//   - GNPy mode (gnpyEnabled && GnpyModule available): queries GnpyModule for
//     per-demand gain and GSNR at packet time.
//   - Simple mode (default): applies flat gain only, no noise modeling.
//

#ifndef __OPTICALAMPLIFIER_H
#define __OPTICALAMPLIFIER_H

#include <omnetpp.h>
#include <map>
#include <utility>
#include <vector>

#include "common/LaserStatusMaintainer.h"
#include "common/OtsPortMonitor.h"

#include "oos_features.h"

using namespace omnetpp;

#ifdef GNPY_INTEGRATION
class GnpyModule;  // Forward declaration
#endif

class OpticalAmplifier : public cSimpleModule
{
public:
    virtual ~OpticalAmplifier();

protected:
    // NED parameters (read in initialize)
    double gainTarget_dB_;   // Target gain [dB] — used in simple mode
    double noiseFigure_dB_;  // Noise figure [dB] — informational (GNPy uses catalog)
    bool gnpyEnabled_;       // Whether GNPy mode is active for this amplifier

#ifdef GNPY_INTEGRATION
    GnpyModule* gnpyModule_ = nullptr;  // Cached pointer to GNPy service module
    std::string elementUid_;              // This EDFA's GNPy element UID
#endif

    // OMNeT++ statistics signals
    simsignal_t outputPowerSignal_;
    simsignal_t gsnrSignal_;
    simsignal_t opticalAlarmSignal_;
    simsignal_t opticalPmSignal_;

    // OSC: terminated at every input (OTS port), launched on every output
    std::vector<OtsPortMonitor> oscMonitors_;
    std::vector<LaserStatusMaintainer> inputLaserStatus_; // lit channels per input, to re-announce on a gain change
    double oscFrequency_;    // THz
    double oscLaunchPower_;  // dBm
    cMessage *oscLaunchTimer_ = nullptr;

    void launchOsc();

    // Track output transmissionId per concurrent channel for streaming finishTx.
    // The key is (input gate, central frequency)
    std::map<std::pair<int, double>, txid_t> activeTxIds_;

    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void handleParameterChange(const char *parname) override;

public:
    // Called by the control plane (AmplifierControlPlane) to set this EDFA's
    // target gain. Physical power/GSNR are queried from GnpyModule at packet time.
    void setGain(double gain_dB);
};

#endif // __OPTICALAMPLIFIER_H
