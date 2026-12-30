//
// OMNeT Optical Network Simulator
//

#include "OTUTransceiverMapper.h"

Define_Module(OTUTransceiverMapper);

void OTUTransceiverMapper::initialize(int stage)
{
    PacketProcessorBase::initialize(stage);
    if (stage == INITSTAGE_LOCAL) {
        numOtuPorts = par("numOtuPorts");
        numTransceiverPorts = par("numTransceiverPorts");
        if (numOtuPorts != numTransceiverPorts)
            throw cRuntimeError("OTUTransceiverMapper: %d OTUs but %d transceivers", numOtuPorts, numTransceiverPorts);
        transmitters.resize(numTransceiverPorts);
        otus.resize(numOtuPorts);
        for (int i = 0; i < numTransceiverPorts; i++) {
            transmitters[i].reference(gate("trxOut", i), false);
            otus[i].reference(gate("otuIn", i), false);
        }
    }
}

int OTUTransceiverMapper::checkIndex(const cGate *gate, int size) const
{
    int index = gate->getIndex();
    if (index < 0 || index >= size)
        throw cRuntimeError("OTUTransceiverMapper: gate %s index out of range [0, %d)", gate->getFullName(), size);
    return index;
}

bool OTUTransceiverMapper::canPushSomePacket(const cGate *gate) const
{
    if (strcmp(gate->getBaseName(), "otuIn") != 0)
        return true;
    auto &transmitter = transmitters[checkIndex(gate, numTransceiverPorts)];
    return transmitter == nullptr || transmitter.canPushSomePacket();
}

void OTUTransceiverMapper::pushPacket(Packet *packet, const cGate *gate)
{
    Enter_Method("pushPacket");
    take(packet);
    routePacket(packet, gate);
}

void OTUTransceiverMapper::routePacket(Packet *packet, const cGate *arrivalGate)
{
    if (strcmp(arrivalGate->getBaseName(), "otuIn") == 0) {
        int i = checkIndex(arrivalGate, numTransceiverPorts);
        if (transmitters[i] != nullptr)
            pushOrSendPacket(packet, gate("trxOut", i), transmitters[i]);
        else
            send(packet, "trxOut", i);
    } else if (strcmp(arrivalGate->getBaseName(), "trxIn") == 0) {
        send(packet, "otuOut", checkIndex(arrivalGate, numOtuPorts));
    } else {
        throw cRuntimeError("OTUTransceiverMapper: unexpected arrival gate '%s'", arrivalGate->getFullName());
    }
}

IPassivePacketSink *OTUTransceiverMapper::getConsumer(const cGate *gate)
{
    return transmitters[checkIndex(gate, numTransceiverPorts)];
}

void OTUTransceiverMapper::handleCanPushPacketChanged(const cGate *gate)
{
    Enter_Method("handleCanPushPacketChanged");
    int i = checkIndex(gate, numOtuPorts);
    if (otus[i] != nullptr)
        otus[i].handleCanPushPacketChanged();
}

void OTUTransceiverMapper::pushPacketStart(Packet *packet, const cGate *gate, bps datarate)
{
    throw cRuntimeError("OTUTransceiverMapper: streaming push (pushPacketStart) is not supported");
}

void OTUTransceiverMapper::pushPacketEnd(Packet *packet, const cGate *gate)
{
    throw cRuntimeError("OTUTransceiverMapper: streaming push (pushPacketEnd) is not supported");
}

void OTUTransceiverMapper::pushPacketProgress(Packet *packet, const cGate *gate, bps datarate, b position, b extraProcessableLength)
{
    throw cRuntimeError("OTUTransceiverMapper: streaming push (pushPacketProgress) is not supported");
}
