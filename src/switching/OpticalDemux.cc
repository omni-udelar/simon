//
// OMNeT Optical Network Simulator
//

#include "OpticalDemux.h"
#include "messages/OpticalSignal_m.h"

#include <algorithm>

Define_Module(OpticalDemux);

using namespace inet;

OpticalDemux::~OpticalDemux()
{
    inputLaserStatus.clear();
    delete[] filters;
    filters = nullptr;
}

void OpticalDemux::initialize(int stage)
{
    OperationalMixin::initialize(stage);
    // OperationalMixin runs every INET init stage; set up only once
    if (stage != INITSTAGE_LOCAL)
        return;

    numOutputs = par("numOutputs").intValue();

    // For receiving signal start and end
    setTxUpdateSupport(true);
    gate("in")->setDeliverImmediately(true);

    // Initialize filters for each output with 0.0 (Dont allow any signal through)
    inputLaserStatus = LaserStatusMaintainer();
    filters = new std::pair<double, double>[numOutputs];
    for (unsigned i = 0; i < numOutputs; ++i) {
        filters[i] = std::make_pair(0.0, 0.0);

        char signalName[32];
        sprintf(signalName, "ochannel%d-receivedPower", i);
        simsignal_t signal = registerSignal(signalName);

        char statisticName[32];
        sprintf(statisticName, "ochannel%d-receivedPower", i);
        cProperty *statisticTemplate =
            getProperties()->get("statisticTemplate", "channelReceivedPower");
        getEnvir()->addResultRecorders(this, signal, statisticName, statisticTemplate);
        channelReceivedPowerSignals.push_back(signal);
    }

    totalReceivedPowerSignal = registerSignal("totalReceivedPower");
    droppedWhenDownSignal = registerSignal("droppedWhenDown");
    opticalAlarmSignal = registerSignal(OPTICAL_ALARM_SIGNAL_NAME);
    opticalPmSignal = registerSignal(OPTICAL_PM_SIGNAL_NAME);
}

void OpticalDemux::handleMessageWhenUp(cMessage *msg)
{
    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        if (laserStatus->isOsc()) {
            // The OSC of the span ends here (OTS termination)
            handleOsc(laserStatus);
        }
        else {
            EV_DETAIL << "OpticalDemux: laser status " << (laserStatus->isOn() ? "ON" : "OFF")
                      << " f=" << laserStatus->getCentralFrequency() << " THz"
                      << " P=" << laserStatus->getPower() << " dBm" << endl;
            if (inputLaserStatus.updateLaserStatus(laserStatus)) {
                EV << "OpticalDemux::handleMessage Channel " << laserStatus->getCentralFrequency() << "Hz lost signal." << endl;
            }
            // Laser statuses are instantaneous: pass them through the filters
            // without touching the transmissions in progress
            forwardLaserStatusToFilters(laserStatus);
        }
        delete msg;
        return;
    }

    auto opticalSignal = check_and_cast<OpticalSignal *>(msg);
    emit(totalReceivedPowerSignal, opticalSignal->getPower());

    double signalCenter = opticalSignal->getCentralFrequency();          // THz
    double signalBwTHz = opticalSignal->getBandwidth() * 1e-3;            // GHz -> THz

    cGate *outGate = nullptr;
    for (unsigned i = 0; i < numOutputs; i++) {
        double filterCenter = filters[i].first;   // THz
        double filterBw = filters[i].second;       // THz
        if ((signalCenter - signalBwTHz / 2) >= (filterCenter - filterBw / 2) && (signalCenter + signalBwTHz / 2) <= (filterCenter + filterBw / 2)) {
            outGate = gate("out", i);
            emit(channelReceivedPowerSignals[i], opticalSignal->getPower());
            // Check whether the signal is the start or end of transmission
            if (!opticalSignal->isUpdate()) {
                auto dup = opticalSignal->dup();
                txid_t outId = dup->getId();
                activeTxIds_[i] = outId;  // Store output transmissionId
                send(dup, SendOptions().duration(opticalSignal->getDuration()).transmissionId(outId), outGate);
            } else {
                auto it = activeTxIds_.find(i);
                if (it != activeTxIds_.end()) {
                    send(opticalSignal->dup(), SendOptions().duration(opticalSignal->getDuration()).finishTx(it->second), outGate);
                    activeTxIds_.erase(it);
                }
            }
            // Deletes the original message
            delete msg;
            return;
        }
    }

    // No filter matched
    EV << "OpticalDemux::handleMessage No filter matched for signal with "
       << "center frequency " << signalCenter << " THz "
       << "and bandwidth " << opticalSignal->getBandwidth() << " GHz. "
       << "Signal dropped." << endl;
    delete msg;
}

void OpticalDemux::handleMessageWhenDown(cMessage *msg)
{
    // The node is down: nothing is filtered. Laser statuses are still tracked
    // so the filtered channels can be re-announced on startup, and the OSC
    // state is kept so the node agent can resynchronize its alarms.
    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        if (laserStatus->isOsc())
            handleOsc(laserStatus);
        else
            inputLaserStatus.updateLaserStatus(laserStatus);
    }
    else if (auto opticalSignal = dynamic_cast<OpticalSignal *>(msg); opticalSignal && !opticalSignal->isUpdate())
        emit(droppedWhenDownSignal, 1L);
    delete msg;
}

void OpticalDemux::handleOsc(const LaserStatus *osc)
{
    // The demux of wss[k] is the ingress of the node port in[k]
    int degree = getParentModule()->getIndex();
    std::string port = "in[" + std::to_string(degree) + "]";
    std::string circuitPack = std::string(getParentModule()->getFullName());
    emitOtsTransitions(this, opticalAlarmSignal, oscMonitor.onOscStatus(osc), circuitPack, port);
    if (osc->isOn())
        emitOscPower(this, opticalPmSignal, port, false, osc->getPower());
}

void OpticalDemux::forwardLaserStatusToFilters(const LaserStatus *laserStatus)
{
    // Same selection rule as setFilter()
    for (unsigned i = 0; i < numOutputs; ++i) {
        if (filters[i].first == 0.0 && filters[i].second == 0.0)
            continue;
        double lower = filters[i].first - filters[i].second / 2;
        double upper = filters[i].first + filters[i].second / 2;
        if (laserStatus->getCentralFrequency() >= lower && laserStatus->getCentralFrequency() <= upper)
            send(laserStatus->dup(), gate("out", i));
    }
}

void OpticalDemux::rememberLitChannels()
{
    litWhenStopped_.clear();
    for (const auto &laserStatus : inputLaserStatus.getStatusVector())
        litWhenStopped_.emplace_back(laserStatus->getCentralFrequency(), laserStatus->getBandwidth());
}

void OpticalDemux::handleStartOperation(LifecycleOperation *operation)
{
    // Called with nullptr during initialization: nothing to restore yet
    if (operation == nullptr)
        return;

    // Filters survive a shutdown/crash. The demux is the ingress of the node:
    // announce the current input state through each filter, and the change
    // cascades through the matrix and the muxes. Channels that went dark
    // while the node was down are announced as off, so the downstream
    // elements do not keep a stale "lit" state.
    activeTxIds_.clear();
    auto lit = inputLaserStatus.getStatusVector();
    for (const auto &[freq, bw] : litWhenStopped_) {
        bool stillLit = std::any_of(lit.begin(), lit.end(),
                                    [freq = freq](const LaserStatus *s) { return s->getCentralFrequency() == freq; });
        if (!stillLit) {
            LaserStatus off;
            off.setIsOn(false);
            off.setCentralFrequency(freq);
            off.setBandwidth(bw);
            forwardLaserStatusToFilters(&off);
        }
    }
    litWhenStopped_.clear();
    for (const auto &laserStatus : lit)
        forwardLaserStatusToFilters(laserStatus);
}

void OpticalDemux::handleStopOperation(LifecycleOperation *operation)
{
    // Transmissions in progress are abandoned; egress light loss is
    // announced by the WSS mux of the node.
    activeTxIds_.clear();
    rememberLitChannels();
}

void OpticalDemux::handleCrashOperation(LifecycleOperation *operation)
{
    activeTxIds_.clear();
    rememberLitChannels();
}

void OpticalDemux::finish()
{
    // Memory cleanup is handled by the destructor
}

unsigned OpticalDemux::setFilter(double centerFreqTHz, double bandwidthTHz)
{
    Enter_Method("setFilter()");

    // Search for an empty filter in the outputs array and return the index for it if found
    for (unsigned i = 0; i < numOutputs; ++i) {
        if (filters[i].first == 0.0 && filters[i].second == 0.0) {
            filters[i] = std::make_pair(centerFreqTHz, bandwidthTHz);

            double filterUpperFreq = centerFreqTHz + bandwidthTHz / 2;
            double filterLowerFreq = centerFreqTHz - bandwidthTHz / 2;
            for (const auto &laserStatus : inputLaserStatus.getStatusVector()) {
                if (laserStatus->getCentralFrequency() >= filterLowerFreq && laserStatus->getCentralFrequency() <= filterUpperFreq) {
                    send(laserStatus->dup(), gate("out", i));
                }
            }

            return i;
        }
    }

    EV << "No empty filter found in the demux, cannot set filter for center=" << centerFreqTHz << " THz, bw=" << bandwidthTHz << " THz" << endl;
    // If no empty filter is found, return numOutputs as an invalid index
    return numOutputs;
}

void OpticalDemux::clearFilter(unsigned outputPort)
{
    Enter_Method("clearFilter");
    // The channels it was passing go dark at its output
    double lower = filters[outputPort].first - filters[outputPort].second / 2;
    double upper = filters[outputPort].first + filters[outputPort].second / 2;
    for (const auto &laserStatus : inputLaserStatus.getStatusVector()) {
        if (laserStatus->getCentralFrequency() >= lower && laserStatus->getCentralFrequency() <= upper) {
            LaserStatus *off = laserStatus->dup();
            off->setIsOn(false);
            send(off, gate("out", outputPort));
        }
    }
    filters[outputPort] = std::make_pair(0.0, 0.0);
}

bool OpticalDemux::isFilterInUse(unsigned outputPort)
{
    Enter_Method("isFilterInUse");
    return !(filters[outputPort].first == 0 && filters[outputPort].second == 0);
}
