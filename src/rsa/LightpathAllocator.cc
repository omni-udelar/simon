//
// OMNeT Optical Network Simulator
//

#include "rsa/LightpathAllocator.h"

#include <algorithm>
#include "omnetpp.h"

using namespace omnetpp;

std::vector<PathStep> LightpathAllocator::commit(int demandId, const RSASelector::ViableOption &option)
{
    EV << "  COMMITTING Path: " << option.path.hops << " hops, " << option.path.totalLengthKm
       << " km. Mod: " << option.modulationName << " (" << option.operationalMode << ") Slots: " << option.slotsUsed
       << " @ " << option.startSlot << endl;

    CommittedLightpath lp;
    lp.forward = option.path;
    lp.startSlot = option.startSlot;
    lp.slotsUsed = option.slotsUsed;
    lp.rateGbps = option.rateGbps;
    lp.modulation = option.modulationName;
    lp.operationalMode = option.operationalMode;

    markSlots(option.path, option.startSlot, option.slotsUsed, demandId);
    std::vector<PathStep> steps = buildPathSteps(option.path, option);

    // The backward direction: the reverse links (paired ports), in reverse order
    lp.backward.nodes = option.path.nodes;
    std::reverse(lp.backward.nodes.begin(), lp.backward.nodes.end());
    for (auto it = option.path.links.rbegin(); it != option.path.links.rend(); ++it)
        if ((*it)->reverseLink != nullptr)
            lp.backward.links.push_back((*it)->reverseLink);
    lp.backward.totalLengthKm = option.path.totalLengthKm;
    lp.backward.hops = option.path.hops;

    markSlots(lp.backward, option.startSlot, option.slotsUsed, demandId);
    for (PathStep &step : buildPathSteps(lp.backward, option)) {
        step.direction = 1;
        steps.push_back(step);
    }

    state_->demandPathSteps[demandId] = steps;
    lightpaths_[demandId] = lp;
    return steps;
}

void LightpathAllocator::markSlots(const CandidatePath &path, int startSlot, int slotsNeeded, int demandId)
{
    for (size_t i = 0; i < path.links.size(); ++i) {
        auto *l = path.links[i];
        bool isTransponderLink = (i == 0 || i == path.links.size() - 1);

        cModule *transponder = nullptr;
        if (isTransponderLink)
            transponder = getSimulation()->findModuleByPath((i == 0 ? l->srcModule : l->dstModule).c_str());

        Link snapshot = *l;
        if (isTransponderLink && transponder && !transponder->par("sliceable").boolValue()) {
            // A non-sliceable transponder port carries one lightpath: its access link is full
            l->slots.set();
            snapshot.slots.set();
        }
        else {
            snapshot.slots.reset();
            for (int k = 0; k < slotsNeeded; ++k) {
                l->slots.set(startSlot + k);
                snapshot.slots.set(startSlot + k);
            }
        }
        state_->demandAllocated[demandId].push_back(snapshot);
    }
}

std::vector<PathStep> LightpathAllocator::buildPathSteps(const CandidatePath &path, const RSASelector::ViableOption &option) const
{
    std::vector<PathStep> steps;
    const auto &nodes = path.nodes;

    for (size_t i = 0; i < nodes.size(); ++i) {
        PathStep ps;
        ps.moduleName = nodes[i];
        ps.wavelength = option.startSlot;
        ps.slotsUsed = option.slotsUsed;
        ps.rateGbps = option.rateGbps;
        ps.modulation = option.modulationName;
        ps.operationalMode = option.operationalMode;
        if (i > 0 && i - 1 < path.links.size())
            ps.inputGate = path.links[i - 1]->dstGate;
        if (i < nodes.size() - 1 && i < path.links.size())
            ps.outputGate = path.links[i]->srcGate;

        // The connection type follows the gates. The transponder steps are configured as
        // transponders (SouthboundAPI): their ADD/DROP is informational. A ROADM entered
        // through an add port goes straight into the switch matrix (no degree demux) and
        // leaves on a degree mux; one left through a drop port has a degree demux and no
        // mux. Between two degrees the connection is EXPRESS: the degree demux filter is
        // set, so the laser status reaches the matrix.
        if (ps.outputGate.find("lineOut") != std::string::npos)
            ps.connectionType = ADD;
        else if (ps.inputGate.find("lineIn") != std::string::npos)
            ps.connectionType = DROP;
        else if (ps.inputGate.rfind("add[", 0) == 0)
            ps.connectionType = ADD;
        else if (ps.outputGate.rfind("drop[", 0) == 0)
            ps.connectionType = DROP;
        else
            ps.connectionType = EXPRESS;

        steps.push_back(ps);
    }
    return steps;
}

std::vector<PathStep> LightpathAllocator::release(int demandId)
{
    std::vector<PathStep> removedSteps;

    auto it = state_->demandAllocated.find(demandId);
    if (it == state_->demandAllocated.end()) {
        EV << "[LightpathAllocator] Demand " << demandId << " has no lightpath." << endl;
        return removedSteps;
    }

    for (auto &uptr : topo_->allLinks)
        for (const auto &used : it->second)
            if (uptr->srcModule == used.srcModule && uptr->srcGate == used.srcGate)
                uptr->slots &= ~used.slots;

    auto psIt = state_->demandPathSteps.find(demandId);
    if (psIt != state_->demandPathSteps.end()) {
        removedSteps = psIt->second;
        state_->demandPathSteps.erase(psIt);
    }
    state_->demandAllocated.erase(it);
    lightpaths_.erase(demandId);
    return removedSteps;
}

const CommittedLightpath *LightpathAllocator::lightpath(int demandId) const
{
    auto it = lightpaths_.find(demandId);
    return it == lightpaths_.end() ? nullptr : &it->second;
}
