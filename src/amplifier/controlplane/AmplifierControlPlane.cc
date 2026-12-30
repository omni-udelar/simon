//
// OMNeT Optical Network Simulator
//

#include "AmplifierControlPlane.h"
#include "OpticalAmplifier.h"
#include "common/controlplane/XMLMessages.h"

using namespace inet;

Define_Module(AmplifierControlPlane);

void AmplifierControlPlane::configureModule()
{
    // An edit-config of the ILA's line-amplifier: its target-gain (one amplifier per module)
    DeviceConfig cfg = parseDeviceConfig(configXml);
    if (cfg.lineAmplifiers.empty())
        return;
    double gain = cfg.lineAmplifiers.back().targetGain;

    // Get the core module (parent is BaseControlPlane, grandparent is OpticalAmplifier compound module)
    cModule *core = getParentModule()->getParentModule()->getSubmodule("core");
    if (!core) {
        EV_ERROR << "AmplifierControlPlane: 'core' submodule not found in parent!" << endl;
        return;
    }

    OpticalAmplifier *edfa = check_and_cast<OpticalAmplifier *>(core);
    edfa->setGain(gain);

    EV_INFO << "AmplifierControlPlane: set EDFA gain=" << gain << " dB" << endl;
}
