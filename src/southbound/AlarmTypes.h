//
// OMNeT Optical Network Simulator
//
// AlarmTypes.h — fault reporting types shared by the data plane, the node
// agent and the controller.
//
// The names follow the OpenROADM YANG models:
//   - org-openroadm-alarm   : alarm-notification (probable cause, resource,
//                             severity, direction, location, raise time)
//   - org-openroadm-device  : change-notification (operational state changes)
//
// Data-plane elements report a condition by emitting the "opticalAlarm" signal
// with an OpticalAlarmEvent. The OpticalNodeAgent of the node listens to it,
// builds the alarm-notification and sends it to the controller.
//

#ifndef __SOUTHBOUND_ALARM_TYPES_H
#define __SOUTHBOUND_ALARM_TYPES_H

#include <omnetpp.h>
#include <string>

using namespace omnetpp;

// ---------------------------------------------------------------------------
// Enumerations (OpenROADM tags)
// ---------------------------------------------------------------------------

enum class ProbableCause {
    LossOfSignal,     ///< lossOfSignal: no light at all on the OTS (payload + OSC)
    LossOfSignalOSC,  ///< lossOfSignalOSC: no light on the OSC receiver
    PortLossOfLight   ///< portLossOfLight: no light on a transponder line port
};

enum class AlarmSeverity { Critical, Major, Minor, Warning, Clear };

enum class ResourceType { Port, Interface };

enum class AlarmDirection { Rx, Tx };

enum class AlarmLocation { NearEnd, FarEnd };

enum class OperationalState { InService, OutOfService };

inline const char *toString(ProbableCause c)
{
    switch (c) {
        case ProbableCause::LossOfSignal:    return "lossOfSignal";
        case ProbableCause::LossOfSignalOSC: return "lossOfSignalOSC";
        case ProbableCause::PortLossOfLight: return "portLossOfLight";
    }
    return "";
}

inline const char *toString(AlarmSeverity s)
{
    switch (s) {
        case AlarmSeverity::Critical: return "critical";
        case AlarmSeverity::Major:    return "major";
        case AlarmSeverity::Minor:    return "minor";
        case AlarmSeverity::Warning:  return "warning";
        case AlarmSeverity::Clear:    return "clear";
    }
    return "";
}

inline const char *toString(ResourceType r)
{
    return r == ResourceType::Port ? "port" : "interface";
}

inline const char *toString(AlarmDirection d)
{
    return d == AlarmDirection::Rx ? "rx" : "tx";
}

inline const char *toString(AlarmLocation l)
{
    return l == AlarmLocation::NearEnd ? "nearEnd" : "farEnd";
}

inline const char *toString(OperationalState s)
{
    return s == OperationalState::InService ? "inService" : "outOfService";
}

inline ProbableCause probableCauseFromString(const std::string &s)
{
    if (s == "lossOfSignalOSC") return ProbableCause::LossOfSignalOSC;
    if (s == "portLossOfLight") return ProbableCause::PortLossOfLight;
    if (s == "lossOfSignal")    return ProbableCause::LossOfSignal;
    throw cRuntimeError("Unknown probable cause '%s'", s.c_str());
}

inline AlarmSeverity alarmSeverityFromString(const std::string &s)
{
    if (s == "critical") return AlarmSeverity::Critical;
    if (s == "major")    return AlarmSeverity::Major;
    if (s == "minor")    return AlarmSeverity::Minor;
    if (s == "warning")  return AlarmSeverity::Warning;
    if (s == "clear")    return AlarmSeverity::Clear;
    throw cRuntimeError("Unknown alarm severity '%s'", s.c_str());
}

inline ResourceType resourceTypeFromString(const std::string &s)
{
    return s == "interface" ? ResourceType::Interface : ResourceType::Port;
}

inline AlarmDirection alarmDirectionFromString(const std::string &s)
{
    return s == "tx" ? AlarmDirection::Tx : AlarmDirection::Rx;
}

inline AlarmLocation alarmLocationFromString(const std::string &s)
{
    return s == "farEnd" ? AlarmLocation::FarEnd : AlarmLocation::NearEnd;
}

inline OperationalState operationalStateFromString(const std::string &s)
{
    return s == "outOfService" ? OperationalState::OutOfService : OperationalState::InService;
}

// ---------------------------------------------------------------------------
// OTS interface naming
// ---------------------------------------------------------------------------
// An OTS interface is supported by the node input port that terminates the
// span ("in[k]" of a ROADM degree or of an inline EDFA). Its name carries the
// port so the controller can map the alarm to its link.

inline std::string otsInterfaceName(const std::string &port)
{
    return "OTS-" + port;
}

/// Port supporting an OTS interface, or "" if the name is not an OTS interface
inline std::string portFromOtsInterfaceName(const std::string &interfaceName)
{
    const std::string prefix = "OTS-";
    if (interfaceName.compare(0, prefix.size(), prefix) != 0)
        return "";
    return interfaceName.substr(prefix.size());
}

// ---------------------------------------------------------------------------
// SBI payloads (typed form of the XML notifications)
// ---------------------------------------------------------------------------

/// org-openroadm-alarm:alarm-notification
struct AlarmNotification {
    std::string id;                 ///< Same id for the raise and its clear
    std::string nodeId;             ///< resource/device/node-id
    ResourceType resourceType = ResourceType::Port;
    std::string circuitPackName;    ///< port resource: circuit-pack-name
    std::string portName;           ///< port resource: port-name
    std::string interfaceName;      ///< interface resource: interface-name
    ProbableCause cause = ProbableCause::LossOfSignal;
    AlarmDirection direction = AlarmDirection::Rx;
    AlarmLocation location = AlarmLocation::NearEnd;
    simtime_t raiseTime;
    AlarmSeverity severity = AlarmSeverity::Critical;

    bool isClear() const { return severity == AlarmSeverity::Clear; }

    /// Node port the alarm refers to (port resource, or the port supporting an OTS interface)
    std::string resourcePort() const
    {
        return resourceType == ResourceType::Port ? portName : portFromOtsInterfaceName(interfaceName);
    }
};

/// OTSi interface on a transponder line port, e.g. "OTSI-lineIn[0]"
inline std::string otsiInterfaceName(const std::string &port)
{
    return "OTSI-" + port;
}

/// Port supporting an OTSi interface, or "" if the name is not an OTSi interface
inline std::string portFromOtsiInterfaceName(const std::string &interfaceName)
{
    const std::string prefix = "OTSI-";
    if (interfaceName.compare(0, prefix.size(), prefix) != 0)
        return "";
    return interfaceName.substr(prefix.size());
}

/// Line port index k of an OTSi interface "OTSI-lineIn[k]", or -1
inline int linePortFromOtsiInterfaceName(const std::string &interfaceName)
{
    const std::string port = portFromOtsiInterfaceName(interfaceName);
    const std::string prefix = "lineIn[";
    if (port.compare(0, prefix.size(), prefix) != 0 || port.back() != ']')
        return -1;
    return std::atoi(port.c_str() + prefix.size());
}

/// ODU interface of a transponder's ODU module j (the circuit pack odu[j]), e.g. "ODU-odu[1]"
inline std::string oduInterfaceName(int odu)
{
    return "ODU-odu[" + std::to_string(odu) + "]";
}

/// ODU module an ODU interface is on, or -1 if the name is not an ODU interface
inline int oduFromInterfaceName(const std::string &interfaceName)
{
    const std::string prefix = "ODU-odu[";
    if (interfaceName.compare(0, prefix.size(), prefix) != 0 || interfaceName.back() != ']')
        return -1;
    return std::atoi(interfaceName.c_str() + prefix.size());
}

/// NMC-CTP interface on a ROADM or OXC port at a channel centre (THz), e.g. "NMC-add[0]-191.625"
inline std::string nmcInterfaceName(const std::string &port, double frequencyTHz)
{
    char frequency[32];
    snprintf(frequency, sizeof(frequency), "%.9g", frequencyTHz);
    return "NMC-" + port + "-" + frequency;
}

/// roadm-connection from one NMC-CTP to another
inline std::string roadmConnectionName(const std::string &srcIf, const std::string &dstIf)
{
    return srcIf + "-to-" + dstIf;
}

/// Datastore path of an interface's operational state
inline std::string interfaceStateTarget(const std::string &interfaceName)
{
    return "/org-openroadm-device:org-openroadm-device/interface[name='" + interfaceName + "']/operational-state";
}

/// org-openroadm-device:change-notification (reduced to an operational state change)
struct ChangeNotification {
    simtime_t changeTime;
    std::string changedBy;          ///< changed-by/server-id
    std::string target;             ///< edit/target (datastore path)
    std::string operation = "merge";
    OperationalState operationalState = OperationalState::InService;

    /// Interface the change is about, or "" for the device itself
    std::string interfaceName() const
    {
        const std::string open = "interface[name='";
        size_t start = target.find(open);
        if (start == std::string::npos)
            return "";
        start += open.size();
        size_t end = target.find("']", start);
        return end == std::string::npos ? "" : target.substr(start, end - start);
    }
};

/// A device's current PM value on a port (here: the OSC powers the controller derives span loss from)
struct PmNotification {
    simtime_t time;
    std::string nodeId;
    std::string port;               ///< node port, e.g. "out[1]", "in[0]"
    std::string pmType;             ///< "opticalPowerOutputOSC" or "opticalPowerInputOSC"
    double value = 0;               ///< dBm
};

/// Threshold-crossing alert on a PM of an interface (OpenROADM TCA, reduced to one PM type)
struct TcaNotification {
    simtime_t time;
    std::string nodeId;
    std::string interfaceName;      ///< e.g. "OTSI-lineIn[0]"
    std::string pmType = "preFECbitErrorRate";
    bool raised = true;             ///< true: crossed above the high threshold; false: back below the low one
    double value = 0;               ///< the PM value that crossed
    double threshold = 0;           ///< the threshold it crossed
};

// ---------------------------------------------------------------------------
// Data plane → node agent
// ---------------------------------------------------------------------------

/// Signal emitted by data-plane elements when a fault condition is raised or cleared
constexpr const char *OPTICAL_ALARM_SIGNAL_NAME = "opticalAlarm";

/// Signal emitted by data-plane elements when an interface changes operational state
constexpr const char *OPTICAL_STATE_SIGNAL_NAME = "opticalStateChange";

/// Signal emitted by data-plane elements when a PM crosses a provisioned threshold
constexpr const char *OPTICAL_TCA_SIGNAL_NAME = "opticalTca";

/// Payload of the opticalTca signal
class OpticalTcaEvent : public cObject
{
  public:
    std::string interfaceName;
    std::string pmType = "preFECbitErrorRate";
    bool raised = true;
    double value = 0;
    double threshold = 0;

    virtual std::string str() const override
    {
        char buf[64];
        snprintf(buf, sizeof(buf), " = %.3g (threshold %.3g)", value, threshold);
        return std::string(raised ? "TCA RAISE " : "TCA CLEAR ") + pmType + " on " + interfaceName + buf;
    }
};

/// Signal emitted by data-plane elements when a PM they monitor takes a new value
constexpr const char *OPTICAL_PM_SIGNAL_NAME = "opticalPm";

/// Payload of the opticalPm signal
class OpticalPmEvent : public cObject
{
  public:
    std::string port;
    std::string pmType;
    double value = 0;

    virtual std::string str() const override
    {
        char buf[64];
        snprintf(buf, sizeof(buf), " = %.2f dBm", value);
        return pmType + " on " + port + buf;
    }
};

/// Emit an OSC power PM of a node port
inline void emitOscPower(cComponent *source, simsignal_t signal, const std::string &port, bool output, double dbm)
{
    OpticalPmEvent event;
    event.port = port;
    event.pmType = output ? "opticalPowerOutputOSC" : "opticalPowerInputOSC";
    event.value = dbm;
    source->emit(signal, &event);
}

/// Payload of the opticalStateChange signal
class OpticalStateEvent : public cObject
{
  public:
    std::string interfaceName;  ///< e.g. "OTSI-lineIn[0]"
    OperationalState state = OperationalState::InService;

    virtual std::string str() const override { return interfaceName + " " + toString(state); }
};

/// Payload of the opticalAlarm signal
class OpticalAlarmEvent : public cObject
{
  public:
    ProbableCause cause = ProbableCause::LossOfSignal;
    ResourceType resourceType = ResourceType::Port;
    std::string circuitPack;    ///< e.g. "wss[1]", "transceiver[0]", "core"
    std::string port;           ///< node port, e.g. "in[1]", "lineIn[0]"
    bool raise = true;          ///< true = condition raised, false = cleared

    /// Interface name for interface resources (empty for ports)
    std::string interfaceName() const
    {
        return resourceType == ResourceType::Interface ? otsInterfaceName(port) : "";
    }

    virtual std::string str() const override
    {
        return std::string(raise ? "RAISE " : "CLEAR ") + toString(cause) + " on " + port;
    }
};

#endif // __SOUTHBOUND_ALARM_TYPES_H
