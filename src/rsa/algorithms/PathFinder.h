#pragma once
#include <vector>
#include <string>
#include "common/BuildTopology.h" // For TopologyData, Link

struct CandidatePath {
    std::vector<Link*> links;
    std::vector<std::string> nodes;
    double totalLengthKm = 0.0;
    int hops = 0;
};

struct NodePortSpec {
    std::string nodeName;
    int portIndex = -1; // -1 means no port specified
};

class PathFinder {
public:
    /**
     * Parses a node specification that may include an optional port suffix.
     * E.g., "transponder[0].1" -> nodeName="transponder[0]", portIndex=1
     */
    static NodePortSpec parseNodePortSpec(const std::string& spec);

    /**
     * Finds the K shortest paths (physically) using Yen's algorithm.
     * Does not consider spectrum or modulation constraints.
     *
     * srcPort / dstPort allow constraining the specific transponder line port:
     *   srcPort >= 0 forces the first hop to use lineOut[srcPort]
     *   dstPort >= 0 forces the last hop to arrive at lineIn[dstPort]
     */
    static std::vector<CandidatePath> findKShortestPaths(
        const std::string& src,
        const std::string& dst,
        int k,
        TopologyData* topo,
        int srcPort = -1,
        int dstPort = -1);

private:
    /**
     * Standard Dijkstra helper for Yen's algorithm.
     * Supports excluding specific links and constraining the source port.
     */
    static CandidatePath dijkstra(
        const std::string& src,
        const std::string& dst,
        TopologyData* topo,
        const std::vector<Link*>& excludedLinks = {},
        int srcPort = -1);
};
