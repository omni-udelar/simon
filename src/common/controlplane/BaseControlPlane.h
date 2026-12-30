//
// OMNeT Optical Network Simulator
//

#ifndef BASECONTROLPLANE_H
#define BASECONTROLPLANE_H

#include <omnetpp.h>
#include <string>
#include "inet/clock/common/ClockEvent.h"
#include "inet/queueing/server/PacketServer.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

class BaseControlPlane : public PacketServer
{
  public:
    virtual ~BaseControlPlane();

  protected:
    int pendingMessageId;         // ID of the last configuration message received
    cXMLElement *configXml;       // Current XML configuration file
    std::string configError_;     // why the current configuration was refused; empty: applied

    /// Refuses the configuration being applied: the reply is a NACK carrying the reason. A
    /// device refuses a configuration as a whole and leaves its state as it was before it.
    void refuse(const std::string &reason);

  public:
    virtual void initialize(int stage) override;
    virtual void initialize() override;
    virtual void finish() override;

    virtual bool canStartProcessingPacket() override;
    virtual void endProcessingPacket() override;

    virtual void handleConfigMessage(cMessage *configMsg);
    virtual void configureModule();
    virtual void sendAck();
};
#endif // BASECONTROLPLANE_H
