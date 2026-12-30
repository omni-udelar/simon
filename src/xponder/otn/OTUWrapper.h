//
// OMNeT Optical Network Simulator
//

#ifndef __OTUWRAPPER_H
#define __OTUWRAPPER_H

#include "OTNWrapperBase.h"
#include "OtnTypes.h"

#include <map>

/**
 * OTU and high-order ODU termination of a line port. Low-order ODUs share it by tributary
 * slots, each already paced at its own rate, so it adds no serialization of its own: the
 * transmitter is the line. On receive it demultiplexes by tributary port (TPN).
 */
class OTUWrapper : public OTNWrapperBase
{
  protected:
    struct Tributary {
        int clientIndex;
        OduSpec spec;
        std::string slots;
    };
    OtuSpec otu;
    std::map<int, Tributary> tributaries; // by TPN

    virtual bool OTNEncapsulate() override;
    virtual void OTNDencapsulateAndSend(cMessage *msg) override;

  public:
    virtual void setOtu(const OtuSpec &spec);
    const OtuSpec &getOtu() const { return otu; }
    /// Delivers frames of this TPN to clientOut[clientIndex] if they announce the same ODU and slots
    virtual void addTributary(int tributaryPort, int clientIndex, const OduSpec &spec, const std::string &slots);
    virtual void removeTributary(int tributaryPort);
};
#endif // __OTUWRAPPER_H
