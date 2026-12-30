//
// OMNeT Optical Network Simulator
//

#include "OTUWrapper.h"

#include "messages/OTN_m.h"

#include "inet/common/packet/Packet.h"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

Define_Module(OTUWrapper);

bool OTUWrapper::OTNEncapsulate()
{
    packet = provider->pullPacket(inputGate->getPathStartGate());
    take(packet);
    emit(packetPulledSignal, packet);
    auto otuoh = packet->addTagIfAbsent<OTUOHTag>();
    otuoh->setRate((int)otu.rate);
    otuoh->setRateParameter(otu.n);
    otuoh->setTxSAPI(txSAPI_.c_str());
    otuoh->setTxDAPI(txDAPI_.c_str());
    return true;
}

void OTUWrapper::OTNDencapsulateAndSend(cMessage *msg)
{
    auto frame = check_and_cast<Packet *>(msg);
    auto otuoh = frame->removeTagIfPresent<OTUOHTag>();
    if (!otuoh) {
        EV_WARN << "OTUWrapper: missing OTU overhead, dropping frame" << EV_ENDL;
        delete frame;
        return;
    }
    if (otuoh->getRate() != (int)otu.rate || otuoh->getRateParameter() != otu.n) {
        EV_WARN << "OTUWrapper: received an OTU of another rate, dropping frame" << EV_ENDL;
        delete frame;
        return;
    }
    if (!checkTrailTrace("OTU", otuoh->getTxSAPI(), otuoh->getTxDAPI())) {
        delete frame;
        return;
    }
    auto oduoh = frame->findTag<ODUOHTag>();
    auto it = oduoh ? tributaries.find(oduoh->getTributaryPort()) : tributaries.end();
    if (it == tributaries.end()) {
        EV_WARN << "OTUWrapper: no ODU provisioned on tributary port "
                << (oduoh ? oduoh->getTributaryPort() : -1) << ", dropping frame" << EV_ENDL;
        delete frame;
        return;
    }
    // The MSI of both ends must agree on the ODU and its tributary slots. A mismatch (dMSIM) only
    // loses the frame: no alarm or ODU-AIS is modeled.
    const Tributary &trib = it->second;
    if (oduoh->getRate() != (int)trib.spec.rate || oduoh->getRateParameter() != trib.spec.n ||
        trib.slots != oduoh->getTributarySlots()) {
        EV_WARN << "OTUWrapper: tributary port " << it->first << " announces " << oduoh->getTributarySlots()
                << ", expected " << toString(trib.spec) << " in " << trib.slots << ", dropping frame" << EV_ENDL;
        delete frame;
        return;
    }
    send(frame, "clientOut", trib.clientIndex);
}

void OTUWrapper::setOtu(const OtuSpec &spec)
{
    Enter_Method("setOtu");
    otu = spec;
}

void OTUWrapper::addTributary(int tributaryPort, int clientIndex, const OduSpec &spec, const std::string &slots)
{
    Enter_Method("addTributary");
    tributaries[tributaryPort] = {clientIndex, spec, slots};
}

void OTUWrapper::removeTributary(int tributaryPort)
{
    Enter_Method("removeTributary");
    tributaries.erase(tributaryPort);
}
