//
// OMNeT Optical Network Simulator
//

#ifndef __OTNWRAPPERBASE_H
#define __OTNWRAPPERBASE_H

#include <omnetpp.h>

#include "inet/queueing/server/PacketServer.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

/**
 * An ODU or OTU termination: stamps its overhead on the frames it serves and checks it on
 * the frames it receives. A frame takes (length + overheadBytes) * 8 * lengthScale / bitrate
 * to serve, unless the processingBitrate parameter replaces the rate.
 */
class OTNWrapperBase : public PacketServer
{
  protected:
    std::string txSAPI_;
    std::string txDAPI_;
    std::string expSAPI_;
    std::string expDAPI_;
    b packetSize;

    double serviceBitrate = INFINITY;
    int overheadBytes = 0;
    double lengthScale = 1;
    double bitrateOverride = 0;

    cGate *serverIn = nullptr;

    /// Pulls the next frame and stamps the overhead; false if the frame was dropped
    virtual bool OTNEncapsulate() = 0;
    virtual void OTNDencapsulateAndSend(cMessage *msg) = 0;

    /// True if the received trail trace matches the expected one
    bool checkTrailTrace(const char *layer, const std::string &sapi, const std::string &dapi) const;

    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;

    virtual void scheduleProcessingTimer() override;
    virtual void startProcessingPacket() override;
    virtual void endProcessingPacket() override;

  public:
    virtual void setSAPIs(const std::string &txSAPI, const std::string &txDAPI,
                          const std::string &expSAPI, const std::string &expDAPI);
};
#endif // __OTNWRAPPERBASE_H
