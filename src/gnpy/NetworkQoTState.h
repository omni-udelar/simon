//
// OMNeT Optical Network Simulator — GNPy Integration
//
// NetworkQoTState.h — Persistent network-wide QoT state.
//
// Stores per-channel physical state (signal, ASE, NLI, CD, PMD) at every node
// in the network, organized by degree (direction).  Maintains a registry of
// active lightpaths and the span topology used by QoT_update() for
// network-wide propagation with inter-channel NLI effects.
//
// Data flow:
//   QoTEvaluator registers/removes lightpaths here.
//   QoTEngine::QoT_update() reads span topology + channel assignments,
//   propagates through GNPy, and writes back updated ChannelStates.
//

#ifndef __NETWORK_QOT_STATE_H
#define __NETWORK_QOT_STATE_H

#include "oos_features.h"
#ifdef GNPY_INTEGRATION

#include "gnpy/QoTEngine.h"
#include <cmath>
#include <map>
#include <omnetpp.h>
#include <set>
#include <string>
#include <vector>

using namespace omnetpp;

// Per-channel physical state at any point in the network.
// All values are in GNPy's internal SI units (Watts, seconds).
struct ChannelState {
    int slotIndex = -1;          // Frequency slot from RSA (0-based)
    double frequencyHz = 0;      // Center frequency (Hz)
    double signalW = 0;          // Signal power (Watts)
    double aseW = 0;             // Accumulated ASE noise (Watts)
    double nliW = 0;             // Accumulated NLI noise (Watts)
    double cdSM = 0;             // Chromatic dispersion (s/m, GNPy internal)
    double pmdS = 0;             // PMD (seconds, GNPy internal)
    int demandId = -1;           // Owning lightpath
    double baudRate = 32e9;      // Channel baud rate (Hz)
    double txOsnr = 40.0;        // TX OSNR (dB)
    double slotWidthHz = 37.5e9; // Allocated spectral width (Hz) — per RSA

    // Derived metrics
    double gsnrDb() const
    {
        double noise = aseW + nliW;
        if (noise > 0 && signalW > 0)
            return 10.0 * std::log10(signalW / noise);
        return 99.0;
    }
    double osnrDb() const
    {
        if (aseW > 0 && signalW > 0)
            return 10.0 * std::log10(signalW / aseW);
        return 99.0;
    }
    double cdPsNm() const { return cdSM * 1e3; }
    double pmdPs() const { return pmdS * 1e12; }
};

// QoT state at a network node, organized by degree (direction).
// "degree" is identified by the UID of the adjacent element (fiber or transceiver).
struct NodeQoTState {
    std::string nodeUid;
    std::string nodeType; // "Transceiver", "OXC", "ROADM"

    // Per-degree channel states (degree_uid → slot_index → ChannelState)
    // inputChannels: channels arriving at this node from a given degree
    // outputChannels: channels leaving this node toward a given degree
    std::map<std::string, std::map<int, ChannelState>> inputChannels;
    std::map<std::string, std::map<int, ChannelState>> outputChannels;

    void clear()
    {
        inputChannels.clear();
        outputChannels.clear();
    }
};

// Registered active lightpath (from RSA allocation).
struct ActiveLightpath {
    int demandId = -1;
    std::string src;
    std::string dst;
    std::vector<QoTElementDesc> elements; // Element chain (from RSA path)
    std::vector<int> assignedSlots;       // Frequency slots from RSA
    std::string modulationName; // e.g. "QPSK", "16QAM" (set by RSA)
    std::string operationalMode; // OpenROADM operational mode (set by RSA)
    double txPowerDbm = 0.0;
    double baudRate = 32e9;
    double rollOff = 0.15;
    double txOsnr = 40.0;

    // Per-element metrics (updated by QoT_update)
    std::vector<ElementQoTMetrics> perElementMetrics;
    double finalGsnrDb = -99.0;
    double finalOsnrDb = -99.0;
    ModeQoT modeQoT;                 // against operationalMode
    bool feasible = false;
    bool previouslyFeasible = false; // For degradation detection
};

// Directed span between two switching nodes.
// Contains the ordered list of internal elements (fibers, EDFAs) and
// the set of frequency slots currently active on this span.
struct SpanInfo {
    std::string srcNode;                          // Source switching node UID (Roadm/Transceiver)
    std::string dstNode;                          // Destination switching node UID
    std::string srcDegree;                        // Output degree at source node
    std::string dstDegree;                        // Input degree at destination node
    std::vector<QoTElementDesc> internalElements; // Fiber segments + EDFAs in order
    std::set<int> activeDemandIds;                // Demand IDs with channels on this span
};

// QoTUpdateResult is defined in QoTEngine.h

// Snapshot of network-wide QoT at one point in simulation time.
// Captured after every QoT_update() call so that time-series can be
// exported to CSV and OMNeT++ vectors.  Stores the full per-node
// channel state so the user can see how QoT at each physical node
// evolves as demands are added/removed.
struct QoTSnapshot {
    simtime_t timestamp;      // OMNeT++ simulation time
    int triggeringDemandId;   // Demand that triggered this update
    std::string triggerType;  // "allocation" or "teardown"
    int activeLightpathCount; // Number of active lightpaths at this point

    // Per-lightpath end-to-end summary
    struct LightpathSnapshot {
        int demandId;
        std::string src, dst;
        double finalGsnrDb;
        double finalOsnrDb;
        double marginDb;     // OSNR minus the mode's required OSNR (0.1 nm)
        bool feasible;
        int numSlots = 0;            // Number of assigned flexi-grid slots
        int slotStart = 0;           // First assigned slot index
        int slotEnd = 0;             // Last assigned slot index
        double requiredOsnrDb = NAN; // The mode's required OSNR (0.1 nm)
        std::string modulationName;  // e.g. "QPSK", "16QAM"
    };
    std::vector<LightpathSnapshot> lightpathSnapshots;

    // Per-node, per-channel physical state (full SI dump at this timestamp).
    // Keyed by node_uid → degree → slot → ChannelState.
    // This is a deep copy of NetworkQoTState::nodeStates at snapshot time.
    std::map<std::string, NodeQoTState> nodeStates;

    // Per-element channel states (deep copy of NetworkQoTState::elementStates).
    // Key = demandId (active) or -(probeIndex+1) (probes).
    // Covers every element (Fiber, Edfa, Roadm, Transceiver) — not just switching nodes.
    std::map<std::string, std::map<int, ChannelState>> elementStates;

    // Element type lookup (deep copy of NetworkQoTState::elementTypes).
    std::map<std::string, std::string> elementTypes;

    // Element order within each demand's element chain: (demandId, elemUid) → position.
    // Populated from activeLightpaths at snapshot time so CSV export can reconstruct
    // the physical ordering even after lightpaths have been torn down.
    std::map<std::pair<int, std::string>, int> elementOrder;

    // Per-EDFA gain state at snapshot time.
    struct EdfaGainSnapshot {
        std::string uid;        // EDFA element UID
        std::string spanKey;    // "srcNode->dstNode"
        double gainTargetDb;    // Original gain from XML
        double effectiveGainDb; // Gain actually used (= optimized if auto-design, else gainTarget)
        double outVoaDb;        // Output VOA
        double deltaPDb;        // Power deviation
    };
    std::vector<EdfaGainSnapshot> edfaGains;
    bool amplifiersOptimized = false;

    // EDFA saturation events detected during this snapshot's propagation.
    std::vector<EdfaSaturationEvent> saturationEvents;

    // AGC convergence info for this snapshot's propagation.
    int agcIterations = 1;           ///< Number of AGC iterations that ran
    double agcMaxGainChangeDb = 0.0; ///< Max gain change at convergence (dB)
};

// Top-level persistent network QoT state.
// Owned by QoTEvaluator; modified by QoTEngine::QoT_update().
class NetworkQoTState
{
  public:
    // Physical network state at each node
    std::map<std::string, NodeQoTState> nodeStates;

    // Per-element channel states: element_uid → key → ChannelState.
    // Key = demandId (positive) for active channels, -(probeIndex+1) for probes.
    // Using demandId ensures each demand gets its own entry at shared elements
    // (e.g., ROADM nodes where multiple demands pass through on different degrees).
    // Populated by propagateSpan() during QoT_update(). Covers Fiber, Edfa,
    // Transceiver, and Roadm — every element in every lightpath's chain.
    std::map<std::string, std::map<int, ChannelState>> elementStates;

    // Element type lookup: element_uid → type string ("Fiber","Edfa","Roadm","Transceiver")
    std::map<std::string, std::string> elementTypes;

    // Span topology: key = "srcUid->dstUid"
    std::map<std::string, SpanInfo> spans;

    // Active services indexed by demand ID
    std::map<int, ActiveLightpath> activeLightpaths;

    // Full history of all QoT_update snapshots (one per call)
    std::vector<QoTSnapshot> history;

    // Register a new lightpath (after RSA assigns path + spectrum).
    // Also updates span channel maps.
    void registerLightpath(int demandId, const ActiveLightpath &lp);

    // Remove a lightpath (on teardown or rollback).
    // Also updates span channel maps.
    void removeLightpath(int demandId);

    // Rebuild span topology and channel assignments from all active lightpaths.
    // Called internally by register/remove, or explicitly after bulk changes.
    void rebuildSpanChannelMap();

    // Capture a QoTSnapshot from the current activeLightpaths state.
    // Called by QoTEvaluator after every QoT_update() return.
    // Optional EDFA optimization data and saturation events are stored for export.
    void takeSnapshot(simtime_t time, int demandId, const std::string &triggerType,
                      bool amplifiersOptimized = false,
                      const std::vector<EdfaOptimizationInfo> &edfaChanges = {},
                      const std::vector<EdfaSaturationEvent> &saturationEvents = {},
                      int agcIterations = 1,
                      double agcMaxGainChangeDb = 0.0);

    // Reset all state (for re-initialization).
    void clear();

    // Accessors
    bool hasLightpath(int demandId) const
    {
        return activeLightpaths.count(demandId) > 0;
    }

    // Return demand IDs where (previouslyFeasible && !feasible).
    std::vector<int> getDegradedLightpaths() const;

    // Return demand IDs where (!previouslyFeasible && feasible).
    std::vector<int> getImprovedLightpaths() const;

  private:
    // Build spans from a single lightpath's element chain.
    // Spans are segments between consecutive switching nodes
    // (Transceiver, Roadm).
    void buildSpansFromLightpath(const ActiveLightpath &lp);

    // Generate span key from source and destination UIDs.
    /// A span is keyed by its ends and the first element it leaves through: two switching
    /// nodes joined by parallel fibers have one span per fiber
    static std::string spanKey(const std::string &src, const std::string &dst, const std::string &srcDegree = "")
    {
        return srcDegree.empty() ? src + "->" + dst : src + "->" + dst + " via " + srcDegree;
    }
};

#endif // GNPY_INTEGRATION
#endif // __NETWORK_QOT_STATE_H
