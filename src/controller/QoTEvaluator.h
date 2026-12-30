//
// OMNeT Optical Network Simulator
//

#ifndef __CONTROLLER_QOTEVALUATOR_H
#define __CONTROLLER_QOTEVALUATOR_H

#include "oos_features.h"
#include "common/BuildTopology.h"
#include "rsa/LightpathAllocator.h"

#include <cmath>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#ifdef GNPY_INTEGRATION
#include "gnpy/GnpyModule.h"
#include "mlbridge/MLBridge.h"
#include "mlbridge/MLDataLogger.h"
#endif

using namespace omnetpp;

/**
 * QoT of the lightpaths a controller sets up: GNPy, the ML surrogate, or both in
 * shadow mode. Configured from the owning controller's parameters (gnpyEnabled,
 * ml*). Without GNPY_INTEGRATION, or with both off, every lightpath is admitted.
 */
class QoTEvaluator
{
  public:
    void initialize(cComponent *owner, BuildTopology *builder);
    void finish();

    bool gnpyActive() const;
    /// "gnpy", "ml" or "none"
    std::string mode() const;
    /// rejection reason of a demand refused on QoT: QOT_GNPY, QOT_ML or QOT
    std::string rejectionReason() const;

    /// Explicit <qot-lightpath> evaluations of a time configuration (GNPy)
    void evaluateXmlLightpaths(cXMLElement *timeConfig);

    /// Demands the degradation policy (tear-down-weakest) removed from the QoT model during the
    /// last admissions: the controller tears them down. Cleared by the call.
    std::vector<int> takeTornDown() { return std::exchange(tornDown_, {}); }

    /// Before the RSA commits an option for a new demand
    void beforeCommit(const std::string &src, const std::string &dst, double rateGbps);
    /// Admission of the lightpath just committed for a new demand. false: refused, the
    /// allocation is already released and the next option may be tried.
    bool admit(int demandId, const std::string &src, const std::string &dst, double rateGbps, LightpathAllocator &allocator);

    /// Wall-clock time of the last admit(), in us, without the logging it does (snapshots, vectors,
    /// ML dataset, shadow mode). Meaningless when mode() is "none".
    double decisionTimeUs() const { return decisionTimeUs_; }

    /// Registers the demand's committed lightpath (both directions) in the QoT model of the
    /// data plane and re-evaluates the network; no admission decision is taken
    void registerCommitted(int demandId, const LightpathAllocator &allocator, const char *trigger);
    /// Removes the demand's lightpaths, re-evaluating the network if `evaluate`
    void remove(int demandId, bool evaluate = true);
    /// Removes the demand's lightpaths on a teardown request (if qotUpdateOnTeardown)
    void removeOnTeardown(int demandId);
    void evaluate(int demandId, const char *trigger);

    /// Called after every network evaluation
    void setEvaluationListener(std::function<void()> listener);

  private:
    std::vector<int> tornDown_;
    double decisionTimeUs_ = 0.0;
#ifdef GNPY_INTEGRATION
    BuildTopology *builder_ = nullptr;
    bool gnpyEnabled_ = false;
    bool mlSurrogateEnabled_ = false;
    bool mlShadowEnabled_ = false;
    std::string mlShadowCsvPath_;
    std::ofstream shadowCsvFile_;
    double mlSurrogateThreshold_ = 0.85;
    bool mlRecordTiming_ = false;
    GnpyModule *gnpyModule_ = nullptr;
    optical_network::ml::MLDataLogger mlLogger_;

    optical_network::ml::CandidateFeatures candidateFeatures(double rateGbps, const CommittedLightpath &lp) const;
#endif
};

#endif
