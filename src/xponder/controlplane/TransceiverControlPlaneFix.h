//
// OMNeT Optical Network Simulator
//

#ifndef __TRANSCEIVER_CONTROL_PLANE_FIX_H
#define __TRANSCEIVER_CONTROL_PLANE_FIX_H

#include <optional>
#include <vector>

#include <omnetpp.h>

#include "common/OpticalGrid.h"
#include "common/controlplane/BaseControlPlane.h"
#include "common/controlplane/ConfigData.h"
#include "xponder/otn/ConfigurableClassifier.h"
#include "xponder/otn/ODUWrapper.h"
#include "xponder/otn/OTUWrapper.h"
#include "xponder/transmission/OpticalDestreamingReceiver.h"
#include "xponder/transmission/OpticalStreamingTransmitter.h"

#include "inet/linklayer/common/MacAddress.h"

using namespace omnetpp;

/**
 * Transponder control plane. Provisions the transceiver from the operational mode and the OTN
 * interfaces: one OTU per line port, whose rate follows the mode, and low-order ODUs in its
 * tributary slots. ODUs come from the otnConfig parameter, from runtime OTN configurations,
 * or, when none is configured, are sized to share each OTU equally.
 */
class TransceiverControlPlaneFix : public BaseControlPlane
{
  protected:
    int numLinePorts;
    int numODUPerOTU;
    OpticalGrid *grid_;

    // Pointers to submodules of the transponder
    cModule *transponder_;
    ConfigurableClassifier *oduMapper_;
    std::vector<ODUWrapper *> odu_;
    std::vector<OTUWrapper *> otu_;
    std::vector<OpticalStreamingTransmitter *> transmitter_;
    std::vector<OpticalDestreamingReceiver *> receiver_;

    struct ClientPort {
        MacAddress clientMacAddress;
        MacAddress xPonderMacAddress;
        double datarate = 0;
    };
    std::vector<ClientPort> clientPorts;

    struct OtuState {
        OTUServiceConfig config;
        OtuSpec rate;               ///< in effect: the configured one, or the operational mode's
        TributarySlotMap slots;
        bool derivedOdus = false;   ///< its ODUs are derived, not configured
        bool derivedByDefault = false; ///< otnConfig configured none: deleting its last ODU derives them again
    };
    std::vector<OtuState> otus;
    std::vector<std::optional<ODUServiceConfig>> oduConfigs; ///< by ODU index

    virtual void initialize(int stage) override;

    virtual void configureModule() override;
    /// Merges (provisions the line port and lights its laser) or deletes an OTSi interface
    virtual void configureOtsi(const OtsiInterface &otsi);
    /// Merges or deletes ODU interfaces, then maps the client ports to the ODUs again
    virtual void configureOdus(const std::vector<OduInterface> &interfaces);

    virtual void mapMACClientToODU(MacAddress clientMacAddress, int ODUInterfaceId);
    /// Maps every client port to the ODU that carries it: a configured ODU takes a client port
    /// from a derived one (a client port rides one ODU)
    virtual void remapClients();

    /// Sets the OTU rate in effect and provisions its ODUs again on the new slots
    virtual void applyOtuRate(int port, const OtuSpec &rate);
    /// ODUs that share the OTU equally, one per ODU module
    virtual void deriveOdus(int port);
    /// Derives and provisions the ODUs of a line port that has none configured any more
    virtual void restoreDerivedOdus(int port);
    /// Allocates the ODU's tributary slots and provisions it; returns the reason it cannot
    virtual std::string provisionOdu(const ODUServiceConfig &cfg);
    virtual void deprovisionOdu(int odu);
};

#endif // __TRANSCEIVER_CONTROL_PLANE_FIX_H
