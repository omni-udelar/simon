//
// OMNeT Optical Network Simulator
//

#include "southbound/AlarmTypes.h"
#include "OpticalMux.h"
#include "messages/OpticalSignal_m.h"

Define_Module(OpticalMux);

using namespace inet;

OpticalMux::~OpticalMux()
{
    cancelAndDelete(oscLaunchTimer);
    for (auto &[gateIdx, tx] : activeTxs_)
        delete tx.signal;
    activeTxs_.clear();
    if (inputLaserStatus) {
        for (unsigned i = 0; i < numInputs; i++)
            inputLaserStatus[i].clear();
        delete[] inputLaserStatus;
        inputLaserStatus = nullptr;
    }
}

void OpticalMux::initialize(int stage)
{
    OperationalMixin::initialize(stage);
    // OperationalMixin runs every INET init stage; set up only once
    if (stage != INITSTAGE_LOCAL)
        return;

    numInputs = par("numInputs").intValue();
    inputsInUse.resize(numInputs, false);
    inputLaserStatus = new LaserStatusMaintainer[numInputs];

    // For receiving signal start and end
    setTxUpdateSupport(true);
    for (unsigned i = 0; i < numInputs; i++) {
        gate("in", i)->setDeliverImmediately(true);
    }

    droppedWhenDownSignal = registerSignal("droppedWhenDown");
    opticalPmSignal = registerSignal(OPTICAL_PM_SIGNAL_NAME);

    // The degree egress launches the OSC of the span it feeds. It cannot be
    // sent during initialization (the fiber may not be initialized yet).
    oscFrequency = par("oscFrequency").doubleValue();
    oscLaunchPower = par("oscLaunchPower").doubleValue();
    oscLaunchTimer = new cMessage("oscLaunch");
    scheduleAt(simTime(), oscLaunchTimer);
}

void OpticalMux::sendOsc(bool isOn)
{
    // Degrees left unconnected carry no OSC
    if (!gate("out")->isPathOK())
        return;
    auto *osc = new LaserStatus(isOn ? "osc-on" : "osc-off");
    osc->setIsOsc(true);
    osc->setIsOn(isOn);
    osc->setCentralFrequency(oscFrequency);
    osc->setBandwidth(0);
    osc->setPower(oscLaunchPower);
    send(osc, gate("out"));
    // The mux of wss[k] is the egress of the node port out[k]
    if (isOn)
        emitOscPower(this, opticalPmSignal, "out[" + std::to_string(getParentModule()->getIndex()) + "]", true, oscLaunchPower);
}

void OpticalMux::handleMessageWhenUp(cMessage *msg)
{
    if (msg == oscLaunchTimer) {
        sendOsc(true);
        return;
    }

    auto opticalSignal = check_and_cast<OpticalSignal *>(msg);

    int gateIdx = msg->getArrivalGate()->getIndex();

    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        // Laser statuses are instantaneous: forward them without tracking a transmission
        inputLaserStatus[gateIdx].updateLaserStatus(laserStatus);
        auto dup = laserStatus->dup();
        txid_t outId = dup->getId();
        send(dup, SendOptions().duration(laserStatus->getDuration()).transmissionId(outId), gate("out"));
    }
    else if (!opticalSignal->isUpdate()) {
        clearActiveTx(gateIdx);
        auto dup = opticalSignal->dup();
        txid_t outId = dup->getId();
        activeTxs_[gateIdx] = ActiveTx{outId, simTime(), opticalSignal->dup()};
        send(dup, SendOptions().duration(opticalSignal->getDuration()).transmissionId(outId), gate("out"));
    }
    else {
        auto it = activeTxs_.find(gateIdx);
        if (it != activeTxs_.end()) {
            send(opticalSignal->dup(),
                 SendOptions().duration(opticalSignal->getDuration()).finishTx(it->second.id), gate("out"));
            clearActiveTx(gateIdx);
        }
    }
    delete msg;
}

void OpticalMux::handleMessageWhenDown(cMessage *msg)
{
    // The node is down: no light leaves the mux. Laser statuses are still
    // tracked so the output can be re-lit on startup.
    if (msg == oscLaunchTimer)
        return; // the OSC is launched on startup
    int gateIdx = msg->getArrivalGate()->getIndex();
    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg))
        inputLaserStatus[gateIdx].updateLaserStatus(laserStatus);
    else if (auto opticalSignal = dynamic_cast<OpticalSignal *>(msg); opticalSignal && !opticalSignal->isUpdate())
        emit(droppedWhenDownSignal, 1L);
    delete msg;
}

void OpticalMux::clearActiveTx(int gateIdx)
{
    auto it = activeTxs_.find(gateIdx);
    if (it != activeTxs_.end()) {
        delete it->second.signal;
        activeTxs_.erase(it);
    }
}

void OpticalMux::shutdownOutput()
{
    // Abort the transmissions in progress (truncated end, marked as corrupted),
    // in the same way INET's StreamingTransmitter::abortTx() does.
    for (auto &[gateIdx, tx] : activeTxs_) {
        OpticalSignal *end = tx.signal;
        simtime_t elapsed = simTime() - tx.startTime;
        end->setDuration(elapsed);
        end->setBitError(true);
        send(end, SendOptions().duration(elapsed).finishTx(tx.id), gate("out"));
        tx.signal = nullptr;
    }
    activeTxs_.clear();

    // Loss of light on the output for every channel lit at the inputs
    for (unsigned i = 0; i < numInputs; i++) {
        for (const auto &laserStatus : inputLaserStatus[i].getStatusVector()) {
            LaserStatus *off = laserStatus->dup();
            off->setIsOn(false);
            send(off, gate("out"));
        }
    }

    // The node is powered off: its OSC goes dark as well
    sendOsc(false);
}

void OpticalMux::handleStartOperation(LifecycleOperation *operation)
{
    // Called with nullptr during initialization: nothing to restore yet
    if (operation == nullptr)
        return;

    cancelEvent(oscLaunchTimer);
    sendOsc(true);
    for (unsigned i = 0; i < numInputs; i++)
        for (const auto &laserStatus : inputLaserStatus[i].getStatusVector())
            send(laserStatus->dup(), gate("out"));
}

void OpticalMux::handleStopOperation(LifecycleOperation *operation)
{
    shutdownOutput();
}

void OpticalMux::handleCrashOperation(LifecycleOperation *operation)
{
    shutdownOutput();
}

unsigned OpticalMux::useFreeInput()
{
    for (unsigned i = 0; i < numInputs; i++) {
        if (!inputsInUse[i]) {
            inputsInUse[i] = true;
            return i;
        }
    }
    EV << "No free input available in OpticalMux" << endl;
    // If no free input is found, return numInputs as an invalid index
    return numInputs;
}

void OpticalMux::freeInput(unsigned index)
{
    Enter_Method("freeInput");
    if (index < numInputs) {
        inputsInUse[index] = false;
        EV << "OpticalMux: freed input " << index << endl;
    } else {
        EV << "OpticalMux: invalid index " << index << " for freeInput" << endl;
    }
}

void OpticalMux::finish()
{
    inputsInUse.clear();
}
