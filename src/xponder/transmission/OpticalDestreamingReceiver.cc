//
// OMNeT Optical Network Simulator
//

#include "OpticalDestreamingReceiver.h"
#include "southbound/AlarmTypes.h"

#include <cmath>

#include "common.h"
#include "messages/OpticalSignal_m.h"
#include "rsa/Modulation.h"
#include "rsa/OperationalMode.h"

#ifdef GNPY_INTEGRATION
#include "common/elementAccess.h"
#include "gnpy/GnpyModule.h"
#endif

Define_Module(OpticalDestreamingReceiver);
using namespace inet;

// Absorbs floating-point rounding when a signal exactly fills the receiver window
static const double FREQUENCY_EPSILON_THZ = 1e-9;

void OpticalDestreamingReceiver::initialize(int stage)
{
    StreamingReceiverBase::initialize(stage);

    if (stage == INITSTAGE_LOCAL) {
        setTxUpdateSupport(true);
        inputGate->setDeliverImmediately(true);

        modulationFormat = &par("modulationFormat");
        rxSensitivity = &par("rxSensitivity");
        rxCentralFrequency = &par("rxCentralFrequency");
        baudRate = &par("baudrate");
        rollOff = &par("rollOff");
        maxInputPower = &par("maxInputPower");
        preFecBerLimit = &par("preFecBerLimit");
        preFecBerTcaHigh = &par("preFecBerTcaHigh");
        preFecBerTcaLow = &par("preFecBerTcaLow");
        lossOfLightAlarm_ = par("lossOfLightAlarm");
        frequencyTolerance_ = par("frequencyTolerance").doubleValue() * 1e-3;  // GHz -> THz

#ifdef GNPY_INTEGRATION
        // Resolve GnpyModule pointer for packet-time queries.
        // rx lives inside transceiver[i] → OpticalTransponder; the UID is per
        // line port (transponder name + transceiver index), same as the transmitter.
        cModule* gnpyMod = findModuleByPath(par("gnpyModule").stdstringValue().c_str());
        if (gnpyMod) {
            gnpyModule_ = dynamic_cast<GnpyModule*>(gnpyMod);
            if (gnpyModule_)
                elementUid_ = makeTransceiverUid(getParentModule()->getParentModule()->getFullName(),
                                                 getParentModule()->getIndex());
        }
#endif
    }

    receivedPowerSignal  = registerSignal("receivedPower");
    receivedGsnrSignal   = registerSignal("receivedGsnr");
    receivedOsnrSignal   = registerSignal("receivedOsnr");
    osnrMarginSignal     = registerSignal("osnrMargin");
    rxRejectedSignal     = registerSignal("rxRejected");
    fecFailureSignal     = registerSignal("fecFailure");
    deliveredBitrateSignal = registerSignal("deliveredBitrate");
    opticalAlarmSignal   = registerSignal(OPTICAL_ALARM_SIGNAL_NAME);
    opticalStateSignal   = registerSignal(OPTICAL_STATE_SIGNAL_NAME);
    opticalTcaSignal     = registerSignal(OPTICAL_TCA_SIGNAL_NAME);
    preFecBerSignal      = registerSignal("preFecBer");
}

void OpticalDestreamingReceiver::setRxCentralFrequency(double frequency)
{
    // Called by the control plane when the line port is (re)provisioned
    Enter_Method_Silent("setRxCentralFrequency");
    rxCentralFrequency->setDoubleValue(frequency);

    // New service on the port: a pending loss of light or failure belonged to the old one
    if (lossOfLightRaised_)
        emitLossOfLight(false);
    updateInterfaceState(true);
    updateBerTca(0);
    lightArmed_ = false;
    updateLossOfLight();
}

void OpticalDestreamingReceiver::deprovision()
{
    Enter_Method_Silent("deprovision");
    // Deleting the interface clears the alarms raised on it
    if (lossOfLightRaised_)
        emitLossOfLight(false);
    updateBerTca(0);
    lightArmed_ = false;
}

bool OpticalDestreamingReceiver::hasLightInWindow() const
{
    for (const LaserStatus *status : inputLaserStatus_.getStatusVector())
        if (isInRxWindow(status->getCentralFrequency(), status->getBandwidth() * 1e-3))
            return true;
    return false;
}

void OpticalDestreamingReceiver::updateLossOfLight()
{
    // Simplification: the line port of a sliceable transponder has one laser and one receiver,
    // on the channel provisioned last. Setting up or releasing a service moves the laser off the
    // port's other lightpaths, whose far ends go dark although nothing failed.
    if (!lossOfLightAlarm_)
        return;
    if (hasLightInWindow()) {
        if (lossOfLightRaised_)
            emitLossOfLight(false);
        lightArmed_ = true;
    }
    else if (lightArmed_ && !lossOfLightRaised_) {
        emitLossOfLight(true);
    }
}

void OpticalDestreamingReceiver::emitLossOfLight(bool raise)
{
    // rx lives inside transceiver[i]; transceiver i is fed by the node port lineIn[i]
    cModule *transceiver = getParentModule();
    int index = transceiver->isVector() ? transceiver->getIndex() : 0;

    OpticalAlarmEvent event;
    event.cause = ProbableCause::PortLossOfLight;
    event.resourceType = ResourceType::Port;
    event.circuitPack = transceiver->getFullName();
    event.port = "lineIn[" + std::to_string(index) + "]";
    event.raise = raise;
    lossOfLightRaised_ = raise;

    EV_WARN << "OpticalDestreamingReceiver: " << event.str() << endl;
    emit(opticalAlarmSignal, &event);
}

void OpticalDestreamingReceiver::setModulationFormat(const std::string &format)
{
    modulationFormat->setStringValue(format.c_str());
}

std::string OpticalDestreamingReceiver::interfaceName() const
{
    // rx lives inside transceiver[i]; transceiver i is fed by the node port lineIn[i]
    cModule *transceiver = getParentModule();
    int index = transceiver->isVector() ? transceiver->getIndex() : 0;
    return otsiInterfaceName("lineIn[" + std::to_string(index) + "]");
}

void OpticalDestreamingReceiver::setPreFecBerTca(double high, double low)
{
    Enter_Method_Silent("setPreFecBerTca");
    preFecBerTcaHigh->setDoubleValue(high);
    preFecBerTcaLow->setDoubleValue(low);
}

// On the crossing measurement, not per 15-min PM bin
void OpticalDestreamingReceiver::updateBerTca(double ber)
{
    double high = preFecBerTcaHigh->doubleValue(), low = preFecBerTcaLow->doubleValue();
    bool raise = !berTcaRaised_ && high > 0 && ber > high;
    bool clear = berTcaRaised_ && (high <= 0 || ber < low);
    if (!raise && !clear)
        return;
    berTcaRaised_ = raise;

    OpticalTcaEvent event;
    event.interfaceName = interfaceName();
    event.raised = raise;
    event.value = ber;
    event.threshold = raise ? high : low;
    EV_WARN << "OpticalDestreamingReceiver: " << event.str() << endl;
    emit(opticalTcaSignal, &event);
}

// No hold-off and no DEG counter: the state follows the measurement
void OpticalDestreamingReceiver::updateInterfaceState(bool inService)
{
    if (inService == interfaceInService_)
        return;
    interfaceInService_ = inService;

    OpticalStateEvent event;
    event.interfaceName = interfaceName();
    event.state = inService ? OperationalState::InService : OperationalState::OutOfService;

    EV_WARN << "OpticalDestreamingReceiver: " << event.str() << endl;
    emit(opticalStateSignal, &event);
}

double OpticalDestreamingReceiver::computeBandwidthGHz() const
{
    double baud = baudRate->doubleValue();
    if (baud <= 0)
        throw cRuntimeError("OpticalDestreamingReceiver: baudrate must be positive, got %.0f bps", baud);
    return baud * (1.0 + rollOff->doubleValue()) / 1e9;
}

bool OpticalDestreamingReceiver::isInRxWindow(double centerTHz, double bandwidthTHz) const
{
    double rxCenterTHz = rxCentralFrequency->doubleValue();
    double rxHalfBwTHz = computeBandwidthGHz() * 1e-3 / 2 + frequencyTolerance_ + FREQUENCY_EPSILON_THZ;
    return centerTHz - bandwidthTHz / 2 >= rxCenterTHz - rxHalfBwTHz
        && centerTHz + bandwidthTHz / 2 <= rxCenterTHz + rxHalfBwTHz;
}

bool OpticalDestreamingReceiver::applyGnpyMetrics(OpticalSignal *signal)
{
    // Override signal power and QoT with GNPy destination transceiver metrics
#ifdef GNPY_INTEGRATION
    if (!gnpyModule_)
        return true;
    int demandId = signal->getDemandId();
    if (demandId < 0)
        return true;
    auto result = gnpyModule_->queryTxResult(demandId, elementUid_);
    if (result.valid) {
        signal->setPower(result.power_dBm);
        signal->setGsnr_db(result.gsnr_dB);
        signal->setOsnr_db(result.osnr_dB);
        signal->setAse_power(result.ase_dBm);
        signal->setNli_power(result.nli_dBm);
        signal->setDispersion(result.cd_ps_nm);
        signal->setPmd_ps(result.pmd_ps);
        signal->setQotValid(true);
        signal->setModeQotValid(result.modeQotValid);
        if (result.modeQotValid) {
            signal->setOsnr01nm_db(result.modeQoT.osnr01nmDb);
            signal->setRequiredOsnr_db(result.modeQoT.requiredOsnrDb);
            signal->setCdPenalty_db(result.modeQoT.cdPenaltyDb);
            signal->setPmdPenalty_db(result.modeQoT.pmdPenaltyDb);
        }
        EV_INFO << "OpticalDestreamingReceiver [GNPy]: demand=" << demandId
                << " power=" << result.power_dBm << " dBm"
                << " GSNR=" << result.gsnr_dB << " dB"
                << " OSNR=" << result.osnr_dB << " dB"
                << " CD=" << result.cd_ps_nm << " ps/nm"
                << " PMD=" << result.pmd_ps << " ps" << endl;
        return true;
    }
    EV_WARN << "OpticalDestreamingReceiver [GNPy fallback]: demand=" << demandId
            << " no metrics for '" << elementUid_ << "'" << endl;
    return false;
#else
    return true;
#endif
}

OpticalDestreamingReceiver::RejectReason OpticalDestreamingReceiver::checkAcceptance(const OpticalSignal *signal) const
{
    // The coherent LO selects the channel first: anything outside the window is not ours
    if (!isInRxWindow(signal->getCentralFrequency(), signal->getBandwidth() * 1e-3)) {
        EV_INFO << "OpticalDestreamingReceiver: frequency or bandwidth mismatch" << endl;
        EV << "  Signal: center=" << signal->getCentralFrequency() << " THz, bandwidth=" << signal->getBandwidth() << " GHz" << endl;
        EV << "  Receiver: center=" << rxCentralFrequency->doubleValue() << " THz, bandwidth=" << computeBandwidthGHz()
           << " GHz, tolerance=" << frequencyTolerance_ * 1e3 << " GHz" << endl;
        return RX_FREQUENCY;
    }

    double power = signal->getPower();
    if (power > maxInputPower->doubleValue()) {
        EV_WARN << "OpticalDestreamingReceiver: power " << power << " dBm above overload "
                << maxInputPower->doubleValue() << " dBm" << endl;
        return RX_OVERLOAD;
    }
    if (power < rxSensitivity->doubleValue()) {
        EV_INFO << "OpticalDestreamingReceiver: power " << power << " dBm below sensitivity "
                << rxSensitivity->doubleValue() << " dBm" << endl;
        return RX_POWER_LOW;
    }

    // Line format: only checked when the transmitter stamped it
    double rxOrder = getModulationOrder(modulationFormat->stdstringValue());
    if (signal->getModulationOrder() > 0 && signal->getModulationOrder() != rxOrder) {
        EV_WARN << "OpticalDestreamingReceiver: modulation order " << signal->getModulationOrder()
                << " bit/symbol, receiver expects " << rxOrder << " (" << modulationFormat->stringValue() << ")" << endl;
        return RX_MODULATION;
    }
    double rxBaud = baudRate->doubleValue();
    if (signal->getBaudRate() > 0 && std::fabs(signal->getBaudRate() - rxBaud) > 1e-6 * rxBaud) {
        EV_WARN << "OpticalDestreamingReceiver: baud rate " << signal->getBaudRate() / 1e9
                << " GBd, receiver expects " << rxBaud / 1e9 << " GBd" << endl;
        return RX_MODULATION;
    }

    if (!signal->getModeQotValid())
        return RX_OK;

    // GNPy's penalty is infinite beyond the operational mode's CD or PMD spec
    if (std::isinf(signal->getCdPenalty_db())) {
        EV_WARN << "OpticalDestreamingReceiver: CD " << signal->getDispersion() << " ps/nm beyond the operational mode's spec" << endl;
        return RX_CD;
    }
    if (std::isinf(signal->getPmdPenalty_db())) {
        EV_WARN << "OpticalDestreamingReceiver: PMD " << signal->getPmd_ps() << " ps beyond the operational mode's spec" << endl;
        return RX_PMD;
    }
    return RX_OK;
}

double OpticalDestreamingReceiver::monitorQoT(const OpticalSignal *signal)
{
    if (!signal->getModeQotValid())
        return NAN;
    double margin = signal->getOsnr01nm_db() - signal->getRequiredOsnr_db();
    emit(receivedOsnrSignal, signal->getOsnr01nm_db());
    emit(osnrMarginSignal, margin);
    if (preFecBerLimit->doubleValue() > 0) {
        double ber = preFecBerAtMargin(modulationFormat->stdstringValue(), preFecBerLimit->doubleValue(), margin);
        emit(preFecBerSignal, ber);
        updateBerTca(ber);
    }
    return margin;
}

bool OpticalDestreamingReceiver::isUncorrectable(const OpticalSignal *signal)
{
    double margin = monitorQoT(signal);
    if (std::isnan(margin) || margin >= 0)
        return false;
    EV_WARN << "OpticalDestreamingReceiver: OSNR " << signal->getOsnr01nm_db() << " dB below the required "
            << signal->getRequiredOsnr_db() << " dB (0.1 nm) — frame uncorrectable" << endl;
    emit(fecFailureSignal, 1L);
    return true;
}

void OpticalDestreamingReceiver::handleMessageWhenUp(cMessage *message)
{
    if (message->getArrivalGate() == inputGate) {
        // A laser only counts as received light when it falls inside the receiver window
        if (auto laserStatus = dynamic_cast<LaserStatus *>(message)) {
            // The OSC is terminated by the line elements and never reaches a
            // transponder; ignore it anyway, it is not part of the payload.
            if (laserStatus->isOsc()) {
                delete laserStatus;
                return;
            }
            inputLaserStatus_.updateLaserStatus(laserStatus);
            bool inWindow = isInRxWindow(laserStatus->getCentralFrequency(), laserStatus->getBandwidth() * 1e-3);
            EV_INFO << "OpticalDestreamingReceiver::handleMessageWhenUp received laser status "
                    << (laserStatus->isOn() ? "ON" : "OFF") << " for frequency " << laserStatus->getCentralFrequency()
                    << (inWindow ? "" : " (outside receiver window, ignored)") << endl;
            if (inWindow) {
                isReceivingSignal = laserStatus->isOn();
                // Loss of signal (e.g. upstream fiber cut or node down): the frame
                // being received will never end, so abort the reception.
                if (!isReceivingSignal && rxSignal != nullptr) {
                    EV_WARN << "OpticalDestreamingReceiver: loss of signal, aborting reception of transmission "
                            << rxTransmissionId_ << endl;
                    emit(rxRejectedSignal, (long)RX_LOS);
                    delete rxSignal;
                    rxSignal = nullptr;
                    rxTransmissionId_ = -1;
                }
            }
            updateLossOfLight();
            // The line carries frames whether or not clients send: a new QoT for our channel
            // (lit, retuned, or re-announced after a line change) is measured right away
            if (inWindow && laserStatus->isOn() && laserStatus->getDemandId() >= 0) {
                applyGnpyMetrics(laserStatus);
                RejectReason reason = checkAcceptance(laserStatus);
                double margin = monitorQoT(laserStatus);
                if (reason == RX_OK || isQoTFailure(reason))
                    updateInterfaceState(reason == RX_OK && !(margin < 0));
            }
            delete laserStatus;
            return;
        }

        auto opticalSignal = check_and_cast<OpticalSignal *>(message);
        bool hasGnpyMetrics = applyGnpyMetrics(opticalSignal);
        // INET transmitters and the forwarding elements (mux, demux, switch matrix,
        // amplifier) stamp every start with a transmission id. A start from any other
        // sender that omits it is identified by its own message id as a fallback.
        long transmissionId = opticalSignal->getTransmissionId();
        if (!opticalSignal->isUpdate() && transmissionId < 0)
            transmissionId = opticalSignal->getId();

        if (!opticalSignal->isUpdate()) {
            // Signal start: the accept/reject decision for the whole frame is taken here
            RejectReason reason = checkAcceptance(opticalSignal);
            if (isQoTFailure(reason))
                updateInterfaceState(false);
            if (reason == RX_OK && rxSignal != nullptr) {
                EV_WARN << "OpticalDestreamingReceiver: signal start while another reception is in progress" << endl;
                reason = RX_BUSY;
            }

            if (reason != RX_FREQUENCY) {
                emit(receivedPowerSignal, opticalSignal->getPower());
                EV_INFO << "OpticalDestreamingReceiver::handleMessageWhenUp received signal with power "
                        << opticalSignal->getPower() << " dBm" << endl;
                if (opticalSignal->getQotValid() && reason != RX_POWER_LOW && reason != RX_OVERLOAD)
                    emit(receivedGsnrSignal, opticalSignal->getGsnr_db());
            }

            if (reason != RX_OK) {
                emit(rxRejectedSignal, (long)reason);
                rejectedTransmissions_.insert(transmissionId);
                delete opticalSignal;
            } else {
                rxTransmissionId_ = transmissionId;
                rxQotFromGnpy_ = opticalSignal->getQotValid();
                receivePacketStart(opticalSignal, inputGate, rxDatarate);
            }
        }
        else if (rejectedTransmissions_.erase(transmissionId)) {
            // End or update of a frame already rejected at its start
            delete opticalSignal;
        }
        else if (rxSignal == nullptr || transmissionId != rxTransmissionId_) {
            EV_WARN << "OpticalDestreamingReceiver: update for unknown transmission " << transmissionId << ", dropped" << endl;
            delete opticalSignal;
        }
        else if (opticalSignal->getRemainingDuration() == 0 && rxQotFromGnpy_ && !hasGnpyMetrics) {
            // The lightpath was torn down during the frame (all elements reconfigure at once, while
            // the frame's tail is still arriving): the frame is cut short, as on a loss of signal.
            // The laser-off status reports the interface state.
            EV_WARN << "OpticalDestreamingReceiver: lightpath torn down while receiving transmission "
                    << rxTransmissionId_ << ", frame lost" << endl;
            emit(rxRejectedSignal, (long)RX_LOS);
            delete opticalSignal;
            delete rxSignal;
            rxSignal = nullptr;
            rxTransmissionId_ = -1;
        }
        else if (opticalSignal->getRemainingDuration() == 0) {
            // Frame end: QoT may have changed mid-frame (reconfiguration, degradation).
            // The frame was already locked, so a failure now corrupts it instead of dropping it.
            RejectReason reason = checkAcceptance(opticalSignal);
            bool uncorrectable = isUncorrectable(opticalSignal);
            bool corrupted = reason != RX_OK || uncorrectable;
            if (reason == RX_OK || isQoTFailure(reason))
                updateInterfaceState(!corrupted);
            receivePacketEnd(opticalSignal, inputGate, rxDatarate, corrupted);
        }
        else {
            EV << "TODO: OpticalDestreamingReceiver::handleMessageWhenUp receive signal update" << endl;
            delete opticalSignal;
        }
    }
}

void OpticalDestreamingReceiver::sendToUpperLayer(Packet *packet)
{
    pushOrSendPacket(packet, outputGate, consumer);
}

void OpticalDestreamingReceiver::receivePacketStart(cPacket *cpacket, cGate *gate, bps datarate)
{
    ASSERT(rxSignal == nullptr);
    take(cpacket);
    auto signal = check_and_cast<Signal *>(cpacket);
    EV_INFO << "Receiving signal start from channel" << EV_FIELD(signal) << EV_ENDL;
    rxSignal = signal;
    emit(receptionStartedSignal, rxSignal);
}

void OpticalDestreamingReceiver::receivePacketEnd(cPacket *cpacket, cGate *gate, bps datarate, bool corrupted)
{
    take(cpacket);
    auto signal = check_and_cast<Signal *>(cpacket);
    EV_INFO << "Receiving signal end from channel" << EV_FIELD(signal) << EV_ENDL;
    delete rxSignal;
    rxSignal = signal;
    rxTransmissionId_ = -1;
    emit(receptionEndedSignal, rxSignal);
    auto packet = decodePacket(rxSignal);
    // An uncorrectable frame is still delivered with bitError set; upper layers discard it
    // (in INET the client Ethernet MAC passes it and IPv4 drops it)
    if (corrupted)
        packet->setBitError(true);
    handlePacketProcessed(packet);
    double duration = signal->getDuration().dbl();
    auto bitLength = packet->getBitLength();
    sendToUpperLayer(packet);
    if (duration > 0 && !corrupted)
        emit(deliveredBitrateSignal, bitLength / duration);
    delete rxSignal;
    rxSignal = nullptr;
}

void OpticalDestreamingReceiver::receivePacketProgress(cPacket *cpacket, cGate *gate, bps datarate, b position, simtime_t timePosition, b extraProcessableLength, simtime_t extraProcessableDuration)
{
    Enter_Method("receivePacketProgress");
}
