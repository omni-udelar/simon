//
// OMNeT Optical Network Simulator
//

#ifndef __OTUTRANSCEIVERMAPPER_H
#define __OTUTRANSCEIVERMAPPER_H

#include <vector>

#include <omnetpp.h>

#include "inet/common/packet/Packet.h"
#include "inet/queueing/base/PacketProcessorBase.h"
#include "inet/queueing/common/ActivePacketSourceRef.h"
#include "inet/queueing/common/PassivePacketSinkRef.h"
#include "inet/queueing/contract/IActivePacketSource.h"
#include "inet/queueing/contract/IPassivePacketSink.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

/**
 * Connects OTU i to transceiver i, in both directions. Toward the line it passes the
 * transmitter's back-pressure to the OTU: the OTU waits while the transmitter is busy.
 */
class OTUTransceiverMapper : public PacketProcessorBase, public IPassivePacketSink, public IActivePacketSource
{
  protected:
    int numOtuPorts = 0;
    int numTransceiverPorts = 0;
    std::vector<PassivePacketSinkRef> transmitters; // by trxOut index
    std::vector<ActivePacketSourceRef> otus;        // by otuIn index

    virtual void initialize(int stage) override;
    virtual void routePacket(Packet *packet, const cGate *arrivalGate);
    int checkIndex(const cGate *gate, int size) const;

  public:
    virtual bool supportsPacketPushing(const cGate *gate) const override { return true; }
    virtual bool supportsPacketPulling(const cGate *gate) const override { return false; }

    // IPassivePacketSink, toward the OTUs and the receivers
    virtual bool canPushSomePacket(const cGate *gate) const override;
    virtual bool canPushPacket(Packet *packet, const cGate *gate) const override { return canPushSomePacket(gate); }
    virtual void pushPacket(Packet *packet, const cGate *gate) override;
    virtual void pushPacketStart(Packet *packet, const cGate *gate, bps datarate) override;
    virtual void pushPacketEnd(Packet *packet, const cGate *gate) override;
    virtual void pushPacketProgress(Packet *packet, const cGate *gate, bps datarate, b position, b extraProcessableLength = b(-1)) override;

    // IActivePacketSource, toward the transmitters
    virtual IPassivePacketSink *getConsumer(const cGate *gate) override;
    virtual void handleCanPushPacketChanged(const cGate *gate) override;
    virtual void handlePushPacketProcessed(Packet *packet, const cGate *gate, bool successful) override {}
};

#endif // __OTUTRANSCEIVERMAPPER_H
