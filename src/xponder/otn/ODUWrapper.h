//
// OMNeT Optical Network Simulator
//

#ifndef __ODUWRAPPER_H
#define __ODUWRAPPER_H

#include "OTNWrapperBase.h"
#include "OtnTypes.h"

/// What the control plane provisions on a low-order ODU termination (ODU-TTP-CTP)
struct OduProvisioning {
    OduSpec spec;
    ClientMapping mapping = ClientMapping::GFP_F;
    int payloadType = 0;
    int expPayloadType = 0;
    int tributaryPort = 0;      ///< TPN in the high-order ODU; 0 when mapped directly
    std::string tributarySlots; ///< canonical text of the slots the TPN occupies
};

/**
 * Low-order ODU termination. Serves client frames at the rate its ODU type and client mapping
 * give, and stamps the ODU overhead. Not provisioned, it carries nothing (ODU-OCI).
 */
class ODUWrapper : public OTNWrapperBase
{
  protected:
    bool provisioned = false;
    OduProvisioning config;

    virtual bool OTNEncapsulate() override;
    virtual void OTNDencapsulateAndSend(cMessage *msg) override;

  public:
    virtual void provision(const OduProvisioning &cfg);
    virtual void deprovision();
    bool isProvisioned() const { return provisioned; }
    const OduProvisioning &getProvisioning() const { return config; }
};
#endif // __ODUWRAPPER_H
