//
// OMNeT Optical Network Simulator
//

#include "ODUWrapper.h"

#include "messages/OTN_m.h"

#include "inet/common/packet/Packet.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

Define_Module(ODUWrapper);

bool ODUWrapper::OTNEncapsulate()
{
    packet = provider->pullPacket(inputGate->getPathStartGate());
    take(packet);
    emit(packetPulledSignal, packet);
    if (!provisioned) {
        EV_WARN << "ODUWrapper: ODU not provisioned, dropping frame" << EV_ENDL;
        PacketDropDetails details;
        details.setReason(OTHER_PACKET_DROP);
        emit(packetDroppedSignal, packet, &details);
        delete packet;
        packet = nullptr;
        return false;
    }
    packet->clearTags();
    auto oduoh = packet->addTag<ODUOHTag>();
    oduoh->setRate((int)config.spec.rate);
    oduoh->setRateParameter(config.spec.n);
    oduoh->setPayloadType(config.payloadType);
    oduoh->setTributaryPort(config.tributaryPort);
    oduoh->setTributarySlots(config.tributarySlots.c_str());
    oduoh->setTxSAPI(txSAPI_.c_str());
    oduoh->setTxDAPI(txDAPI_.c_str());
    return true;
}

void ODUWrapper::OTNDencapsulateAndSend(cMessage *msg)
{
    auto odu = check_and_cast<Packet *>(msg);
    auto oduoh = odu->removeTagIfPresent<ODUOHTag>();
    if (!oduoh || !provisioned) {
        EV_WARN << "ODUWrapper: " << (oduoh ? "ODU not provisioned" : "missing ODU overhead") << ", dropping frame" << EV_ENDL;
        delete odu;
        return;
    }
    // Payload mismatch (dPLM): the frame is not demapped
    if (oduoh->getPayloadType() != config.expPayloadType) {
        EV_WARN << "ODUWrapper: payload type mismatch (got 0x" << std::hex << oduoh->getPayloadType() << ", expected 0x"
                << config.expPayloadType << std::dec << "), dropping frame" << EV_ENDL;
        delete odu;
        return;
    }
    if (!checkTrailTrace("ODU", oduoh->getTxSAPI(), oduoh->getTxDAPI())) {
        delete odu;
        return;
    }
    send(odu, "clientOut");
}

void ODUWrapper::provision(const OduProvisioning &cfg)
{
    Enter_Method("provision");
    config = cfg;
    MappingCost cost = mappingCost(cfg.spec, cfg.mapping);
    serviceBitrate = cost.bitrate;
    overheadBytes = cost.overheadBytes;
    lengthScale = cost.lengthScale;
    provisioned = true;
    EV_INFO << "ODU provisioned: " << toString(cfg.spec) << ", " << toString(cfg.mapping) << " mapping at "
            << serviceBitrate / 1e9 << " Gbit/s, TPN " << cfg.tributaryPort << ", TS " << cfg.tributarySlots << EV_ENDL;
}

void ODUWrapper::deprovision()
{
    Enter_Method("deprovision");
    provisioned = false;
    config = OduProvisioning();
    setSAPIs("", "", "", "");
}
