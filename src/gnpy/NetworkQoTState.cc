//
// OMNeT Optical Network Simulator — GNPy Integration
//
// NetworkQoTState.cc — Persistent network QoT state management.
//
// Implements lightpath registration/removal, span topology construction
// from element chains, and degradation detection queries.
//

#include "gnpy/NetworkQoTState.h"
#ifdef GNPY_INTEGRATION

#include <omnetpp.h>
#include <algorithm>

using namespace omnetpp;

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

void NetworkQoTState::registerLightpath(int demandId, const ActiveLightpath &lp)
{
    // Store (or overwrite) the lightpath
    activeLightpaths[demandId] = lp;
    activeLightpaths[demandId].demandId = demandId;

    // Rebuild all spans from scratch (simple and correct; lightpath count is small)
    rebuildSpanChannelMap();

    EV_INFO << "NetworkQoTState: registered lightpath " << demandId
            << " (" << lp.src << " → " << lp.dst
            << ", " << lp.elements.size() << " elements, "
            << lp.assignedSlots.size() << " slots)" << std::endl;
}

void NetworkQoTState::removeLightpath(int demandId)
{
    auto it = activeLightpaths.find(demandId);
    if (it == activeLightpaths.end()) {
        EV_WARN << "NetworkQoTState: cannot remove unknown lightpath " << demandId << std::endl;
        return;
    }

    activeLightpaths.erase(it);
    rebuildSpanChannelMap();

    EV_INFO << "NetworkQoTState: removed lightpath " << demandId
            << " (" << activeLightpaths.size() << " remaining)" << std::endl;
}

// ---------------------------------------------------------------------------
// Span Topology Construction
// ---------------------------------------------------------------------------

void NetworkQoTState::rebuildSpanChannelMap()
{
    // Clear existing spans and node states
    spans.clear();
    nodeStates.clear();

    // Rebuild from all active lightpaths
    for (const auto &[demandId, lp] : activeLightpaths) {
        buildSpansFromLightpath(lp);
    }
}

void NetworkQoTState::buildSpansFromLightpath(const ActiveLightpath &lp)
{
    // Walk the element chain and identify spans.
    // A "span" is the segment between two consecutive switching nodes
    // (Transceiver or Roadm), containing Fiber and Edfa elements.

    std::string currentSwitchUid;
    std::string currentSwitchType;
    std::vector<QoTElementDesc> currentInternalElements;

    for (size_t i = 0; i < lp.elements.size(); i++) {
        const auto &elem = lp.elements[i];

        bool isSwitchNode = (elem.type == "Transceiver" || elem.type == "Roadm");

        if (isSwitchNode) {
            // Ensure this node has a NodeQoTState entry
            if (nodeStates.find(elem.uid) == nodeStates.end()) {
                NodeQoTState ns;
                ns.nodeUid = elem.uid;
                ns.nodeType = elem.type;
                nodeStates[elem.uid] = ns;
            }

            if (!currentSwitchUid.empty() && !currentInternalElements.empty()) {
                // Close the current span: currentSwitch → elem
                std::string key = spanKey(currentSwitchUid, elem.uid, currentInternalElements.front().uid);

                if (spans.find(key) == spans.end()) {
                    SpanInfo span;
                    span.srcNode = currentSwitchUid;
                    span.dstNode = elem.uid;
                    // Degree UIDs: first/last internal element
                    span.srcDegree = currentInternalElements.front().uid;
                    span.dstDegree = currentInternalElements.back().uid;
                    span.internalElements = currentInternalElements;
                    spans[key] = span;
                }

                // Record this demand on the span
                spans[key].activeDemandIds.insert(lp.demandId);
            }

            // Start a new span from this switching node
            currentSwitchUid = elem.uid;
            currentSwitchType = elem.type;
            currentInternalElements.clear();
        } else {
            // Fiber or Edfa: accumulate as internal elements of current span
            currentInternalElements.push_back(elem);
        }
    }
}

// ---------------------------------------------------------------------------
// State Management
// ---------------------------------------------------------------------------

void NetworkQoTState::takeSnapshot(simtime_t time, int demandId, const std::string &triggerType,
                                   bool amplifiersOptimized,
                                   const std::vector<EdfaOptimizationInfo> &edfaChanges,
                                   const std::vector<EdfaSaturationEvent> &saturationEvents,
                                   int agcIterations,
                                   double agcMaxGainChangeDb)
{
    QoTSnapshot snap;
    snap.timestamp = time;
    snap.triggeringDemandId = demandId;
    snap.triggerType = triggerType;
    snap.activeLightpathCount = (int)activeLightpaths.size();

    // Per-lightpath end-to-end summary
    for (const auto &[id, lp] : activeLightpaths) {
        QoTSnapshot::LightpathSnapshot ls;
        ls.demandId = id;
        ls.src = lp.src;
        ls.dst = lp.dst;
        ls.finalGsnrDb = lp.finalGsnrDb;
        ls.finalOsnrDb = lp.finalOsnrDb;
        ls.marginDb = lp.modeQoT.marginDb;
        ls.feasible = lp.feasible;
        if (!lp.assignedSlots.empty()) {
            ls.numSlots = (int)lp.assignedSlots.size();
            ls.slotStart = *std::min_element(lp.assignedSlots.begin(), lp.assignedSlots.end());
            ls.slotEnd = *std::max_element(lp.assignedSlots.begin(), lp.assignedSlots.end());
        }
        ls.requiredOsnrDb = lp.modeQoT.requiredOsnrDb;
        ls.modulationName = lp.modulationName;
        snap.lightpathSnapshots.push_back(ls);
    }

    // Deep copy of ALL node states — this is the full per-node SI dump.
    // QoT_update() re-evaluates the entire network (all spans, all channels),
    // so every node's state reflects the current loading.
    snap.nodeStates = nodeStates;

    // Deep copy of element-level states (Fiber, Edfa, Roadm, Transceiver).
    snap.elementStates = elementStates;
    snap.elementTypes = elementTypes;

    // Build element order map from active lightpaths at this point in time.
    for (const auto &[id, lp] : activeLightpaths) {
        for (int i = 0; i < (int)lp.elements.size(); i++)
            snap.elementOrder[{id, lp.elements[i].uid}] = i;
    }

    // Capture per-EDFA gain state from span topology
    snap.amplifiersOptimized = amplifiersOptimized;
    for (const auto &[key, span] : spans) {
        for (const auto &elem : span.internalElements) {
            if (elem.type != "Edfa")
                continue;
            QoTSnapshot::EdfaGainSnapshot eg;
            eg.uid = elem.uid;
            eg.spanKey = key;
            eg.gainTargetDb = elem.gainTarget;
            eg.effectiveGainDb = (elem.effectiveGain > 0) ? elem.effectiveGain : elem.gainTarget;
            eg.outVoaDb = elem.outVoa;
            eg.deltaPDb = elem.deltaP;
            snap.edfaGains.push_back(eg);
        }
    }

    // Store saturation events from this propagation round
    snap.saturationEvents = saturationEvents;

    // Store AGC convergence info
    snap.agcIterations = agcIterations;
    snap.agcMaxGainChangeDb = agcMaxGainChangeDb;

    history.push_back(std::move(snap));

    EV_INFO << "NetworkQoTState: snapshot #" << history.size()
            << " at t=" << time << " (trigger=" << triggerType
            << ", demand=" << demandId
            << ", " << activeLightpaths.size() << " active, "
            << nodeStates.size() << " nodes, "
            << elementStates.size() << " elements)" << std::endl;
}

void NetworkQoTState::clear()
{
    nodeStates.clear();
    elementStates.clear();
    elementTypes.clear();
    spans.clear();
    activeLightpaths.clear();
    history.clear();
}

// ---------------------------------------------------------------------------
// Degradation Detection
// ---------------------------------------------------------------------------

std::vector<int> NetworkQoTState::getDegradedLightpaths() const
{
    std::vector<int> result;
    for (const auto &[id, lp] : activeLightpaths) {
        if (lp.previouslyFeasible && !lp.feasible)
            result.push_back(id);
    }
    return result;
}

std::vector<int> NetworkQoTState::getImprovedLightpaths() const
{
    std::vector<int> result;
    for (const auto &[id, lp] : activeLightpaths) {
        if (!lp.previouslyFeasible && lp.feasible)
            result.push_back(id);
    }
    return result;
}

#endif // GNPY_INTEGRATION
