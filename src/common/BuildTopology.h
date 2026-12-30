#pragma once

#include <unordered_map>
#include <vector>
#include <string>
#include <memory>

#include <omnetpp.h>
#include "rsa/RSATypes.h"

using namespace omnetpp;

// --------------------------------------------------
// Logical representation of the optical topology
// --------------------------------------------------
struct TopologyData {

    // Set of nodes present in the network (key = node name)
    std::unordered_map<std::string, bool> nodes;

    // Adjacency list: source node -> outgoing optical links (references)
    std::unordered_map<std::string, std::vector<Link*>> adj;

    // Flat list of all links (owning pointers)
    std::vector<std::unique_ptr<Link>> allLinks;

    // Mapping between node name and controller gate index
    std::unordered_map<std::string, int> gateNodeIds;

    // Operational state of the nodes (false = reported out of service).
    // Inline amplifiers connected to the controller appear here too, but they
    // are not part of the graph: they live inside links as intermediates.
    bool isNodeUp(const std::string &node) const
    {
        auto it = nodes.find(node);
        return it == nodes.end() || it->second;
    }

    /// Link through an inline element's port index, or nullptr. spanIndex is set to the index
    /// of the span ending at that element (0 = first span).
    Link *findLinkByIntermediateGate(const std::string &element, int gateIndex, int &spanIndex) const
    {
        for (const auto &l : allLinks)
            for (size_t i = 0; i < l->intermediates.size(); ++i)
                if (l->intermediates[i].moduleName == element && l->intermediates[i].gateIndex == gateIndex) {
                    spanIndex = (int)i;
                    return l.get();
                }
        return nullptr;
    }

    /// Link that starts at the given output port of a node, or nullptr
    Link *findLinkBySrc(const std::string &node, const std::string &gate) const
    {
        for (const auto &l : allLinks)
            if (l->srcModule == node && l->srcGate == gate)
                return l.get();
        return nullptr;
    }

    /// Link that ends at the given input port of a node, or nullptr
    Link *findLinkByDst(const std::string &node, const std::string &gate) const
    {
        for (const auto &l : allLinks)
            if (l->dstModule == node && l->dstGate == gate)
                return l.get();
        return nullptr;
    }

    /**
     * Link that contains the given inline element, or nullptr. spanIndex is set
     * to the index of the span ending at that element (0 = first span).
     */
    Link *findLinkByIntermediate(const std::string &element, int &spanIndex) const
    {
        for (const auto &l : allLinks)
            for (size_t i = 0; i < l->intermediates.size(); ++i)
                if (l->intermediates[i].moduleName == element) {
                    spanIndex = (int)i;
                    return l.get();
                }
        return nullptr;
    }
};

class BuildTopology {
  public:
    // Entry point: builds the complete topology starting
    // from the controller module
    void build(cModule *controller);

    // Read-only access to the constructed topology
    TopologyData& getTopology() { return topo; }
    const TopologyData& getTopology() const { return topo; }

  private:
    // Internal topology representation
    TopologyData topo;

    // Discovers all nodes and links connected to the controller
    void discoverFromController(cModule *controller);

    // Discovers outgoing optical links for a given module
    void discoverModuleLinks(cModule *mod,
                             const std::string& nodeName);

    // Creates and registers a Link starting from a given output gate
    void createLinkFromGate(const std::string& srcNode,
                            const std::string& srcGate,
                            cGate *outGate);

    // Rejects a transponder wired anywhere but a ROADM add[]/drop[] port
    void checkAccessWiring(cModule *src, const std::string &srcGate,
                           cModule *dst, const std::string &dstGate);

    // Inserts a link consistently into all topology structures
    void addLink(const Link& l);

    // Populates reverseLink pointers for all links (paired ports assumption)
    void populateReverseLinks();
};
