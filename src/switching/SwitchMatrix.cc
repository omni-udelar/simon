//
// OMNeT Optical Network Simulator
//

#include "../switching/SwitchMatrix.h"
#include "messages/OpticalSignal_m.h"

#ifdef GNPY_INTEGRATION
#include "gnpy/GnpyModule.h"
#endif

Define_Module(SwitchMatrix);

SwitchMatrix::~SwitchMatrix()
{
    if (inputLaserStatus) {
        for (Port i = 0; i < numInPorts; i++) {
            inputLaserStatus[i].clear();
        }
        delete[] inputLaserStatus;
        inputLaserStatus = nullptr;
    }
}

void SwitchMatrix::initialize(int stage)
{
    OperationalMixin::initialize(stage);
    // OperationalMixin runs every INET init stage; set up only once
    if (stage != INITSTAGE_LOCAL)
        return;

    numInPorts = par("numInPorts").intValue();
    numOutPorts = par("numOutPorts").intValue();

    inputLaserStatus = new LaserStatusMaintainer[numInPorts];

    setTxUpdateSupport(true);
    for (Port i = 0; i < numInPorts; i++) {
        gate("in", i)->setDeliverImmediately(true);
    }

#ifdef GNPY_INTEGRATION
    // Resolve GnpyModule pointer for packet-time queries.
    // The SwitchMatrix lives inside an OXC/ROADM compound module;
    // its GNPy UID uses the parent's (ROADM) name.
    cModule* gnpyMod = findModuleByPath(par("gnpyModule").stdstringValue().c_str());
    if (gnpyMod) {
        gnpyModule_ = dynamic_cast<GnpyModule*>(gnpyMod);
        if (gnpyModule_)
            elementUid_ = "roadm " + std::string(getParentModule()->getFullName());
    }
    // Node configured to start down (NodeStatus initialStatus="DOWN")
    if (gnpyModule_ && isDown())
        gnpyModule_->setElementState(elementUid_, false);
#endif

    forwardedSignalPowerSignal = registerSignal("forwardedSignalPower");
    forwardedSignalGsnrSignal = registerSignal("forwardedSignalGsnr");
    droppedWhenDownSignal = registerSignal("droppedWhenDown");
    nodeStateChangedSignal = registerSignal("nodeStateChanged");
}

void SwitchMatrix::handleMessageWhenUp(cMessage *msg)
{
    // Get the arrival gate index (input port)
    Port inPort = msg->getArrivalGate()->getIndex();

    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        inputLaserStatus[inPort].updateLaserStatus(laserStatus);
        // Laser statuses are instantaneous: switch them without touching the
        // transmissions in progress
        if (hasRoute(inPort))
            send(laserStatus->dup(), gate("out", getRoute(inPort)));
        delete msg;
        return;
    }

    auto opticalSignal = check_and_cast<OpticalSignal *>(msg);

#ifdef GNPY_INTEGRATION
    // Apply per-demand GNPy ROADM results (power + GSNR) if available
    if (gnpyModule_) {
        int demandId = opticalSignal->getDemandId();
        auto result = gnpyModule_->queryRoadmResult(demandId, elementUid_);
        if (result.valid) {
            opticalSignal->setPower(result.power_dBm);
            opticalSignal->setGsnr_db(result.gsnr_dB);
            opticalSignal->setQotValid(true);
            EV_INFO << "SwitchMatrix [GNPy]: demand=" << demandId
                    << " power=" << result.power_dBm << " dBm"
                    << " GSNR=" << result.gsnr_dB << " dB" << endl;
        }
    }
#endif

    // Check if a route is configured for this input port
    if (hasRoute(inPort)) {
        Port outPort = getRoute(inPort);

        // Forward the message to the configured output port
        EV << "SwitchMatrix::handleMessage Routing message from input port " << inPort << " to output port " << outPort << endl;
        if (!opticalSignal->isUpdate()) {
            emit(forwardedSignalPowerSignal, opticalSignal->getPower());
            double gsnr = opticalSignal->getGsnr_db();
            if (gsnr != 0.0)
                emit(forwardedSignalGsnrSignal, gsnr);
            auto dup = opticalSignal->dup();
            txid_t outId = dup->getId();
            activeTxIds_[inPort] = outId;  // Store output transmissionId
            send(dup, SendOptions().duration(opticalSignal->getDuration()).transmissionId(outId), gate("out", outPort));
        } else {
            auto it = activeTxIds_.find(inPort);
            if (it != activeTxIds_.end()) {
                send(opticalSignal->dup(), SendOptions().duration(opticalSignal->getDuration()).finishTx(it->second), gate("out", outPort));
                activeTxIds_.erase(it);
            }
        }
    } else {
        // No route configured for this input port, delete the message
        EV << "SwitchMatrix::handleMessage No route configured for input port " << inPort << ", dropping message." << endl;
    }
    delete msg;
}

void SwitchMatrix::handleMessageWhenDown(cMessage *msg)
{
    // The node is down: no light is switched. Laser statuses are still
    // tracked so the routed channels can be re-announced on startup.
    Port inPort = msg->getArrivalGate()->getIndex();
    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg))
        inputLaserStatus[inPort].updateLaserStatus(laserStatus);
    else if (auto opticalSignal = dynamic_cast<OpticalSignal *>(msg); opticalSignal && !opticalSignal->isUpdate())
        emit(droppedWhenDownSignal, 1L);
    delete msg;
}

void SwitchMatrix::handleStartOperation(LifecycleOperation *operation)
{
    // Called with nullptr during initialization: nothing to restore yet
    if (operation == nullptr)
        return;

    // Cross-connects survive a shutdown/crash (no controller involvement yet):
    // re-announce the channels that are lit at the input of each route.
    activeTxIds_.clear();
    for (const auto &[inPort, outPort] : routes)
        for (const auto &laserStatus : inputLaserStatus[inPort].getStatusVector())
            send(laserStatus->dup(), gate("out", outPort));

    notifyNodeState(true);
}

void SwitchMatrix::handleStopOperation(LifecycleOperation *operation)
{
    // Egress light loss is announced by the WSS muxes; transmissions in
    // progress through the matrix are abandoned.
    activeTxIds_.clear();
    notifyNodeState(false);
}

void SwitchMatrix::handleCrashOperation(LifecycleOperation *operation)
{
    activeTxIds_.clear();
    notifyNodeState(false);
}

void SwitchMatrix::notifyNodeState(bool up)
{
    EV_INFO << "SwitchMatrix: node " << getParentModule()->getFullName() << " is " << (up ? "UP" : "DOWN") << endl;
    emit(nodeStateChangedSignal, up ? 1L : 0L);
#ifdef GNPY_INTEGRATION
    if (gnpyModule_)
        gnpyModule_->setElementState(elementUid_, up);
#endif
}

void SwitchMatrix::finish()
{
    // Memory cleanup is handled by the destructor
}

bool SwitchMatrix::addRoute(Port inPort, Port outPort)
{
    Enter_Method("addRoute");
    // Check if the input and output ports are valid
    if (inPort >= numInPorts || outPort >= numOutPorts) {
        return false;
    }

    routes[inPort] = outPort;
    for (const auto &laserStatus : inputLaserStatus[inPort].getStatusVector()) {
        send(laserStatus->dup(), gate("out", outPort));
    }
    EV << "Route configured: input port " << inPort << " -> output port " << outPort << endl;
    return true;
}

bool SwitchMatrix::removeRoute(Port inPort)
{
    Enter_Method("removeRoute");
    // Check if the input port is valid and has a route
    if (inPort >= numInPorts || !hasRoute(inPort)) {
        return false;
    }

    // The channels it was switching go dark at its output: without the off, every element
    // downstream would keep them lit, and re-announce them when the port is reused
    Port outPort = routes.at(inPort);
    for (const auto &laserStatus : inputLaserStatus[inPort].getStatusVector()) {
        LaserStatus *off = laserStatus->dup();
        off->setIsOn(false);
        send(off, gate("out", outPort));
    }
    routes.erase(inPort);
    EV << "Route removed for input port " << inPort << endl;
    return true;
}

SwitchMatrix::Port SwitchMatrix::getRoute(Port inPort) const
{
    // Check if the input port has a route
    if (!hasRoute(inPort)) {
        return numOutPorts; // Return an invalid port number
    }

    return routes.at(inPort);
}

bool SwitchMatrix::hasRoute(Port inPort) const
{
    return routes.find(inPort) != routes.end();
}

void SwitchMatrix::clearRoutes()
{
    routes.clear();
    EV << "All routes cleared" << endl;
}
