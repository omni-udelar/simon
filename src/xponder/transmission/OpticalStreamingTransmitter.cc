//
// OMNeT Optical Network Simulator
//

#include "OpticalStreamingTransmitter.h"

#include "common.h"
#include "inet/common/PacketEventTag.h"
#include "inet/common/Simsignals.h"
#include "inet/common/TimeTag.h"
#include "inet/common/packet/Packet.h"
#include "messages/OpticalSignal_m.h"

#ifdef GNPY_INTEGRATION
#include "common/elementAccess.h"
#include "gnpy/GnpyModule.h"
#endif

Define_Module(OpticalStreamingTransmitter);
using namespace inet;

void OpticalStreamingTransmitter::initialize(int stage)
{
    StreamingTransmitterBase::initialize(stage);

    if (stage == INITSTAGE_LOCAL) {
        dataratePar = &par("datarate");
        txPower = &par("txPower");
        txCentralFrequency = &par("txCentralFrequency");

        baudRate = &par("baudrate");
        rollOff = &par("rollOff");
        modulationFormat = &par("modulationFormat");

        transmittedPowerSignal = registerSignal("transmittedPower");
        defaultTxPowerDbm_ = txPower->doubleValue();

#ifdef GNPY_INTEGRATION
        // Resolve GnpyModule pointer for packet-time queries.
        // tx lives inside transceiver[i] → OpticalTransponder; the GNPy UID is
        // per line port, so it combines the grandparent's (node) name with this
        // transceiver's index i — matching makeTransceiverUid() on the QoT side.
        cModule* gnpyMod = findModuleByPath(par("gnpyModule").stdstringValue().c_str());
        if (gnpyMod) {
            gnpyModule_ = dynamic_cast<GnpyModule*>(gnpyMod);
            if (gnpyModule_)
                elementUid_ = makeTransceiverUid(getParentModule()->getParentModule()->getFullName(),
                                                 getParentModule()->getIndex());
        }
#endif
    }
}

void OpticalStreamingTransmitter::handleMessageWhenUp(cMessage *message)
{
    if (message == txEndTimer) {
        endTx();
    } else {
        auto pkt = check_and_cast<Packet *>(message);
        startTx(pkt);
    }
    // updateDisplayString();
}

void OpticalStreamingTransmitter::handleStartOperation(LifecycleOperation *operation)
{
    StreamingTransmitterBase::handleStartOperation(operation);
    // Only a provisioned port lights its laser
    if (provisioned_ && outputGate->isPathOK())
        sendLaserStatus(true);
}

void OpticalStreamingTransmitter::sendLaserStatus(bool on)
{
    LaserStatus *status = new LaserStatus();
    status->setIsOn(on);
    if (on)
        status->setDemandId(demandId_);
    status->setCentralFrequency(txCentralFrequency->doubleValue()); // THz
    status->setBandwidth(computeBandwidthGHz());                    // GHz
    status->setPower(txPower->doubleValue());                       // dBm, launch power
    send(status, outputGate);
    laserOn_ = on;
}

void OpticalStreamingTransmitter::setLaserOn(bool on)
{
    Enter_Method("setLaserOn");
    provisioned_ = on;
    if (on && !laserOn_ && isUp() && outputGate->isPathOK())
        sendLaserStatus(true);
    else if (!on && laserOn_) {
        if (isTransmitting())
            abortTx();
        sendLaserStatus(false);
    }
}

void OpticalStreamingTransmitter::deprovision()
{
    Enter_Method("deprovision");
    setLaserOn(false);
    demandId_ = -1;
    setTxPower(defaultTxPowerDbm_);
}

void OpticalStreamingTransmitter::setTxPower(double power)
{
    Enter_Method("setTxPower");
    if (power == txPower->doubleValue())
        return;
    txPower->setDoubleValue(power);
#ifdef GNPY_INTEGRATION
    // The launch power is a physical change of the channel: the QoT model re-evaluates
    if (gnpyModule_)
        gnpyModule_->updateTransceiverTxPower(elementUid_, power);
#endif
    // Downstream elements keep the laser by frequency: an announcement replaces it
    if (laserOn_)
        sendLaserStatus(true);
}

void OpticalStreamingTransmitter::setTxCentralFrequency(double frequency)
{
    // Called cross-module from the control plane; switch to this module's
    // context so that any send() below is correctly attributed.
    Enter_Method("setTxCentralFrequency");

    double oldFrequency = txCentralFrequency->doubleValue();
    if (laserOn_ && oldFrequency != frequency) {
        // Downstream elements (e.g. the fiber's LaserStatusMaintainer) hold the laser by its
        // frequency: revoke the old one and announce the new one
        sendLaserStatus(false);
        txCentralFrequency->setDoubleValue(frequency);
        sendLaserStatus(true);
    }
    else
        txCentralFrequency->setDoubleValue(frequency);
}

void OpticalStreamingTransmitter::handleStopOperation(LifecycleOperation *operation)
{
    if (isTransmitting())
        abortTx();
    sendLaserStatus(false);
}

void OpticalStreamingTransmitter::handleCrashOperation(LifecycleOperation *operation)
{
    if (isTransmitting())
        abortTx();
    sendLaserStatus(false);
}

Signal *OpticalStreamingTransmitter::encodePacket(Packet *packet)
{
    txDurationClockTime = calculateClockTimeDuration(packet);
    // TODO: this is just a weak approximation which ignores the past and future drift and drift rate changes of the clock
    simtime_t packetTransmissionTime = CLOCKTIME_AS_SIMTIME(txDurationClockTime);
    simtime_t bitTransmissionTime = packet->getBitLength() != 0 ? CLOCKTIME_AS_SIMTIME(txDurationClockTime / packet->getBitLength()) : 0;
    auto packetEvent = new PacketTransmittedEvent();
    packetEvent->setDatarate(packet->getTotalLength() / s(txDurationClockTime.dbl()));
    insertPacketEvent(this, packet, PEK_TRANSMITTED, bitTransmissionTime, 0, packetEvent);
    increaseTimeTag<TransmissionTimeTag>(packet, bitTransmissionTime, packetTransmissionTime);
    if (auto channel = dynamic_cast<cDatarateChannel *>(outputGate->findTransmissionChannel())) {
        insertPacketEvent(this, packet, PEK_PROPAGATED, 0, channel->getDelay());
        increaseTimeTag<PropagationTimeTag>(packet, channel->getDelay(), channel->getDelay());
    }

    OpticalSignal *opticalSignal = new OpticalSignal();
    opticalSignal->encapsulate(packet);
    opticalSignal->setCentralFrequency(txCentralFrequency->doubleValue()); // THz
    opticalSignal->setBandwidth(computeBandwidthGHz());                // GHz
    opticalSignal->setDuration(calculateDuration(txDurationClockTime));
    // Stamp the line format so the receiver can detect a modulation/baud mismatch
    opticalSignal->setModulationOrder(static_cast<int>(getModulationOrder(modulationFormat->stdstringValue())));
    opticalSignal->setBaudRate(baudRate->doubleValue());

    // Stamp demand ID for per-demand GNPy lookup at downstream elements
    opticalSignal->setDemandId(demandId_);

    // Use GNPy pre-computed power+GSNR if available, otherwise NED txPower
#ifdef GNPY_INTEGRATION
    if (gnpyModule_ && demandId_ >= 0) {
        auto result = gnpyModule_->queryTxResult(demandId_, elementUid_);
        if (result.valid) {
            opticalSignal->setPower(result.power_dBm);
            opticalSignal->setGsnr_db(result.gsnr_dB);
            opticalSignal->setQotValid(true);
            EV_INFO << "OpticalStreamingTransmitter [GNPy]: demand=" << demandId_
                    << " power=" << result.power_dBm << " dBm"
                    << " GSNR=" << result.gsnr_dB << " dB" << endl;
        } else {
            opticalSignal->setPower(txPower->doubleValue());
        }
    } else
#endif
    {
        opticalSignal->setPower(txPower->doubleValue());
    }

    emit(transmittedPowerSignal, opticalSignal->getPower());

    return opticalSignal;
}

bps OpticalStreamingTransmitter::computeDerivedDatarate() const
{
    if (configuredDatarate_ > 0)
        return bps(configuredDatarate_);
    double baud = baudRate->doubleValue();
    if (baud <= 0)
        throw cRuntimeError("OpticalStreamingTransmitter: baudrate must be positive, got %.0f bps", baud);
    double order = getModulationOrder(modulationFormat->stdstringValue());
    if (order <= 0)
        throw cRuntimeError("OpticalStreamingTransmitter: unknown modulationFormat '%s'",
                            modulationFormat->stringValue());
    return bps(baud * order);
}

double OpticalStreamingTransmitter::computeBandwidthGHz() const
{
    double baud = baudRate->doubleValue();
    if (baud <= 0)
        throw cRuntimeError("OpticalStreamingTransmitter: baudrate must be positive, got %.0f bps", baud);
    return baud * (1.0 + rollOff->doubleValue()) / 1e9;
}

void OpticalStreamingTransmitter::startTx(Packet *packet)
{
    // A dark laser sends nothing: the frame is lost at the line port
    if (!laserOn_) {
        EV_WARN << "Laser off (line port not provisioned): dropping " << packet->getName() << EV_ENDL;
        auto gate = inputGate->getPathStartGate();
        PacketDropDetails details;
        details.setReason(INTERFACE_DOWN);
        emit(packetDroppedSignal, packet, &details);
        if (producer != nullptr) {
            producer->handlePushPacketProcessed(packet, gate, false);
            delete packet;
            producer->handleCanPushPacketChanged(gate);
        }
        else
            delete packet;
        return;
    }
    // 1. check current state
    ASSERT(!isTransmitting());
    // 2. store transmission progress
    txDatarate = computeDerivedDatarate();
    dataratePar->setDoubleValue(txDatarate.get());
    txStartTime = simTime();
    txStartClockTime = getClockTime();
    // 3. create signal
    auto signal = encodePacket(packet);
    txSignal = signal->dup();
    // 5. send signal start and notify subscribers
    EV_INFO << "Starting transmission" << EV_FIELD(packet) << EV_FIELD(txDatarate) << EV_ENDL;
    emit(transmissionStartedSignal, signal);
    sendSignalStart(signal, txSignal->getId());
    // 6. schedule transmission end
    scheduleTxEndTimer(txSignal);
}

void OpticalStreamingTransmitter::prepareSignal(Signal *signal)
{
}

void OpticalStreamingTransmitter::endTx()
{
    // 1. check current state
    ASSERT(isTransmitting());
    // 2. send signal end to receiver and notify subscribers
    auto packet = check_and_cast<Packet *>(txSignal->getEncapsulatedPacket());
    EV_INFO << "Ending transmission" << EV_FIELD(packet) << EV_FIELD(txDatarate) << EV_ENDL;
    handlePacketProcessed(packet);
    emit(transmissionEndedSignal, txSignal);
    sendSignalEnd(txSignal, txSignal->getId());
    // 3. clear internal state
    txSignal = nullptr;
    txStartTime = -1;
    txStartClockTime = -1;
    // 4. notify producer
    auto gate = inputGate->getPathStartGate();
    if (producer != nullptr) {
        producer->handlePushPacketProcessed(packet, gate, true);
        producer->handleCanPushPacketChanged(gate);
    }
}

void OpticalStreamingTransmitter::abortTx()
{
    // 1. check current state
    ASSERT(isTransmitting());
    // 2. create new truncated signal
    auto packet = check_and_cast<Packet *>(txSignal->decapsulate());
    // TODO we can't just simply cut the packet proportionally with time because it's not always the case (modulation, scrambling, etc.)
    simtime_t timePosition = simTime() - txStartTime;
    b dataPosition = b(std::floor(txDatarate.get() * timePosition.dbl()));
    packet->eraseAtBack(packet->getTotalLength() - dataPosition);
    packet->setBitError(true);
    auto signal = encodePacket(packet);
    signal->setDuration(timePosition);
    // 3. send signal end to receiver and notify subscribers
    EV_INFO << "Aborting transmission" << EV_FIELD(packet) << EV_FIELD(txDatarate) << EV_ENDL;
    handlePacketProcessed(packet);
    emit(transmissionEndedSignal, signal);
    sendSignalEnd(signal, txSignal->getId());
    // 4. delete old signal
    delete txSignal;
    txSignal = nullptr;
    // 5. clear internal state
    txStartTime = -1;
    txStartClockTime = -1;
    // 6. notify producer
    auto gate = inputGate->getPathStartGate();
    if (producer != nullptr) {
        producer->handlePushPacketProcessed(packet, gate, true);
        producer->handleCanPushPacketChanged(gate);
    }
}

void OpticalStreamingTransmitter::pushPacket(Packet *packet, const cGate *gate)
{
    Enter_Method("pushPacket");
    take(packet);
    handleMessageWhenUp(packet);
}
