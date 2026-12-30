//
// OMNeT Optical Network Simulator
//
// OpticalNodeAgent — Implementación
//

#include <cmath>
#include "southbound/OpticalNodeAgent.h"
#include "common/controlplane/XMLMessages.h"

Define_Module(OpticalNodeAgent);

OpticalNodeAgent::~OpticalNodeAgent()
{
    if (device_ && device_->isSubscribed(opticalAlarmSignal_, this))
        device_->unsubscribe(opticalAlarmSignal_, this);
    if (device_ && device_->isSubscribed(opticalStateSignal_, this))
        device_->unsubscribe(opticalStateSignal_, this);
    if (device_ && device_->isSubscribed(opticalTcaSignal_, this))
        device_->unsubscribe(opticalTcaSignal_, this);
    if (device_ && device_->isSubscribed(opticalPmSignal_, this))
        device_->unsubscribe(opticalPmSignal_, this);
}

// ---------------------------------------------------------------------------
// initialize
// ---------------------------------------------------------------------------

void OpticalNodeAgent::initialize(int stage)
{
    OperationalMixin::initialize(stage);
    if (stage != INITSTAGE_LOCAL)
        return;

    // agent → controlplane (BaseControlPlane) → device
    device_ = getParentModule()->getParentModule();
    nodeId_ = device_->getFullName();

    // Data-plane elements of the device emit opticalAlarm; signals propagate
    // up the module tree, so listening on the device catches all of them.
    opticalAlarmSignal_ = registerSignal(OPTICAL_ALARM_SIGNAL_NAME);
    device_->subscribe(opticalAlarmSignal_, this);
    opticalStateSignal_ = registerSignal(OPTICAL_STATE_SIGNAL_NAME);
    device_->subscribe(opticalStateSignal_, this);
    opticalTcaSignal_ = registerSignal(OPTICAL_TCA_SIGNAL_NAME);
    device_->subscribe(opticalTcaSignal_, this);
    opticalPmSignal_ = registerSignal(OPTICAL_PM_SIGNAL_NAME);
    device_->subscribe(opticalPmSignal_, this);

    EV_INFO << "[OpticalNodeAgent] Inicializado en " << getFullPath() << "\n";
}

// ---------------------------------------------------------------------------
// handleMessage — punto de entrada único
// ---------------------------------------------------------------------------

void OpticalNodeAgent::handleMessageWhenUp(cMessage *msg)
{
    // --- Mensaje entrante desde el controlador ---
    if (msg->arrivedOn("controlIn")) {

        // Protocolo nuevo: OpticalCtrlMsg
        if (auto *optMsg = dynamic_cast<OpticalCtrlMsg *>(msg)) {
            handleIncomingCtrlMsg(optMsg);
            return;
        }

        // Protocolo legacy: ControlPlaneMessage (retrocompatibilidad)
        // Lo pasamos directamente a la cola sin traducción.
        if (auto *legacyMsg = dynamic_cast<ControlPlaneMessage *>(msg)) {
            EV_INFO << "[OpticalNodeAgent] ControlPlaneMessage legacy — forwarding directo\n";
            send(legacyMsg, "toQueue");
            return;
        }

        EV_WARN << "[OpticalNodeAgent] Mensaje desconocido en controlIn: "
                << msg->getClassName() << " — descartando\n";
        delete msg;
        return;
    }

    // --- ACK desde el cpcontroller ---
    if (msg->arrivedOn("fromCpCtrl")) {
        if (auto *ack = dynamic_cast<ControlPlaneMessage *>(msg)) {
            handleAckFromHardware(ack);
            return;
        }

        EV_WARN << "[OpticalNodeAgent] ACK inesperado en fromCpCtrl: "
                << msg->getClassName() << " — descartando\n";
        delete msg;
        return;
    }

    // Gate desconocida
    EV_WARN << "[OpticalNodeAgent] Mensaje en gate desconocida — descartando\n";
    delete msg;
}

void OpticalNodeAgent::handleMessageWhenDown(cMessage *msg)
{
    // The device is down: configurations are lost (no ACK) and nothing is
    // sent to the controller.
    EV_WARN << "[OpticalNodeAgent] Nodo " << nodeId_ << " caído — descartando "
            << msg->getClassName() << " '" << msg->getName() << "'\n";
    if (auto *ctrlMsg = dynamic_cast<ControlPlaneMessage *>(msg)) {
        if (!ctrlMsg->isAck() && ctrlMsg->getXmlConfig())
            delete const_cast<cXMLElement *>(ctrlMsg->getXmlConfig());
    }
    else if (auto *optMsg = dynamic_cast<OpticalCtrlMsg *>(msg)) {
        if (auto *payload = const_cast<cXMLElement *>(optMsg->getPayload())) {
            take(payload);  // still owned by the controller that built it
            delete payload;
        }
    }
    delete msg;
}

// ---------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------

void OpticalNodeAgent::handleStartOperation(LifecycleOperation *operation)
{
    // Called with nullptr during initialization: the controller already
    // considers the device in service.
    if (operation == nullptr)
        return;

    sendStateChange(OperationalState::InService);
    // Report the conditions that changed while the device was down
    for (auto &[id, entry] : alarms_)
        syncAlarm(entry);
}

void OpticalNodeAgent::handleStopOperation(LifecycleOperation *operation)
{
    // Graceful shutdown: tell the controller before going down
    sendStateChange(OperationalState::OutOfService);
}

void OpticalNodeAgent::handleCrashOperation(LifecycleOperation *operation)
{
    // Abrupt failure: the device has no chance to report anything
}

// ---------------------------------------------------------------------------
// Alarmas
// ---------------------------------------------------------------------------

void OpticalNodeAgent::receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details)
{
    Enter_Method_Silent("receiveSignal");
    if (signalID == opticalPmSignal_) {
        // OpenROADM's controller reads these PMs periodically (auto-spanloss); here a node
        // reports a PM when it appears and whenever it moves by 0.1 dB or more
        auto *event = check_and_cast<OpticalPmEvent *>(obj);
        std::string key = event->port + " " + event->pmType;
        auto last = reportedPm_.find(key);
        if (operationalState != OPERATING || (last != reportedPm_.end() && std::fabs(last->second - event->value) < 0.1))
            return;
        reportedPm_[key] = event->value;
        PmNotification pm;
        pm.time = simTime();
        pm.nodeId = nodeId_;
        pm.port = event->port;
        pm.pmType = event->pmType;
        pm.value = event->value;
        EV_INFO << "[OpticalNodeAgent] pm-notification → controller: " << nodeId_ << " " << event->str() << "\n";
        sendToController(OpticalMsgType::NOTIFICATION, pmNotificationToXML(pm), "pm-notification");
        return;
    }
    if (signalID == opticalTcaSignal_) {
        auto *event = check_and_cast<OpticalTcaEvent *>(obj);
        if (operationalState == OPERATING) {
            TcaNotification tca;
            tca.time = simTime();
            tca.nodeId = nodeId_;
            tca.interfaceName = event->interfaceName;
            tca.pmType = event->pmType;
            tca.raised = event->raised;
            tca.value = event->value;
            tca.threshold = event->threshold;
            EV_WARN << "[OpticalNodeAgent] tca-notification → controller: " << nodeId_ << " " << event->str() << "\n";
            sendToController(OpticalMsgType::NOTIFICATION, tcaNotificationToXML(tca), "tca-notification");
        }
        return;
    }
    if (signalID == opticalStateSignal_) {
        auto *event = check_and_cast<OpticalStateEvent *>(obj);
        // A device that is down reports nothing; its own state covers its interfaces
        if (operationalState == OPERATING)
            sendInterfaceStateChange(event->interfaceName, event->state);
        return;
    }
    if (signalID != opticalAlarmSignal_)
        return;

    auto *event = check_and_cast<OpticalAlarmEvent *>(obj);
    std::string resource = event->resourceType == ResourceType::Port ? event->port : event->interfaceName();
    std::string id = nodeId_ + "/" + resource + "/" + toString(event->cause);

    auto it = alarms_.find(id);
    if (it == alarms_.end()) {
        AlarmEntry entry;
        entry.alarm.id = id;
        entry.alarm.nodeId = nodeId_;
        entry.alarm.resourceType = event->resourceType;
        if (event->resourceType == ResourceType::Port) {
            entry.alarm.circuitPackName = event->circuitPack;
            entry.alarm.portName = event->port;
        }
        else {
            entry.alarm.interfaceName = event->interfaceName();
        }
        entry.alarm.cause = event->cause;
        entry.alarm.direction = AlarmDirection::Rx;
        entry.alarm.location = AlarmLocation::NearEnd;
        it = alarms_.emplace(id, entry).first;
    }

    AlarmEntry &entry = it->second;
    entry.active = event->raise;
    EV_INFO << "[OpticalNodeAgent] " << nodeId_ << ": condición " << event->str()
            << (operationalState == OPERATING ? "" : " (nodo caído, se reporta al encender)") << "\n";

    if (operationalState == OPERATING)
        syncAlarm(entry);
}

void OpticalNodeAgent::syncAlarm(AlarmEntry &entry)
{
    if (entry.active == entry.reported)
        return;

    AlarmNotification notification = entry.alarm;
    notification.raiseTime = simTime();
    notification.severity = entry.active ? AlarmSeverity::Critical : AlarmSeverity::Clear;
    entry.reported = entry.active;

    EV_WARN << "[OpticalNodeAgent] alarm-notification → controlador: id=" << notification.id
            << " severity=" << toString(notification.severity) << "\n";
    sendToController(OpticalMsgType::ALARM, alarmNotificationToXML(notification), "alarm-notification");
}

void OpticalNodeAgent::sendStateChange(OperationalState state)
{
    ChangeNotification change;
    change.changeTime = simTime();
    change.changedBy = nodeId_;
    change.target = "/org-openroadm-device:org-openroadm-device/info/operational-state";
    change.operationalState = state;

    EV_WARN << "[OpticalNodeAgent] change-notification → controlador: " << nodeId_
            << " " << toString(state) << "\n";
    sendToController(OpticalMsgType::NOTIFICATION, changeNotificationToXML(change), "change-notification");
}

void OpticalNodeAgent::sendInterfaceStateChange(const std::string &interfaceName, OperationalState state)
{
    ChangeNotification change;
    change.changeTime = simTime();
    change.changedBy = nodeId_;
    change.target = interfaceStateTarget(interfaceName);
    change.operationalState = state;

    EV_WARN << "[OpticalNodeAgent] change-notification → controller: " << nodeId_ << " " << interfaceName << " "
            << toString(state) << "\n";
    sendToController(OpticalMsgType::NOTIFICATION, changeNotificationToXML(change), "change-notification");
}

void OpticalNodeAgent::sendToController(OpticalMsgType type, cXMLElement *payload, const char *name)
{
    // A device not wired to a controller is unmanaged: its notifications go nowhere
    if (!gate("controlOut")->getPathEndGate()->getOwnerModule()->isSimple()) {
        delete payload;
        return;
    }
    auto *msg = new OpticalCtrlMsg(name);
    msg->setHeaderType(static_cast<int>(type));
    msg->setPayload(payload);
    msg->setSrcNodeId(nodeId_.c_str());
    send(msg, "controlOut");
}

// ---------------------------------------------------------------------------
// Configuración
// ---------------------------------------------------------------------------

void OpticalNodeAgent::handleIncomingCtrlMsg(OpticalCtrlMsg *msg)
{
    int hType = msg->getHeaderType();

    if (hType != static_cast<int>(OpticalMsgType::CONFIG)) {
        EV_WARN << "[OpticalNodeAgent] headerType=" << opticalMsgTypeName(hType)
                << " no soportado aún — descartando\n";
        delete msg;
        return;
    }

    // The device answers with the configuration's id: the transaction it closes
    long txId = msg->getTransactionId();

    EV_INFO << "[OpticalNodeAgent] CONFIG recibido, txId=" << txId
            << " dst='" << msg->getDstNodeId() << "'\n";

    // Construir ControlPlaneMessage para el cpcontroller (hardware existente)
    auto *legacyMsg = new ControlPlaneMessage("agent-config");
    legacyMsg->setXmlConfig(const_cast<cXMLElement *>(msg->getPayload()));
    legacyMsg->setId(static_cast<int>(txId));
    legacyMsg->setIsAck(false);

    // El payload lo adopta legacyMsg — desconectamos del OpticalCtrlMsg
    msg->setPayload(nullptr);
    delete msg;

    send(legacyMsg, "toQueue");
}

void OpticalNodeAgent::handleAckFromHardware(ControlPlaneMessage *ack)
{
    // The device's answer becomes a NETCONF rpc-reply: <ok/>, or an <rpc-error> with its reason.
    // It carries the id of the configuration it answers: several can be queued on the device.
    std::string error = ack->getError();
    long txId = ack->getId();
    EV_INFO << "[OpticalNodeAgent] rpc-reply del hardware, txId=" << txId
            << (error.empty() ? " ok" : " rpc-error: " + error) << "\n";

    auto *response = new OpticalCtrlMsg("rpc-reply");
    response->setTransactionId(txId);
    response->setHeaderType(static_cast<int>(OpticalMsgType::CONFIG));
    response->setIsAck(error.empty());
    response->setIsNack(!error.empty());
    response->setPayload(rpcReplyToXML(error));
    response->setSrcNodeId(getParentModule()->getFullPath().c_str());

    delete ack;

    send(response, "controlOut");
}

void OpticalNodeAgent::finish()
{
    int active = 0;
    for (const auto &[id, entry] : alarms_)
        if (entry.active)
            active++;
    recordScalar("activeAlarmsAtEnd", active);
}
