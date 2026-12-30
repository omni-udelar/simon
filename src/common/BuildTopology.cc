#include <cmath>
#include "BuildTopology.h"
#include "common/OpticalRole.h"

void BuildTopology::build(cModule *controller)
{
    topo = TopologyData();   // full reset
    discoverFromController(controller);
    populateReverseLinks();
}

void BuildTopology::discoverFromController(cModule *controller)
{
    for (int i = 0; i < controller->gateSize("control$o"); ++i) {

        cGate *ctrlGate = controller->gate("control$o", i);
        if (!ctrlGate->isConnected()) continue;

        cModule *mod = ctrlGate->getNextGate()->getOwnerModule();
        if (!mod) continue;

        const std::string nodeName = mod->getFullName();

        // 1) Register node + controller gate index
        topo.gateNodeIds[nodeName] = i;
        topo.nodes[nodeName] = true;

        // 2) Discover outgoing optical links
        discoverModuleLinks(mod, nodeName);
    }
}

void BuildTopology::discoverModuleLinks(cModule *mod,
                                       const std::string& nodeName)
{
    OpticalRole role = opticalRole(mod);
    std::vector<const char *> outGates;
    if (isSwitchingNode(role))
        outGates = {"out", "drop"};
    else if (role == OpticalRole::Transponder)
        outGates = {"lineOut"};

    for (const char *gateName : outGates) {
        if (!mod->hasGate(gateName))
            continue;
        for (int g = 0; g < mod->gateSize(gateName); ++g) {
            cGate *outGate = mod->gate(gateName, g);
            if (!outGate->isConnected()) continue;
            createLinkFromGate(nodeName, std::string(gateName) + "[" + std::to_string(g) + "]", outGate);
        }
    }
}

void BuildTopology::createLinkFromGate(const std::string& srcNode,
                                      const std::string& srcGate,
                                      cGate *outGate)
{
    cGate *nextGate = outGate->getNextGate();
    cModule *dstMod = nextGate->getOwnerModule();
    if (!dstMod) return;

    cChannel *ch = outGate->getChannel();

    // Planning value of a span (OpenROADM engineered-spanloss): the fiber's parameter, or its
    // nominal loss plus a 3 dB end-of-life allowance
    auto engineered = [](cChannel *fiber, double length, double attenuation) {
        double value = fiber && fiber->hasPar("engineeredSpanloss") ? fiber->par("engineeredSpanloss").doubleValue() : NAN;
        return std::isnan(value) ? length * attenuation + 3.0 : value;
    };

    Link l;
    l.srcModule = srcNode;
    l.srcGate   = srcGate;

    // Get initial fiber segment length and attenuation
    double segLength = (ch && ch->hasPar("length")) ? ch->par("length").doubleValue() : 0.0;
    double segAtten  = (ch && ch->hasPar("attenuationPerKm")) ? ch->par("attenuationPerKm").doubleValue() : 0.2;
    double totalLength = segLength;

    // Walk through inline elements (OpticalAmplifiers) transparently
    while (dstMod && opticalRole(dstMod) == OpticalRole::Amplifier) {
        // Record this EDFA as an intermediate element
        IntermediateElement ie;
        ie.moduleName = dstMod->getFullName();
        ie.moduleType = "OpticalAmplifier";
        ie.gateIndex = nextGate->isVector() ? nextGate->getIndex() : 0;
        ie.fiberLengthBefore = segLength;
        ie.fiberAttenuationBefore = segAtten;
        ie.engineeredSpanlossBefore = engineered(ch, segLength, segAtten);
        l.intermediates.push_back(ie);

        // Follow through the EDFA's output gate
        if (!dstMod->hasGate("out")) break;
        
        cGate *edfaOut = nullptr;
        if (nextGate->isVector()) {
            edfaOut = dstMod->gate("out", nextGate->getIndex());
        } else {
            edfaOut = dstMod->gate("out");
        }
        
        if (!edfaOut || !edfaOut->isConnected()) break;

        // Get next fiber channel
        cChannel *nextCh = edfaOut->getChannel();
        ch = nextCh;
        segLength = (nextCh && nextCh->hasPar("length")) ? nextCh->par("length").doubleValue() : 0.0;
        segAtten  = (nextCh && nextCh->hasPar("attenuationPerKm")) ? nextCh->par("attenuationPerKm").doubleValue() : 0.2;
        totalLength += segLength;

        // Move to the next module
        nextGate = edfaOut->getNextGate();
        dstMod = nextGate->getOwnerModule();
    }

    if (!dstMod) return;

    l.dstModule = dstMod->getFullName();

    std::string dstGateName = nextGate->getBaseName();
    if (nextGate->isVector())
        dstGateName += "[" + std::to_string(nextGate->getIndex()) + "]";
    l.dstGate = dstGateName;

    checkAccessWiring(outGate->getOwnerModule(), srcGate, dstMod, dstGateName);

    l.length = totalLength;
    l.lastSegmentLength = segLength;
    l.lastSegmentAttenuation = segAtten;
    l.lastSegmentEngineeredSpanloss = engineered(ch, segLength, segAtten);

    addLink(l);
}

void BuildTopology::checkAccessWiring(cModule *src, const std::string &srcGate,
                                      cModule *dst, const std::string &dstGate)
{
    // A transponder faces the clients of a ROADM, so it MUST sit on its add/drop
    // ports: degrees face the line, and an OXC has no add/drop. A point-to-point
    // link between two transponders has no switching node and is left alone.
    auto isGate = [](const std::string &gate, const char *base) { return gate.rfind(std::string(base) + "[", 0) == 0; };
    OpticalRole srcRole = opticalRole(src), dstRole = opticalRole(dst);
    if (srcRole == OpticalRole::Transponder && isSwitchingNode(dstRole) &&
        (dstRole != OpticalRole::Roadm || !isGate(dstGate, "add")))
        throw cRuntimeError("%s.%s connects to %s.%s: a transponder MUST connect to a ROADM add[] port",
                            src->getFullPath().c_str(), srcGate.c_str(), dst->getFullPath().c_str(), dstGate.c_str());
    if (dstRole == OpticalRole::Transponder && isSwitchingNode(srcRole) &&
        (srcRole != OpticalRole::Roadm || !isGate(srcGate, "drop")))
        throw cRuntimeError("%s.%s connects to %s.%s: a transponder MUST be fed from a ROADM drop[] port",
                            src->getFullPath().c_str(), srcGate.c_str(), dst->getFullPath().c_str(), dstGate.c_str());
}

void BuildTopology::addLink(const Link& l)
{
    // Avoid duplicate links
    for (const auto& existing : topo.allLinks) {
        if (existing->srcModule == l.srcModule &&
            existing->srcGate   == l.srcGate   &&
            existing->dstModule == l.dstModule &&
            existing->dstGate   == l.dstGate) {
            return;
        }
    }

    // Create the single real Link (ownership)
    auto link = std::make_unique<Link>(l);

    // Raw pointer for references
    Link* linkPtr = link.get();

    // Store ownership
    topo.allLinks.push_back(std::move(link));

    // Register adjacency (same object!)
    topo.adj[linkPtr->srcModule].push_back(linkPtr);

    // Ensure destination node exists
    topo.nodes[linkPtr->dstModule] = true;
}

void BuildTopology::populateReverseLinks()
{
    // Helper: extract numeric port index from gate name (e.g., "out[2]" -> 2, "lineIn[0]" -> 0)
    auto extractPortIndex = [](const std::string& gate) -> int {
        auto open = gate.find('[');
        auto close = gate.find(']');
        if (open != std::string::npos && close != std::string::npos)
            return std::stoi(gate.substr(open + 1, close - open - 1));
        return -1;
    };

    // Preferred match — paired ports assumption:
    //   Forward:  A out[i] ────► in[j]  B
    //   Reverse:  A in[i]  ◄──── out[j] B
    // Fallback: if no strict match, accept the unique reverse-direction link
    // between the same module pair. This handles modules (e.g. OXC) whose
    // in[k]/out[k] arrays are independent — same neighbor may be reached on
    // different port indices for each direction.
    for (auto& link : topo.allLinks) {
        int srcIdx = extractPortIndex(link->srcGate);
        int dstIdx = extractPortIndex(link->dstGate);

        Link* strict = nullptr;
        Link* loose = nullptr;
        int looseCount = 0;

        for (auto& other : topo.allLinks) {
            if (other.get() == link.get()) continue;
            if (link->srcModule != other->dstModule ||
                link->dstModule != other->srcModule)
                continue;

            if (extractPortIndex(other->srcGate) == dstIdx &&
                extractPortIndex(other->dstGate) == srcIdx) {
                strict = other.get();
                break;
            }
            loose = other.get();
            looseCount++;
        }

        if (strict)
            link->reverseLink = strict;
        else if (looseCount == 1)
            link->reverseLink = loose;
    }
}
