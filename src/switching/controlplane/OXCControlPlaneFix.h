//
// OMNeT Optical Network Simulator
//

#ifndef __OXC_CONTROL_PLANE_FIX_H
#define __OXC_CONTROL_PLANE_FIX_H

#include <omnetpp.h>
#include <map>
#include <string>
#include <vector>

#include "common.h"
#include "common/controlplane/BaseControlPlane.h"
#include "common/controlplane/ConfigData.h"

#include "common/OpticalGrid.h"
#include "switching/OpticalDemux.h"
#include "switching/OpticalMux.h"
#include "switching/SwitchMatrix.h"

using namespace omnetpp;

class OXCControlPlaneFix : public BaseControlPlane
{
  protected:
    int numDegrees;
    int numChannelsPerDegree;

    cModule *oxc_;
    OpticalGrid *grid_;
    SwitchMatrix *matrix_;
    std::vector<OpticalDemux *> demuxes_;
    std::vector<OpticalMux *> muxes_;
    std::vector<OpticalDemux *> addFilters_;   // one per add port (ROADM only)

    // NMC-CTP interfaces the controller created: a port and the slot block of its channel
    struct NmcCtp {
        std::string port;
        int startSlot;
        int numSlots;
    };
    std::map<std::string, NmcCtp> nmcCtps_;

    // Record of a configured connection (a roadm-connection), used for teardown
    struct OXCConnection {
        std::string name; // connection-name
        int n;         // central frequency index
        int m;         // number of slots
        LinkType type; // original connection type (EXPRESS, ADD, DROP)
        int inPort;
        int outPort;
        int demuxFilterIdx; // output index of the filtering demux: the degree's, or the add port's for ADD
        int muxInputIdx;    // mux input index (-1 if not applicable, e.g. DROP)
        int matrixInPort;   // matrix input port
    };
    std::vector<OXCConnection> configuredConnections;

    // Array to keep track of the used wavelengths in each degree and direction
    // a 0 indicates that the wavelength is free, the subsequent numbers indicate
    // the connection id using that wavelength
    // Indexed by [degree][direction][wavelength]
    uint8_t ***degreeUsedWavelengths;
    int lastUsedWavelengthId = 1;

    simsignal_t spectrumUtilizationSignal;

    double computeSpectrumUtilization() const;

    virtual void initialize(int stage) override;

    virtual void configureModule() override;

    /// Installs a connection; returns why it cannot be installed (empty: installed), in which
    /// case nothing was changed
    virtual std::string createConnection(int centralFrequency, int numSlots, LinkType connectionType, int inPort, int outPort);
    /// Applies an edit-config (NMC-CTP interfaces and roadm-connections) as a whole, or refuses
    /// it (rpc-error) leaving the node as it was
    virtual void applyConfig(const DeviceConfig &cfg);
    /// The connection between two NMC-CTPs: its type and the add, drop or degree ports it joins
    virtual std::string connectionPorts(const NmcCtp &src, const NmcCtp &dst, LinkType &type, int &inPort, int &outPort);

    /// Removes a roadm-connection; one the node does not have is ignored
    virtual void removeConnection(const std::string &name);
};

#endif // __OXC_CONTROL_PLANE_FIX_H
