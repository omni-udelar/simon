//
// OMNeT Optical Network Simulator
//

#pragma once

#include "common/BuildTopology.h"
#include "common/NetworkState.h"
#include "rsa/RSATypes.h"
#include "rsa/algorithms/RSASelector.h"

#include <functional>
#include <map>
#include <vector>

/// A lightpath as the controller holds it: both directions on the same slots and mode
struct CommittedLightpath {
    CandidatePath forward;
    CandidatePath backward;       // the forward links' reverse links, in reverse order
    int startSlot = 0;
    int slotsUsed = 0;
    double rateGbps = 0.0;
    std::string modulation;
    std::string operationalMode;
};

/**
 * The controller's book of deployed lightpaths: the spectrum each one holds on every link
 * (Link::slots), the steps that configure it on the devices (NetworkState) and the lightpath
 * itself. Lightpaths are bidirectional: the backward direction follows the reverse links on
 * the same slots. Path computation (RSA) chooses lightpaths; this only books them.
 */
class LightpathAllocator
{
  public:
    void setTopology(TopologyData *t) { topo_ = t; }
    void setNetworkState(NetworkState *s) { state_ = s; }

    /// Books the option for the demand in both directions; returns the steps that configure it
    std::vector<PathStep> commit(int demandId, const RSASelector::ViableOption &option);
    /// Releases the demand's lightpath; returns the steps that configured it (empty: none)
    std::vector<PathStep> release(int demandId);
    /// The demand's lightpath, nullptr if it has none
    const CommittedLightpath *lightpath(int demandId) const;

    /// Runs fn as if the demand's lightpath were released, then books it again exactly as it was
    template <typename T>
    T withReleased(int demandId, const std::function<T()> &fn);

  private:
    TopologyData *topo_ = nullptr;
    NetworkState *state_ = nullptr;
    std::map<int, CommittedLightpath> lightpaths_;

    void markSlots(const CandidatePath &path, int startSlot, int slotsNeeded, int demandId);
    std::vector<PathStep> buildPathSteps(const CandidatePath &path, const RSASelector::ViableOption &option) const;
};

template <typename T>
T LightpathAllocator::withReleased(int demandId, const std::function<T()> &fn)
{
    auto allocated = state_->demandAllocated.find(demandId);
    if (allocated == state_->demandAllocated.end())
        return fn();
    std::vector<Link> used = allocated->second;
    std::vector<PathStep> steps = state_->demandPathSteps[demandId];
    CommittedLightpath lightpath = lightpaths_.at(demandId);
    release(demandId);
    T result = fn();
    for (auto &uptr : topo_->allLinks)
        for (const auto &u : used)
            if (uptr->srcModule == u.srcModule && uptr->srcGate == u.srcGate)
                uptr->slots |= u.slots;
    state_->demandAllocated[demandId] = used;
    state_->demandPathSteps[demandId] = steps;
    lightpaths_[demandId] = lightpath;
    return result;
}
