//
// OMNeT Optical Network Simulator
//

#include "rsa/ExplicitLightpath.h"
#include "xponder/otn/OtnTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace explicitlightpath {

std::string slotsOf(const Grid &grid, int n, int m, int &startSlot, int &numSlots)
{
    if (m <= 0)
        return "m=" + std::to_string(m) + " is no width";
    // low edge = anchor + n·6.25 GHz - m·12.5 GHz / 2, from the low edge of slot 0
    double lowEdgeGHz = (grid.anchorTHz - grid.minEdgeTHz) * 1e3 + n * grid.centerGranularityGHz - m * grid.slotWidthGHz / 2;
    double slot = lowEdgeGHz / grid.slotWidthGHz;
    if (std::fabs(slot - std::round(slot)) > 1e-6) {
        char width[16];
        snprintf(width, sizeof(width), "%g", grid.slotWidthGHz);
        return "n=" + std::to_string(n) + " m=" + std::to_string(m) + " does not start on a " + width +
               " GHz slot edge (the controller books whole slots)";
    }
    startSlot = (int)std::lround(slot);
    numSlots = m;
    if (startSlot < 0 || startSlot + numSlots > NUM_SPECTRAL_SLOTS)
        return "n=" + std::to_string(n) + " m=" + std::to_string(m) + " is outside the band (slots " + std::to_string(startSlot) +
               ".." + std::to_string(startSlot + numSlots - 1) + " of 0.." + std::to_string(NUM_SPECTRAL_SLOTS - 1) + ")";
    return "";
}

int nOf(const Grid &grid, int startSlot, int numSlots)
{
    double centreGHz = (startSlot + numSlots / 2.0) * grid.slotWidthGHz - (grid.anchorTHz - grid.minEdgeTHz) * 1e3;
    return (int)std::lround(centreGHz / grid.centerGranularityGHz);
}

std::vector<NodePortSpec> parsePath(const std::string &path, const std::string &srcNode, const std::string &dstNode)
{
    std::vector<NodePortSpec> hops;
    size_t pos = 0;
    while (pos < path.size()) {
        size_t start = path.find_first_not_of(" \t\n,", pos);
        if (start == std::string::npos)
            break;
        size_t end = path.find_first_of(" \t\n,", start);
        if (end == std::string::npos)
            end = path.size();
        hops.push_back(PathFinder::parseNodePortSpec(path.substr(start, end - start)));
        pos = end;
    }
    // A path may list its transponders too
    if (!hops.empty() && hops.front().nodeName == srcNode && hops.front().portIndex < 0)
        hops.erase(hops.begin());
    if (!hops.empty() && hops.back().nodeName == dstNode && hops.back().portIndex < 0)
        hops.pop_back();
    return hops;
}

std::string resolvePaths(const TopologyData &topo, const NodePortSpec &src, const NodePortSpec &dst,
                         const std::vector<NodePortSpec> &hops, std::vector<CandidatePath> &paths)
{
    // The node sequence, with the egress gate each node must use ("" = any)
    std::vector<std::pair<std::string, std::string>> nodes;
    nodes.push_back({src.nodeName, src.portIndex >= 0 ? "lineOut[" + std::to_string(src.portIndex) + "]" : ""});
    for (const auto &hop : hops)
        nodes.push_back({hop.nodeName, hop.portIndex >= 0 ? "out[" + std::to_string(hop.portIndex) + "]" : ""});
    nodes.push_back({dst.nodeName, ""});
    std::string dstGate = dst.portIndex >= 0 ? "lineIn[" + std::to_string(dst.portIndex) + "]" : "";

    std::set<std::string> visited;
    for (const auto &[node, gate] : nodes) {
        if (!topo.nodes.count(node))
            return "no node '" + node + "' under the controller";
        if (!visited.insert(node).second)
            return "the path visits " + node + " twice";
    }

    // The links of each hop
    std::vector<std::vector<Link *>> hopLinks;
    for (size_t i = 0; i + 1 < nodes.size(); i++) {
        const std::string &from = nodes[i].first, &to = nodes[i + 1].first;
        std::vector<Link *> links;
        auto adj = topo.adj.find(from);
        if (adj != topo.adj.end())
            for (Link *l : adj->second)
                if (l->dstModule == to && (nodes[i].second.empty() || l->srcGate == nodes[i].second) &&
                    (i + 2 < nodes.size() || dstGate.empty() || l->dstGate == dstGate))
                    links.push_back(l);
        if (links.empty())
            return "no link " + from + (nodes[i].second.empty() ? "" : "." + nodes[i].second) + " -> " + to;
        for (Link *l : links)
            if (l->reverseLink == nullptr)
                return "link " + l->srcModule + "." + l->srcGate + " -> " + l->dstModule + "." + l->dstGate +
                       " has no reverse link for the backward direction";
        // A transponder end may take any of its line ports; between switching nodes the hop
        // must name its degree when there are parallel links
        bool transponderEnd = i == 0 || i + 2 == nodes.size();
        if (links.size() > 1 && !transponderEnd)
            return "hop " + from + " -> " + to + " is ambiguous: " + std::to_string(links.size()) +
                   " parallel links, name the degree (" + from + ".N for out[N])";
        hopLinks.push_back(links);
    }

    // Every combination of the transponder ends' line ports
    paths.clear();
    paths.push_back(CandidatePath());
    for (const auto &links : hopLinks) {
        std::vector<CandidatePath> next;
        for (const auto &p : paths)
            for (Link *l : links) {
                CandidatePath q = p;
                q.links.push_back(l);
                next.push_back(q);
            }
        paths.swap(next);
    }
    for (auto &p : paths) {
        for (const auto &[node, gate] : nodes)
            p.nodes.push_back(node);
        for (Link *l : p.links)
            p.totalLengthKm += l->length;
        p.hops = (int)p.links.size();
    }
    return "";
}

std::string oduLayoutError(const std::vector<ODUServiceConfig> &odus, double lineRateGbps, int numODUPerOTU, int numClientPorts)
{
    OtuSpec otu = otuForLineRate(lineRateGbps);
    OduSpec ho = serverOdu(otu);
    bool opucn = ho.rate == OduRate::ODUCN;
    TributarySlotMap slots;
    slots.reset(numTributarySlots(ho));
    std::set<int> ids;
    for (const auto &odu : odus) {
        std::string name = "ODU " + std::to_string(odu.id) + " (" + toString(odu.rate) + ")";
        if (odu.id < 0 || odu.id >= numODUPerOTU)
            return name + ": a line port has ODUs 0.." + std::to_string(numODUPerOTU - 1);
        if (!ids.insert(odu.id).second)
            return name + " is given twice";
        ClientMapping mapping = odu.hasMapping ? odu.mapping : defaultMapping(odu.rate);
        if (!isValidMapping(odu.rate, mapping))
            return name + " cannot carry Ethernet with " + toString(mapping) + " mapping";
        for (int port : odu.clientPorts)
            if (port < 0 || port >= numClientPorts)
                return name + ": no client port " + std::to_string(port);
        int required = tributarySlotsRequired(odu.rate, ho);
        if (required < 0)
            return name + " cannot be carried in " + toString(otu);
        bool direct = isDirectlyMapped(odu.rate, ho);
        if (direct && slots.numFree() != slots.size())
            return name + " fills " + toString(otu) + ", which carries other ODUs";
        int tpn = direct ? -1 : odu.tributaryPort > 0 ? odu.tributaryPort : odu.id + 1;
        if (!direct && !slots.slotsOf(tpn).empty())
            return name + ": tributary port " + std::to_string(tpn) + " is in use";
        std::vector<int> given = odu.tributarySlots.empty() ? slots.firstFit(required) : odu.tributarySlots;
        if ((int)given.size() != required)
            return name + " needs " + std::to_string(required) + " tributary slots of " + toString(otu) + ", " +
                   (odu.tributarySlots.empty() ? std::to_string(slots.numFree()) + " are free" : std::to_string(given.size()) + " are given");
        if (!slots.allocate(tpn, given))
            return name + ": tributary slots " + formatTributarySlots(given, opucn) + " are taken or not in " + toString(otu);
    }
    return "";
}

} // namespace explicitlightpath
