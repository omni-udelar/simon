//
// OMNeT Optical Network Simulator
//

#pragma once

#include "common.h"
#include "xponder/otn/OtnTypes.h"
#include <cmath>
#include <string>
#include <vector>

/// What a controller does to a service on the devices (SouthboundAPI)
enum class ConnectionOp { Create, Delete };

/// A launch power that returns the port to its own (the provisioned one is removed)
constexpr double TX_POWER_DEFAULT = INFINITY;

// --- OTN interfaces (OpenROADM otu and odu interface containers) ---
struct OTUServiceConfig {
    int id;                      ///< line port
    bool hasRate = false;        ///< false: the rate follows the operational mode (OTU4 until one is set)
    OtuSpec rate;
    std::string txSAPI, txDAPI, expSAPI, expDAPI;
};

/// A low-order ODU on a line port (ODU-TTP-CTP) and the client it carries
struct ODUServiceConfig {
    int id;                      ///< ODU module index; it belongs to OTU id / numODUPerOTU
    OduSpec rate;
    bool hasMapping = false;     ///< false: the rate's default client mapping
    ClientMapping mapping = ClientMapping::GFP_F;
    int expPayloadType = -1;     ///< -1: the payload type of its own mapping
    std::string txSAPI, txDAPI, expSAPI, expDAPI;
    int parentOTU = 0;
    int tributaryPort = 0;              ///< parent-odu-allocation trib-port-number; 0: its index in the OTU + 1
    std::vector<int> tributarySlots;    ///< trib-slots or opucn-trib-slots; empty: the lowest free ones
    std::vector<int> clientPorts;
};

// --- OTN init-time config ---
struct OTNConfig {
    std::vector<OTUServiceConfig> otus;
    std::vector<ODUServiceConfig> odus;
    bool derived = false;        ///< no ODU was configured: the transponder sizes them to the OTU
};

// --- OpenROADM device configuration: the payload of an edit-config ---
// Only the objects and leaves the devices use (docs/specification-sources.md, Southbound
// provisioning). Each object is merged (created, or updated if it exists) or deleted.

/// NETCONF edit-config operation on one object (RFC 6241 section 7.2)
enum class EditOp { Merge, Delete };

/// Interface of type networkMediaChannelConnectionTerminationPoint on a ROADM or OXC port
struct NmcCtpInterface {
    EditOp op = EditOp::Merge;
    std::string name;            ///< NMC-<port>-<frequency>
    std::string supportingPort;  ///< node port: in[k], out[k], add[i] or drop[i]
    double frequencyTHz = 0;     ///< nmc-ctp/frequency: the channel centre
    double widthGHz = 0;         ///< nmc-ctp/width
};

/// roadm-connections entry: a unidirectional cross-connect between two NMC-CTPs
struct RoadmConnection {
    EditOp op = EditOp::Merge;
    std::string name;            ///< connection-name: <src-if>-to-<dst-if>
    std::string srcIf;           ///< source/src-if
    std::string dstIf;           ///< destination/dst-if
};

/// Interface of type otsi on a transponder line port. Creating it lights the laser; deleting it
/// switches it off and returns the port to its defaults.
struct OtsiInterface {
    EditOp op = EditOp::Merge;
    std::string name;            ///< OTSI-lineIn[k]: line port k, as the notifications name it
    double frequencyTHz = 0;     ///< otsi/frequency
    std::string operationalMode; ///< otsi/optical-operational-mode: sets rate, modulation and baud
    double txPowerDbm = NAN;     ///< otsi/transmit-power; NaN: left as it is; TX_POWER_DEFAULT: deleted (the port's own)
    int demandId = -1;           ///< SimON extension: the service the laser carries (-1: none)
    double preFecBerTcaHigh = 0; ///< SimON extension: pre-FEC BER TCA thresholds (0: no TCA)
    double preFecBerTcaLow = 0;
};

/// Interface of type otnOdu: a low-order ODU of a transponder line port
struct OduInterface {
    EditOp op = EditOp::Merge;
    std::string name;            ///< ODU-odu[j]: the transponder's ODU j
    ODUServiceConfig odu;        ///< its odu leaves (id: j); only the id on a delete
};

/// line-amplifier entry of an in-line amplifier
struct LineAmplifier {
    int ampNumber = 1;
    double targetGain = 0;       ///< target-gain (dB)
};

/// The org-openroadm-device objects of one edit-config
struct DeviceConfig {
    std::vector<NmcCtpInterface> nmcCtps;
    std::vector<RoadmConnection> roadmConnections;
    std::vector<OtsiInterface> otsis;
    std::vector<OduInterface> odus;
    std::vector<LineAmplifier> lineAmplifiers;
};
