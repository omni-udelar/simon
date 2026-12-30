//
// OMNeT Optical Network Simulator
//

#pragma once

#include "common/BuildTopology.h"
#include "common/controlplane/ConfigData.h"
#include "rsa/algorithms/PathFinder.h"

#include <string>
#include <vector>

/**
 * The parts of an explicit lightpath (a <demand> that fixes its path, spectrum or mode)
 * that are checked against the hardware only: whether the path exists, and where its
 * G.694.1 spectrum falls on the controller's slots. Nothing here judges QoT or policy.
 */
namespace explicitlightpath {

/// The grid the controller's slots are laid on (the network's OpticalGrid)
struct Grid {
    double anchorTHz = 193.1;           // G.694.1 anchor: n = 0
    double minEdgeTHz = 191.6;          // low edge of slot 0
    double centerGranularityGHz = 6.25; // n step
    double slotWidthGHz = 12.5;         // m step, and the controller's slot width
};

/**
 * The slots of the G.694.1 flexible-grid channel n, m: centre anchor + n·6.25 GHz, width
 * m·12.5 GHz. The controller books 12.5 GHz slots, so the channel must start on a slot
 * edge. Returns the reason it cannot be booked, or "" with startSlot and numSlots set.
 */
std::string slotsOf(const Grid &grid, int n, int m, int &startSlot, int &numSlots);

/// The G.694.1 n of a block of slots (its centre)
int nOf(const Grid &grid, int startSlot, int numSlots);

/**
 * The paths a demand may take along the given nodes: from the source transponder's line
 * port to the destination's, through `hops` (switching nodes, "node" or "node.N" for its
 * egress degree out[N]). A transponder end with no port named gives one path per line
 * port that reaches the next node. An unsuffixed hop with parallel links to the next node
 * is ambiguous. Links out of service are kept: a broken path is still a path. Returns the
 * reason there is none, or "" with `paths` set.
 */
std::string resolvePaths(const TopologyData &topo, const NodePortSpec &src, const NodePortSpec &dst,
                         const std::vector<NodePortSpec> &hops, std::vector<CandidatePath> &paths);

/**
 * Whether a demand's ODUs fit the OTU its line rate sets, as a transponder provisions them:
 * ids are ODUs of the line port (0 .. numODUPerOTU - 1), each takes the tributary slots it
 * names, or the lowest free ones, under its own tributary port. Returns the reason they do
 * not fit, or "". A CBR client's PHY rate is left to the transponder, which refuses it.
 */
std::string oduLayoutError(const std::vector<ODUServiceConfig> &odus, double lineRateGbps, int numODUPerOTU, int numClientPorts);

/// "roadmA.2 roadmC" -> its node specs; the endpoints' own names, if listed, are dropped
std::vector<NodePortSpec> parsePath(const std::string &path, const std::string &srcNode, const std::string &dstNode);

} // namespace explicitlightpath
