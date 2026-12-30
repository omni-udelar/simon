//
// OMNeT Optical Network Simulator
//
// SouthboundAPI — Implementación (Etapa 1)
//

#include "southbound/SouthboundAPI.h"
#include "common/controlplane/XMLMessages.h"
#include "common/OpticalRole.h"
#include "common/elementAccess.h"
#include "gnpy/GnpyModule.h"
#include "messages/ControlPlaneMessage_m.h"
#include "messages/OpticalCtrlMsgTypes.h"

#include <cstring>

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

SouthboundAPI::SouthboundAPI(cSimpleModule *owner, const TopologyData *topo, const explicitlightpath::Grid *grid)
    : owner_(owner), topo_(topo), grid_(grid)
{
    ASSERT(owner_ != nullptr);
    ASSERT(topo_  != nullptr);
    ASSERT(grid_  != nullptr);
}

// ---------------------------------------------------------------------------
// Interfaz pública
// ---------------------------------------------------------------------------

bool SouthboundAPI::handleAck(long txId)
{
    auto it = pendingTx_.find(txId);
    if (it == pendingTx_.end()) {
        EV_WARN << "[SouthboundAPI] handleAck: txId=" << txId
                << " no encontrado en pendingTx_ (ya cerrado o desconocido)\n";
        return false;
    }

    const PendingTransaction &tx = it->second;
    simtime_t rtt = simTime() - tx.sentAt;

    EV_INFO << "[SouthboundAPI] ✓ Transacción cerrada"
            << " txId=" << txId
            << " nodo='" << tx.nodeName << "'"
            << " RTT=" << rtt << "s"
            << " pendientes=" << (pendingTx_.size() - 1) << "\n";

    pendingTx_.erase(it);
    return true;
}

bool SouthboundAPI::handleNack(long txId, PendingTransaction &tx)
{
    auto it = pendingTx_.find(txId);
    if (it == pendingTx_.end())
        return false;
    tx = it->second;
    pendingTx_.erase(it);
    return true;
}

bool SouthboundAPI::handleNotification(OpticalCtrlMsg *msg, ISouthboundListener *listener)
{
    int type = msg->getHeaderType();
    if (type != static_cast<int>(OpticalMsgType::ALARM) && type != static_cast<int>(OpticalMsgType::NOTIFICATION))
        return false;

    const cXMLElement *payload = msg->getPayload();
    if (!payload) {
        EV_WARN << "[SouthboundAPI] " << opticalMsgTypeName(type) << " sin payload de "
                << msg->getSrcNodeId() << " — descartando\n";
        return true;
    }

    if (type == static_cast<int>(OpticalMsgType::ALARM)) {
        AlarmNotification alarm = parseAlarmNotification(payload);
        EV_INFO << "[SouthboundAPI] alarm-notification de " << alarm.nodeId
                << ": " << toString(alarm.cause) << " en "
                << (alarm.resourceType == ResourceType::Port ? alarm.portName : alarm.interfaceName)
                << " severity=" << toString(alarm.severity) << "\n";
        listener->onAlarm(alarm);
    }
    else if (isPmNotification(payload)) {
        listener->onPm(parsePmNotification(payload));
    }
    else if (isTcaNotification(payload)) {
        TcaNotification tca = parseTcaNotification(payload);
        EV_INFO << "[SouthboundAPI] tca-notification de " << tca.nodeId << ": " << tca.pmType << " "
                << (tca.raised ? "raised" : "cleared") << " en " << tca.interfaceName << "\n";
        listener->onTca(tca);
    }
    else {
        ChangeNotification change = parseChangeNotification(payload);
        EV_INFO << "[SouthboundAPI] change-notification de " << msg->getSrcNodeId()
                << ": " << toString(change.operationalState) << "\n";
        listener->onChangeNotification(msg->getSrcNodeId(), change);
    }

    // The payload is not owned by the message
    delete payload;
    msg->setPayload(nullptr);
    return true;
}

void SouthboundAPI::dispatchPath(const std::vector<PathStep> &steps, int demandId,
                                ConnectionOp op, double txPowerDbm)
{
    EV_INFO << "[SouthboundAPI] dispatchPath() — procesando "
            << steps.size() << " paso(s)\n";
    // --- Clasificar PathSteps por tipo de nodo ---
    std::map<std::string, std::vector<PathStep>> oxcSteps;
    std::map<std::string, PathStep>              xponderSteps;

    for (const auto &step : steps) {
        cModule *mod = owner_->getModuleByPath(step.moduleName.c_str());
        if (!mod)
            continue;

        OpticalRole role = opticalRole(mod);

        if (isSwitchingNode(role)) {
            oxcSteps[step.moduleName].push_back(step);
        }
        else if (role == OpticalRole::Transponder) {
            // A transponder appears twice in a bidirectional demand: as the
            // transmitter in one direction (outputGate set) and the receiver
            // in the other (inputGate set). Keep the transmit-role step so the
            // transmitter is configured with the correct directional demand id.
            auto it = xponderSteps.find(step.moduleName);
            if (it == xponderSteps.end() || !step.outputGate.empty())
                xponderSteps[step.moduleName] = step;
        }
        else if (role == OpticalRole::Amplifier) {
            EV_DETAIL << "[SouthboundAPI] Skipping EDFA "
                      << step.moduleName << " (pass-through, no config needed)\n";
        }
        else {
            EV_WARN << "[SouthboundAPI] Unknown node type '" << mod->getNedTypeName()
                    << "' for module " << step.moduleName << " — skipping\n";
        }
    }

    // --- Enviar a OXC / ROADM ---
    for (const auto &[nodeName, nodeSteps] : oxcSteps) {
        sendToSwitchingNode(nodeName, nodeSteps, demandId, op);
    }

    // --- Enviar a Transponder ---
    for (const auto &[nodeName, step] : xponderSteps) {
        sendToTransponder(nodeName, step, demandId, op, txPowerDbm);
    }
}

// ---------------------------------------------------------------------------
// Métodos privados
// ---------------------------------------------------------------------------

void SouthboundAPI::registerTx(long txId, const std::string &nodeName, int msgType, int demandId, ConnectionOp op)
{
    PendingTransaction tx;
    tx.txId     = txId;
    tx.nodeName = nodeName;
    tx.sentAt   = simTime();
    tx.msgType  = msgType;
    tx.demandId = demandId;
    tx.op       = op;
    pendingTx_[txId] = tx;

    EV_INFO << "[SouthboundAPI] TX registrada"
            << " txId=" << txId
            << " nodo='" << nodeName << "'"
            << " pendientes=" << pendingTx_.size() << "\n";
}

void SouthboundAPI::sendEditConfig(const std::string &nodeName, const DeviceConfig &cfg, int demandId, ConnectionOp op)
{
    long txId = nextTransactionId();
    EV_INFO << "[SouthboundAPI] txId=" << txId << " edit-config → '" << nodeName << "'\n";
    auto gate = topo_->gateNodeIds.find(nodeName);
    if (gate == topo_->gateNodeIds.end())
        throw cRuntimeError("SouthboundAPI: '%s' is not connected to the controller", nodeName.c_str());
    ControlPlaneMessage *msg = editConfigMessage(nodeName, cfg);
    msg->setId(static_cast<int>(txId));
    owner_->send(msg, "control$o", gate->second);
    registerTx(txId, nodeName, static_cast<int>(OpticalMsgType::CONFIG), demandId, op);
}

double SouthboundAPI::frequencyTHz(const PathStep &step) const
{
    return grid_->minEdgeTHz + (step.wavelength + step.slotsUsed / 2.0) * grid_->slotWidthGHz / 1e3;
}

double SouthboundAPI::widthGHz(const PathStep &step) const
{
    return step.slotsUsed * grid_->slotWidthGHz;
}

void SouthboundAPI::sendToSwitchingNode(const std::string &nodeName,
                                        const std::vector<PathStep> &steps,
                                        int demandId, ConnectionOp op)
{
    // Each step is a roadm-connection between the NMC-CTPs of its input and output ports at the
    // channel's frequency. A creation merges the interfaces and then connects them; a deletion
    // removes the connection and then its interfaces.
    DeviceConfig cfg;
    EditOp edit = op == ConnectionOp::Create ? EditOp::Merge : EditOp::Delete;
    for (const auto &step : steps) {
        double frequency = frequencyTHz(step);
        NmcCtpInterface src{edit, nmcInterfaceName(step.inputGate, frequency), step.inputGate, frequency, widthGHz(step)};
        NmcCtpInterface dst{edit, nmcInterfaceName(step.outputGate, frequency), step.outputGate, frequency, widthGHz(step)};
        cfg.nmcCtps.push_back(src);
        cfg.nmcCtps.push_back(dst);
        cfg.roadmConnections.push_back({edit, roadmConnectionName(src.name, dst.name), src.name, dst.name});
    }
    sendEditConfig(nodeName, cfg, demandId, op);
}

void SouthboundAPI::sendToTransponder(const std::string &nodeName,
                                      const PathStep &step,
                                      int demandId, ConnectionOp op, double txPowerDbm)
{
    // A creation merges the line port's OTSi interface (mode, frequency, launch power if the
    // service sets one, demand): the laser lights, or is retuned. A deletion switches it off.
    const std::string &gate = !step.outputGate.empty() ? step.outputGate : step.inputGate;
    OtsiInterface otsi;
    otsi.name = otsiInterfaceName("lineIn[" + extractIndex(gate) + "]");
    if (op == ConnectionOp::Delete)
        otsi.op = EditOp::Delete;
    else {
        otsi.frequencyTHz = frequencyTHz(step);
        otsi.operationalMode = step.operationalMode;
        otsi.txPowerDbm = txPowerDbm;
        otsi.demandId = GnpyModule::encodeDemandId(demandId, step.direction);
        otsi.preFecBerTcaHigh = step.preFecBerTcaHigh;
        otsi.preFecBerTcaLow = step.preFecBerTcaLow;
    }
    DeviceConfig cfg;
    cfg.otsis.push_back(otsi);
    sendEditConfig(nodeName, cfg, demandId, op);
}

void SouthboundAPI::sendOdus(const std::string &nodeName, const std::vector<ODUServiceConfig> &odus, int demandId, ConnectionOp op)
{
    DeviceConfig cfg;
    for (const auto &odu : odus)
        cfg.odus.push_back({op == ConnectionOp::Create ? EditOp::Merge : EditOp::Delete, oduInterfaceName(odu.id), odu});
    sendEditConfig(nodeName, cfg, demandId, op);
}

void SouthboundAPI::sendToAmplifier(const std::string &nodeName, double gain)
{
    DeviceConfig cfg;
    cfg.lineAmplifiers.push_back({1, gain});
    sendEditConfig(nodeName, cfg, -1, ConnectionOp::Create);
}
