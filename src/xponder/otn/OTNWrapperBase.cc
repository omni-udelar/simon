//
// OMNeT Optical Network Simulator
//

#include "OTNWrapperBase.h"

#include "inet/common/Units.h"
#include "inet/common/packet/Packet.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

void OTNWrapperBase::initialize(int stage)
{
    PacketServer::initialize(stage);
    if (stage == INITSTAGE_LOCAL) {
        serverIn = gate("serverIn");
        bitrateOverride = par("processingBitrate").doubleValue();
    }
}

void OTNWrapperBase::handleMessage(cMessage *msg)
{
    if (msg->getArrivalGate() == serverIn) {
        OTNDencapsulateAndSend(msg);
    } else if (msg == processingTimer) {
        endProcessingPacket();
        if (canStartProcessingPacket()) {
            startProcessingPacket();
            scheduleProcessingTimer();
        }
    }
}

void OTNWrapperBase::scheduleProcessingTimer()
{
    clocktime_t processingTime = par("processingTime");
    if (bitrateOverride > 0)
        processingTime += s(packetSize / bps(bitrateOverride)).get();
    else if (std::isfinite(serviceBitrate) && packetSize > b(0))
        processingTime += ((packetSize.get() + overheadBytes * 8) * lengthScale) / serviceBitrate;
    scheduleClockEventAfter(processingTime, processingTimer);
}

void OTNWrapperBase::startProcessingPacket()
{
    if (!OTNEncapsulate()) {
        packetSize = b(0);
        return;
    }
    processedTotalLength += packet->getDataLength();
    emit(packetPushedSignal, packet);
    packetSize = packet->getDataLength();
    pushOrSendPacket(packet, outputGate, consumer);
    numProcessedPackets++;
    packet = nullptr;
}

void OTNWrapperBase::endProcessingPacket()
{
    if (packet) {
        PacketServer::endProcessingPacket();
        packet = nullptr;
    }
}

bool OTNWrapperBase::checkTrailTrace(const char *layer, const std::string &sapi, const std::string &dapi) const
{
    if (sapi == expSAPI_ && dapi == expDAPI_)
        return true;
    EV_WARN << layer << " trail trace mismatch (got SAPI=" << sapi << ", DAPI=" << dapi << ", expected SAPI="
            << expSAPI_ << ", DAPI=" << expDAPI_ << "), dropping frame" << EV_ENDL;
    return false;
}

void OTNWrapperBase::setSAPIs(const std::string &txSAPI, const std::string &txDAPI,
                              const std::string &expSAPI, const std::string &expDAPI)
{
    Enter_Method("setSAPIs");
    txSAPI_ = txSAPI;
    txDAPI_ = txDAPI;
    expSAPI_ = expSAPI;
    expDAPI_ = expDAPI;
}
