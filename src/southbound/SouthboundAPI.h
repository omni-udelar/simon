//
// OMNeT Optical Network Simulator
//
// SouthboundAPI — Etapa 1
//
// Encapsula la lógica de envío de mensajes de configuración del plano de
// control hacia los nodos de la red (OXC, ROADM, Transponder).
//
// Responsabilidades:
//   - Clasifica PathSteps por tipo de nodo destino
//   - Construye los mensajes ControlPlaneMessage via XMLMessages
//   - Realiza el send() delegando al módulo dueño
//
// Lo que NO hace (intencionalmente en esta etapa):
//   - No gestiona transacciones ni ACKs (Etapa 4)
//   - No define un nuevo tipo de mensaje (Etapa 2)
//   - No involucra al OpticalNodeAgent (Etapa 3)
//

#ifndef __SOUTHBOUND_API_H
#define __SOUTHBOUND_API_H

#include <omnetpp.h>
#include <string>
#include <vector>
#include <map>
#include <cmath>

#include "rsa/RSATypes.h"
#include "common/controlplane/ConfigData.h"
#include "common/BuildTopology.h"
#include "messages/OpticalCtrlMsgTypes.h"
#include "messages/OpticalCtrlMsg_m.h"
#include "rsa/ExplicitLightpath.h"
#include "southbound/AlarmTypes.h"

using namespace omnetpp;

// ---------------------------------------------------------------------------
// Estructura de transacción pendiente
// ---------------------------------------------------------------------------

struct PendingTransaction {
    long        txId;       ///< Identificador único de la transacción
    std::string nodeName;   ///< Nodo destino (ej. "Network.oxc1")
    simtime_t   sentAt;     ///< Tiempo de simulación en que se envió
    int         msgType;    ///< OpticalMsgType (CONFIG, etc.)
    int         demandId = -1;                    ///< service it configures (-1: none)
    ConnectionOp op = ConnectionOp::Create;      ///< what it does to that service
};

/**
 * Receptor de las notificaciones que los dispositivos envían al controlador
 * (alarm-notification y change-notification de OpenROADM).
 */
class ISouthboundListener
{
  public:
    virtual ~ISouthboundListener() = default;
    virtual void onAlarm(const AlarmNotification &alarm) = 0;
    virtual void onChangeNotification(const std::string &nodeId, const ChangeNotification &change) = 0;
    virtual void onTca(const TcaNotification &tca) = 0;
    virtual void onPm(const PmNotification &pm) = 0;
};

/**
 * SouthboundAPI — capa de comunicación entre el controlador y el plano de datos.
 *
 * Es una clase C++ pura (no cSimpleModule). El controlador la instancia
 * como miembro y le delega todo el trabajo de construcción y envío de
 * mensajes southbound.
 *
 * Recibe un puntero al módulo dueño (el controlador) para poder llamar
 * a send() y getModuleByPath() en su contexto.
 */
class SouthboundAPI
{
public:
    /**
     * @param owner   Módulo OMNeT++ que realiza el send() efectivo (el controlador).
     * @param topo    Topología de la red, para resolver gate indices por nombre de nodo.
     * @param grid    Rejilla espectral: los slots de los PathSteps se configuran como frecuencias.
     */
    SouthboundAPI(cSimpleModule *owner, const TopologyData *topo, const explicitlightpath::Grid *grid);

    /**
     * Procesa una lista de PathSteps y envía la configuración correspondiente
     * a cada nodo involucrado (OXC, ROADM y/o Transponder).
     *
     * La usan BaseController::activate() y teardown().
     *
     * @param steps     Lista de pasos de la ruta computada por el RSA.
     * @param demandId  Id de la demanda (para codificar el demand-id del transponder).
     * @param op        Create para establecer la ruta, Delete para desmontarla
     *                  (OXC/ROADM eliminan las conexiones descritas por los pasos y
     *                  los transpondedores desaprovisionan el puerto: láser apagado).
     * @param txPowerDbm Potencia de lanzamiento del servicio (NaN: la del puerto).
     */
    void dispatchPath(const std::vector<PathStep> &steps, int demandId,
                      ConnectionOp op = ConnectionOp::Create, double txPowerDbm = NAN);

    /// Envía la ganancia objetivo (configurada por el plano de control) a un OpticalAmplifier.
    void sendToAmplifier(const std::string &nodeName, double gain);

    /**
     * Sends a transponder the ODU interfaces of a service (ids: the transponder's ODU modules),
     * created or deleted. A refused creation is an rpc-error of the service's transaction, like
     * a refused line port.
     */
    void sendOdus(const std::string &nodeName, const std::vector<ODUServiceConfig> &odus, int demandId, ConnectionOp op);

    /**
     * Notifica a la SouthboundAPI que llegó un ACK para la transacción txId.
     * El controlador llama a este método desde handleMessage() al recibir
     * un ACK (ControlPlaneMessage o OpticalCtrlMsg).
     *
     * @param txId  transactionId del mensaje confirmado.
     * @return true si la transacción estaba pendiente y fue cerrada.
     */
    bool handleAck(long txId);

    /**
     * A device refused the configuration of transaction txId (a NACK): closes the transaction
     * and returns it, so the controller can undo the service it belonged to.
     * @return false if the transaction was not pending.
     */
    bool handleNack(long txId, PendingTransaction &tx);

    /**
     * Decodifica una notificación de un dispositivo (OpticalCtrlMsg ALARM o
     * NOTIFICATION) y la entrega al listener. Libera el payload XML; el
     * mensaje lo sigue siendo del llamador.
     * @return true si el mensaje era una notificación.
     */
    bool handleNotification(OpticalCtrlMsg *msg, ISouthboundListener *listener);

    /// Número de transacciones actualmente pendientes de ACK.
    int pendingCount() const { return static_cast<int>(pendingTx_.size()); }

private:
    cSimpleModule  *owner_;    ///< Módulo dueño — para send() y getModuleByPath()
    const TopologyData *topo_; ///< Topología — para resolver gateNodeIds
    const explicitlightpath::Grid *grid_; ///< Rejilla espectral (slots → frecuencia y anchura)

    std::map<long, PendingTransaction> pendingTx_; ///< Transacciones sin ACK

    /// Registra una transacción como enviada (llamado internamente tras cada send).
    void registerTx(long txId, const std::string &nodeName, int msgType, int demandId = -1,
                    ConnectionOp op = ConnectionOp::Create);

    /// Envía una edit-config a un nodo y registra su transacción.
    void sendEditConfig(const std::string &nodeName, const DeviceConfig &cfg, int demandId, ConnectionOp op);

    /// Envía configuración a un OXC o ROADM: NMC-CTPs y roadm-connections.
    void sendToSwitchingNode(const std::string &nodeName,
                             const std::vector<PathStep> &steps,
                             int demandId, ConnectionOp op);

    /// Envía configuración a un Transponder: la interfaz OTSi de su puerto de línea.
    void sendToTransponder(const std::string &nodeName,
                           const PathStep &step,
                           int demandId, ConnectionOp op, double txPowerDbm);

    /// Centro (THz) y anchura (GHz) del bloque de slots de un PathStep.
    double frequencyTHz(const PathStep &step) const;
    double widthGHz(const PathStep &step) const;
};

#endif // __SOUTHBOUND_API_H
