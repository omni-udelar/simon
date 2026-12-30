#include "rsa/algorithms/Dijkstra.h"
#include "rsa/OperationalMode.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include "omnetpp.h"

using namespace omnetpp;

// =====================================================================
// RSA_Dijkstra Implementation
// =====================================================================

std::vector<RSASelector::ViableOption> RSA_Dijkstra::calculateOptions(const std::string &src,
                                                                      const std::string &dst,
                                                                      double rateGbps,
                                                                      double targetWidthGHz,
                                                                      const std::set<std::string> &modes,
                                                                      int pinnedSlot)
{
    // Parse optional line-port constraints (e.g. "transponder[0].1")
    auto srcSpec = PathFinder::parseNodePortSpec(src);
    auto dstSpec = PathFinder::parseNodePortSpec(dst);

    EV << endl
       << "===============================================" << endl;
    EV << "[RUN_RSA] MODULAR FLOW: " << srcSpec.nodeName << " -> " << dstSpec.nodeName << "" << endl;
    if (srcSpec.portIndex >= 0)
        EV << "  Source port: lineOut[" << srcSpec.portIndex << "]" << endl;
    if (dstSpec.portIndex >= 0)
        EV << "  Destination port: lineIn[" << dstSpec.portIndex << "]" << endl;
    EV << "===============================================" << endl;

    // 1. TOPOLOGICAL PRE-SELECTION
    int K = 5;
    std::vector<CandidatePath> candidates = PathFinder::findKShortestPaths(
        srcSpec.nodeName, dstSpec.nodeName, K, topo, srcSpec.portIndex, dstSpec.portIndex);

    if (candidates.empty()) {
        EV << "No physical route found between " << src << " and " << dst << endl;
        EV << "DEBUG: Graph nodes count: " << topo->nodes.size() << endl;
        EV << "DEBUG: Graph links count: " << topo->allLinks.size() << endl;
        for (const auto& l : topo->allLinks) {
            EV << "  LINK: " << l->srcModule << ":" << l->srcGate << " -> " << l->dstModule << ":" << l->dstGate << endl;
        }
        return {};
    }

    // 2. EARLY PRUNING (Feasibility Filters)
    std::vector<CandidatePath> feasiblePaths;
    for (const auto &p : candidates) {
        // Boomerang Filter: Check if any physical node is visited more than once
        bool hasBoomerang = false;
        std::vector<std::string> visited;
        for (const auto& node : p.nodes) {
            if (std::find(visited.begin(), visited.end(), node) != visited.end()) {
                hasBoomerang = true;
                break;
            }
            visited.push_back(node);
        }
        
        if (hasBoomerang) {
            EV << "  [Prune] Path blocked (Boomerang detected)" << endl;
            continue;
        }

        // Demands are bidirectional: the backward direction follows the reverse
        // links, which must be in service as well
        bool reverseDown = std::any_of(p.links.begin(), p.links.end(), [](const Link *l) {
            return l->reverseLink && l->reverseLink->operState == LinkOperState::OUT_OF_SERVICE;
        });
        if (reverseDown) {
            EV << "  [Prune] Path blocked (backward link out of service)" << endl;
            continue;
        }

        if (RSAFilters::isPathSpectrallyBlocked(p)) {
            EV << "  [Prune] Path blocked (0 free slots on some link)" << endl;
            continue;
        }
        feasiblePaths.push_back(p);
    }

    if (feasiblePaths.empty()) {
        EV << "All candidates pruned due to spectral blockage." << endl;
        return {};
    }

    // 3. EVALUATION (Path-Centric)
    std::vector<Modulation> modulationTable = getModulationTable();
    std::vector<RSASelector::ViableOption> viableOptions;

    for (const auto &path : feasiblePaths) {
        // Try modulations from most efficient to most robust
        for (const auto &mod : modulationTable) {
            // Check Reach
            if (!RSAFilters::checkMaxReach(path, mod.maxReachKm))
                continue;
            // Check Hops
            if (!RSAFilters::checkMaxHops(path, mod.maxHops))
                continue;
            // The operational modes that carry this rate with this modulation and both ends support
            for (const OperationalMode &opMode : getOperationalModes()) {
                if (std::fabs(opMode.rateGbps - rateGbps) > 1e-6 || opMode.modulation != mod.name || !modes.count(opMode.name))
                    continue;

                // Slots: the mode's channel spacing, or the demand's target width if wider
                double widthGHz = std::max(opMode.channelSpacingGHz, targetWidthGHz);
                int slotsNeeded = static_cast<int>(std::ceil(widthGHz / getSlotBandwidthGHz() - 1e-9));
                if (slotsNeeded <= 0 || slotsNeeded > 24)
                    continue;

                std::bitset<NUM_SPECTRAL_SLOTS> avail = RSAFilters::getAvailableSlots(path);
                int startSlot = pinnedSlot < 0 ? RSAFilters::findContiguousSlots(avail, slotsNeeded)
                                               : (RSAFilters::slotsFree(avail, pinnedSlot, slotsNeeded) ? pinnedSlot : -1);

                if (startSlot >= 0) {
                    RSASelector::ViableOption option;
                    option.path = path;
                    option.startSlot = startSlot;
                    option.slotsUsed = slotsNeeded;
                    option.rateGbps = rateGbps;
                    option.modulationName = mod.name;
                    option.operationalMode = opMode.name;

                    viableOptions.push_back(option);
                    // We do not break! We collect all valid options for the same path
                    // so that if the most efficient one fails QoT, we can fallback to the next.
                }
            }
        }
    }

    if (viableOptions.empty()) {
        EV << "No viable allocation found after evaluation." << endl;
        return {};
    }

    RSASelector::sortOptions(viableOptions);
    return viableOptions;
}

