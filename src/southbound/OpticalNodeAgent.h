#ifndef __OPTICAL_NODE_AGENT_H
#define __OPTICAL_NODE_AGENT_H

//
// OMNeT Optical Network Simulator
//
// OpticalNodeAgent
//
// cSimpleModule que vive dentro de BaseControlPlane como submódulo.
// Actúa como Adapter entre el protocolo nuevo (OpticalCtrlMsg)
// y el protocolo heredado (ControlPlaneMessage), y reporta las fallas
// del dispositivo al controlador.
//
// Flujo controlador → nodo:
//   1. Recibe OpticalCtrlMsg de tipo CONFIG desde el controlador
//   2. Extrae el payload XML y construye un ControlPlaneMessage
//   3. Lo reenvía hacia la cola interna del cpcontroller
//
// Flujo nodo → controlador:
//   - ACK: recibe el ControlPlaneMessage ACK del cpcontroller y lo envía como
//     OpticalCtrlMsg ACK con el transactionId.
//   - ALARM: escucha la señal opticalAlarm que emiten los elementos del plano
//     de datos del nodo (demux de cada grado, amplificador, receptor del
//     transponder) y envía alarm-notification (OpenROADM) al levantarse o
//     limpiarse cada condición.
//   - NOTIFICATION: change-notification con el estado operativo del nodo
//     (outOfService al apagarse ordenadamente, inService al encenderse).
//
// Ciclo de vida (INET): con el nodo caído descarta los CONFIG (sin ACK) y no
// envía nada; sigue registrando las condiciones de falla y al encenderse
// reporta las que cambiaron. Una caída abrupta (crash) es silenciosa.
//

#include <omnetpp.h>
#include <map>
#include <string>

#include "messages/OpticalCtrlMsg_m.h"
#include "messages/ControlPlaneMessage_m.h"
#include "messages/OpticalCtrlMsgTypes.h"
#include "southbound/AlarmTypes.h"

#include "inet/common/lifecycle/ModuleOperations.h"
#include "inet/common/SimpleModule.h"
#include "inet/common/lifecycle/OperationalMixin.h"

using namespace omnetpp;
using namespace inet;

extern template class inet::OperationalMixin<inet::SimpleModule>;

class OpticalNodeAgent : public OperationalMixin<inet::SimpleModule>, public cListener
{
  public:
    virtual ~OpticalNodeAgent();

  protected:
    // An alarm of this device: current condition vs. what the controller knows
    struct AlarmEntry {
        AlarmNotification alarm;
        bool active = false;    ///< condition currently present in the data plane
        bool reported = false;  ///< last state sent to the controller (raised/cleared)
    };

    cModule *device_ = nullptr;   ///< Node this agent manages (OXC, ROADM, transponder, amplifier)
    std::string nodeId_;          ///< Node name as known by the controller
    simsignal_t opticalAlarmSignal_;
    simsignal_t opticalStateSignal_;
    simsignal_t opticalTcaSignal_;
    simsignal_t opticalPmSignal_;
    std::map<std::string, double> reportedPm_;   ///< "<port> <pmType>" -> last value sent to the controller
    std::map<std::string, AlarmEntry> alarms_;

    virtual void initialize(int stage) override;
    virtual void handleMessageWhenUp(cMessage *msg) override;
    virtual void handleMessageWhenDown(cMessage *msg) override;
    virtual void finish() override;

    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;

    virtual bool isInitializeStage(int stage) const override { return stage == INITSTAGE_LOCAL; }
    virtual bool isModuleStartStage(int stage) const override { return stage == ModuleStartOperation::STAGE_LOCAL; }
    virtual bool isModuleStopStage(int stage) const override { return stage == ModuleStopOperation::STAGE_LOCAL; }

    /// opticalAlarm, opticalStateChange, opticalTca or opticalPm from a data-plane element of the device
    virtual void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;

  private:
    /// Traduce OpticalCtrlMsg CONFIG → ControlPlaneMessage y lo reenvía hacia el cpcontroller.
    void handleIncomingCtrlMsg(OpticalCtrlMsg *msg);

    /// Traduce ControlPlaneMessage ACK → OpticalCtrlMsg ACK y lo envía al controlador.
    void handleAckFromHardware(ControlPlaneMessage *msg);

    /// Send the raise/clear of an alarm if the controller does not know its current state
    void syncAlarm(AlarmEntry &entry);

    /// Send a change-notification with the operational state of the device
    void sendStateChange(OperationalState state);
    /// change-notification for one interface of the device
    void sendInterfaceStateChange(const std::string &interfaceName, OperationalState state);

    void sendToController(OpticalMsgType type, cXMLElement *payload, const char *name);
};

#endif // __OPTICAL_NODE_AGENT_H
