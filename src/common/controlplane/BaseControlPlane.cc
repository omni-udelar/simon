//
// OMNeT Optical Network Simulator
//

#include "BaseControlPlane.h"

#include "messages/ControlPlaneMessage_m.h"

Define_Module(BaseControlPlane);

BaseControlPlane::~BaseControlPlane()
{
    if (configXml) {
        drop(configXml);
        delete configXml;
        configXml = nullptr;
    }
}

void BaseControlPlane::initialize(int stage)
{
    if (stage == INITSTAGE_LOCAL) {
        inputGate = gate("in");
        outputGate = gate("out");
        pendingMessageId = 0;
        configXml = nullptr;
        provider.reference(inputGate, false);
        processingTimer = new ClockEvent("ProcessingTimer");
    }
}

void BaseControlPlane::initialize()
{

}

void BaseControlPlane::endProcessingPacket()
{
    EV_INFO << "Processing packet ended" << EV_FIELD(packet) << EV_ENDL;
    handleConfigMessage(packet);
    configError_.clear();
    configureModule();
    sendAck();

    // simtime_t packetProcessingTime = simTime() - processingTimer->getSendingTime();
    // simtime_t bitProcessingTime = packetProcessingTime / packet->getBitLength();
    // insertPacketEvent(this, packet, PEK_PROCESSED, bitProcessingTime);
    // increaseTimeTag<ProcessingTimeTag>(packet, bitProcessingTime, packetProcessingTime);
    // processedTotalLength += packet->getDataLength();
    // emit(packetPushedSignal, packet);
    numProcessedPackets++;
    packet = nullptr;
}

bool BaseControlPlane::canStartProcessingPacket()
{
    return provider->canPullSomePacket(inputGate->getPathStartGate());
}

void BaseControlPlane::handleConfigMessage(cMessage *configMsg)
{
    auto cfgMsg = check_and_cast<ControlPlaneMessage *>(configMsg);
    const cXMLElement *config = cfgMsg->getXmlConfig();
    // Store the message ID for the response
    pendingMessageId = cfgMsg->getId();
    // Delete the old configuration XML
    if (configXml) {
        drop(configXml);
        delete configXml;
    }
    configXml = const_cast<cXMLElement *>(config);
    take(configXml);

    EV << "Processing configuration message with XML config (ID: " << pendingMessageId << ")" << endl;

    delete configMsg;
}

void BaseControlPlane::configureModule()
{
    // Configure the module based on the received configuration
}

void BaseControlPlane::refuse(const std::string &reason)
{
    EV_WARN << "Configuration " << pendingMessageId << " refused: " << reason << endl;
    if (configError_.empty())
        configError_ = reason;
}

void BaseControlPlane::sendAck()
{
    auto responseMsg = new ControlPlaneMessage(configError_.empty() ? "configAck" : "configNack");
    responseMsg->setIsAck(true);
    responseMsg->setError(configError_.c_str());
    responseMsg->setId(pendingMessageId); // Respond with the original message ID
    send(responseMsg, "out");
}

void BaseControlPlane::finish()
{
    // Memory cleanup is handled by the destructor
}
