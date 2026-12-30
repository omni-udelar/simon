#ifndef __OPTICAL_CTRL_MSG_TYPES_H
#define __OPTICAL_CTRL_MSG_TYPES_H

//
// OMNeT Optical Network Simulator
//
// OpticalCtrlMsgTypes.h — Etapa 2
//
// Constantes y utilidades C++ compañeras de OpticalCtrlMsg.msg.
// Este header NO depende de OMNeT++ directamente — puede ser incluido
// por cualquier módulo sin arrastrar dependencias pesadas.
//

#include <atomic>
#include <cstdint>
#include <string>

// ---------------------------------------------------------------------------
// Tipos de mensaje (headerType)
// ---------------------------------------------------------------------------

enum class OpticalMsgType : int {
    CONFIG       = 0,   ///< Configurar un nodo (instalar ruta/slot)
    NOTIFICATION = 1,   ///< Evento informativo del nodo → PCE
    DISCOVERY    = 2,   ///< Solicitud/respuesta de topología
    ALARM        = 3    ///< Fallo o condición de error en el nodo
};

// Conversión a string para logs
inline const char *opticalMsgTypeName(int t)
{
    switch (static_cast<OpticalMsgType>(t)) {
        case OpticalMsgType::CONFIG:       return "CONFIG";
        case OpticalMsgType::NOTIFICATION: return "NOTIFICATION";
        case OpticalMsgType::DISCOVERY:    return "DISCOVERY";
        case OpticalMsgType::ALARM:        return "ALARM";
        default:                           return "UNKNOWN";
    }
}

// ---------------------------------------------------------------------------
// Generador de transactionId único y monotónico
// ---------------------------------------------------------------------------

/// Devuelve un nuevo transactionId globalmente único (thread-safe).
/// Arranca en 1; el valor 0 o -1 se reservan como "sin transacción".
inline long nextTransactionId()
{
    static std::atomic<long> counter{1};
    return counter.fetch_add(1, std::memory_order_relaxed);
}

#endif // __OPTICAL_CTRL_MSG_TYPES_H
