//
// OMNeT Optical Network Simulator
//
// OpticalCtrlMsg — Etapa 2
//
// Nuevo tipo de mensaje con semántica explícita para el protocolo
// de control entre el PCE (controlador) y el plano de datos (nodos).
//
// Convive con ControlPlaneMessage: la SouthboundAPI lo produce,
// el OpticalNodeAgent (Etapa 3) lo consumirá y lo traducirá al
// ControlPlaneMessage que ya entienden los nodos existentes.
//
// Campos:
//   transactionId — identificador único de la transacción de control.
//                   Permite correlacionar CONFIG enviados con ACK/NACK
//                   recibidos. Generado por la SouthboundAPI.
//
//   headerType    — tipo semántico del mensaje:
//                   0 = CONFIG       → configurar un nodo (instalar ruta/slot)
//                   1 = NOTIFICATION → evento informativo del nodo al PCE
//                   2 = DISCOVERY    → solicitud/respuesta de topología
//                   3 = ALARM        → fallo o condición de error en el nodo
//
//   payload       — XML de configuración (igual que en ControlPlaneMessage).
//                   Mantiene la compatibilidad con XMLMessages..cc.
//
//   srcNodeId     — nombre/ID del módulo que originó el mensaje.
//   dstNodeId     — nombre/ID del módulo destino.
//
//   isAck         — true si es una respuesta positiva (ACK).
//   isNack        — true si es una respuesta negativa (NACK).
//                   Solo uno de los dos puede ser true a la vez.
//

import inet.common.packet.chunk.Chunk;
import inet.common.packet.Packet;

// Enum para los tipos de cabecera (headerType)
// Se define como un int para compatibilidad con versiones anteriores.
// Constantes definidas en OpticalCtrlMsg.h como enums C++.

class OpticalCtrlMsg extends inet::Packet
{
    long transactionId = -1;   // -1 = sin transacción asignada
    int  headerType    = 0;    // 0 = CONFIG (default)

    cXMLElement *payload = nullptr;

    string srcNodeId;          // módulo origen (ej. "Network.controller")
    string dstNodeId;          // módulo destino (ej. "Network.oxc1")

    bool isAck  = false;
    bool isNack = false;
}
