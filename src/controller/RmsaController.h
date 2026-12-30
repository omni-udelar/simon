//
// OMNeT Optical Network Simulator
//

#ifndef __CONTROLLER_RMSACONTROLLER_H
#define __CONTROLLER_RMSACONTROLLER_H

#include "controller/BaseController.h"
#include "rsa/RSATypes.h"
#include "rsa/algorithms/Dijkstra.h"

#include <set>
#include <string>
#include <vector>

using namespace omnetpp;

/**
 * Routes new demands: computes the routing, modulation and spectrum options of a demand
 * (RSA), admits one on QoT and configures the devices. Subclasses reuse the building
 * blocks (computeOptions, establish, teardown) to route demands again for their own reasons.
 */
class RmsaController : public BaseController
{
  protected:
    RSA_Dijkstra rsa;
    simsignal_t qotDecisionTimeSignal_;

    virtual void initialize() override;

    virtual void routeDemand(int demandId, DemandSpec &spec) override;
    /// An explicit demand with no path given takes the K shortest paths (Yen), shortest first
    virtual std::vector<CandidatePath> candidatePaths(const DemandSpec &spec) override;

    /// The demand's RSA options (Yen K-shortest), without the paths crossing an OXC degree
    /// with no free channel. The latency bound is not applied.
    virtual std::vector<Option> computeOptions(const DemandSpec &spec);
    /// true if the option's propagation delay fits the demand's latency bound
    bool withinBound(const DemandSpec &spec, const Option &option) const;
    /// QoT admission of the lightpath just committed for a new demand. false: refused, its
    /// allocation already released
    virtual bool admit(int demandId, const DemandSpec &spec);
};

#endif
