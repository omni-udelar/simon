//
// OMNeT Optical Network Simulator
//
// GnpyModule.h — Centralized GNPy physical-layer impairment simulation service.
//
// Two interfaces:
//   1. QoTEvaluator → GnpyModule  (provisioning-time via Enter_Method):
//      register/evaluate/remove lightpaths, degradation policy, snapshots.
//   2. Dataplane → GnpyModule  (packet-time queries):
//      query power/GSNR for a demand at a specific network element.
//
#ifndef __GNPY_MODULE_H
#define __GNPY_MODULE_H

#include "oos_features.h"
#ifdef GNPY_INTEGRATION

#include <omnetpp.h>
#include <string>
#include <vector>

#include "gnpy/NetworkQoTState.h"
#include "gnpy/QoTEngine.h"
#include "rsa/RSATypes.h"
#include "rsa/algorithms/PathFinder.h"
#include <functional>
#include <map>
#include <set>
#include <cmath>

using namespace omnetpp;

class BuildTopology; // Forward declaration

class GnpyModule : public cSimpleModule
{
  public:
    virtual ~GnpyModule();

    //
    // Dataplane query result structs
    //

    struct EdfaQoTResult {
        double power_dBm = 0;
        double gsnr_dB = 0;
        bool valid = false;
    };

    struct RoadmQoTResult {
        double power_dBm = 0;
        double gsnr_dB = 0;
        bool valid = false;
    };

    struct TxQoTResult {
        double power_dBm = 0;
        double gsnr_dB = 0;
        double osnr_dB = 0;
        double ase_dBm = 0;
        double nli_dBm = 0;
        double cd_ps_nm = 0;
        double pmd_ps = 0;
        bool valid = false;
        bool modeQotValid = false;  ///< the element is the lightpath's receiver: modeQoT applies
        ModeQoT modeQoT;
    };

    struct FiberQoTResult {
        double power_dBm = 0;
        double gsnr_dB = 0;
        bool valid = false;
    };

    struct DegradationResult {
        bool rejectTriggering = false;
        std::vector<int> teardownIds;
    };

    //
    // Dataplane modules (packet-time queries)
    //

    /// Query EDFA results for a demand at a specific element.
    EdfaQoTResult queryEdfaResult(int demandId, const std::string &elementUid) const;

    /// Query ROADM results for a demand at a specific element.
    RoadmQoTResult queryRoadmResult(int demandId, const std::string &elementUid) const;

    /// Query transmitter results for a demand at a specific element.
    TxQoTResult queryTxResult(int demandId, const std::string &elementUid) const;

    /// Query fiber results for a demand at a specific element.
    FiberQoTResult queryFiberResult(int demandId, const std::string &elementUid) const;

    //
    // Controller (provisioning-time)
    //

    /// Build GNPy lightpath descriptor from RSA-computed candidate path.
    QoTLightpathDesc buildQoTFromCandidatePath(const CandidatePath &path,
                                               const std::string &demandId,
                                               int startSlot = 0,
                                               int slotsUsed = 1,
                                               const std::string &modulationName = "",
                                               double rateGbps = 0.0,
                                               const std::string &operationalMode = "");

    /// Build an ActiveLightpath from an RSA-computed candidate path.
    ActiveLightpath buildActiveLightpath(int demandId, const CandidatePath &path,
                                         int startSlot, int slotsUsed,
                                         const std::string &modulationName = "",
                                         double rateGbps = 0.0,
                                         const std::string &operationalMode = "");

    /// Register a lightpath in network state and build UID mapping.
    void registerLightpath(int demandId, ActiveLightpath &alp);

    /// Remove a lightpath from network state.
    void removeLightpath(int demandId);

    /// Evaluate network-wide QoT (standard AGC path).
    EvaluateLightpathResult evaluateNetwork();

    // Physical-layer changes (dynamic topology)
    // Called by the data plane itself (OpticalFiber, SwitchMatrix) when the
    // physical network changes at runtime, e.g. driven by the ScenarioManager.
    // The controller is NOT involved: it keeps its own (possibly stale) view.

    /// A fiber's attenuation changed: patch every lightpath crossing it,
    /// remember it for future lightpaths, and re-evaluate the network.
    /// The re-evaluation is coalesced: changes at the same simulation time (e.g. both directions
    /// of a span) are evaluated once, by an event at that time.
    void updateFiberAttenuation(const std::string &fiberUid, double attenuationDbPerKm, double nominalDbPerKm = NAN);
    /**
     * An EDFA's gain was set on the device (target-gain): it replaces the NED gainTarget for the
     * lightpaths through it, now and later, power mode and the GA optimizer keep it, and the
     * network is re-evaluated (coalesced, like updateFiberAttenuation)
     */
    void updateEdfaGain(const std::string &edfaUid, double gainDb);
    /// A transceiver's launch power changed (its transponder applied a new tx-power): the
    /// lightpaths it launches follow, and the network is re-evaluated
    void updateTransceiverTxPower(const std::string &transceiverUid, double txPowerDbm);

    /// Called after every network evaluation (e.g. by the controller, to check QoT alarms)
    void setEvaluationListener(std::function<void()> listener) { evaluationListener_ = std::move(listener); }

    /// A fiber was cut/repaired or a ROADM went down/up. Lightpaths crossing a
    /// down element are interrupted (removed from the propagation, so they no
    /// longer load the other channels); they are restored when all their
    /// elements are up again. Re-evaluates the network.
    void setElementState(const std::string &elementUid, bool up);

    bool isElementDown(const std::string &elementUid) const { return downElements_.count(elementUid) > 0; }
    bool isInterrupted(int demandId) const { return interruptedLightpaths_.count(demandId) > 0; }

    /// Evaluate network-wide QoT with GA optimizer.
    EvaluateLightpathResult evaluateWithGaOptimizer();

    /// Single-path QoT evaluation (legacy). Stores result in qotResults_.
    PathQoTResult evaluateSinglePath(int demandId, const CandidatePath &path,
                                     int startSlot, int slotsUsed,
                                     const std::string &modulationName = "",
                                     double rateGbps = 0.0,
                                     const std::string &operationalMode = "");

    /// Parse and evaluate <qot-lightpath> XML elements.
    void evaluateXmlLightpaths(cXMLElement *timeConfig);

    /// Apply degradation policy after QoT_update.
    /// Returns which demands to tear down (RSA cleanup is caller's responsibility).
    DegradationResult applyDegradationPolicy(int triggeringDemandId,
                                             const QoTUpdateResult &qotResult);

    /// Record current QoT state into OMNeT++ output vectors.
    void recordQoTVectors();

    /// Take a QoT snapshot for history export.
    void takeSnapshot(simtime_t time, int demandId, const std::string &trigger,
                      bool amplifiersOptimized = false,
                      const std::vector<EdfaOptimizationInfo> &edfaChanges = {},
                      const std::vector<EdfaSaturationEvent> &saturationEvents = {},
                      int agcIterations = 0, double agcMaxGainChangeDb = 0.0);

    // Queries
    bool isEnabled() const { return enabled_; }
    bool affectsRouting() const { return gnpyAffectsRouting_; }
    bool hasLightpath(int demandId) const;
    bool isFeasible(int demandId) const;
    const ActiveLightpath &getLightpath(int demandId) const;
    const NetworkQoTState &getNetworkState() const { return networkQoTState_; }

    // Feature toggles access
    const GnpyFeatureToggles &getToggles() const { return gnpyToggles_; }
    bool isGaOptimizerEnabled() const { return gnpyGaOptimizer_; }

    /// Encode original demandId + direction (0=fwd, 1=bwd) into a GNPy-safe ID.
    static inline int encodeDemandId(int demandId, int direction) { return (demandId << 1) | (direction & 1); }
    static inline int decodeDemandId(int encodedId) { return encodedId >> 1; }

    /// Set topology builder pointer (called by QoTEvaluator after init).
    void setTopologyBuilder(BuildTopology *builder) { builder_ = builder; }

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;
    virtual void refreshDisplay() const override;

  private:
    // ── Core engine state ──
    bool enabled_ = false;
    QoTEngine *qotEngine_ = nullptr;
    NetworkQoTState networkQoTState_;
    GnpyFeatureToggles gnpyToggles_;
    BuildTopology *builder_ = nullptr;

    // ── Signal parameters ──
    bool gnpyAffectsRouting_ = false;
    bool gnpyGaOptimizer_ = false;

    // ── Physical state (dynamic topology) ──
    std::map<std::string, double> fiberAttenuationOverrides_; // fiber uid → dB/km
    std::map<std::string, double> edfaGainOverrides_;         // EDFA uid → gain set on the device (dB)
    cMessage *reevaluateMsg_ = nullptr;                       // coalesced re-evaluation after attenuation changes
    std::string pendingTrigger_;
    std::function<void()> evaluationListener_;
    std::set<std::string> downElements_;                      // cut fibers / down ROADMs
    std::map<int, ActiveLightpath> interruptedLightpaths_;    // lightpaths crossing a down element
    cOutVector interruptedLightpathsVector_;

    bool crossesDownElement(const ActiveLightpath &alp) const;
    void applyFiberOverride(QoTElementDesc &elem) const;
    void applyEdfaOverride(QoTElementDesc &elem) const;
    /// Move lightpaths between active and interrupted according to downElements_.
    void refreshInterruptedLightpaths();
    /// Re-run QoT after a physical change and record snapshot/vectors.
    void reevaluateAfterPhysicalChange(const std::string &trigger);

    // ── Per-demand legacy results ──
    std::map<int, PathQoTResult> qotResults_;

    // ── UID → module path mapping ──
    std::map<std::string, std::string> uidToModulePath_;

    // ── Output vectors ──
    std::map<int, cOutVector *> gsnrVectors_;
    std::map<int, cOutVector *> osnrVectors_;
    std::map<int, cOutVector *> marginVectors_;
    std::map<std::string, cOutVector *> nodeMarginVectors_;

    // ── Observability ──
    std::string qotOutputDir_;
    std::string qotSummary_;

    // ── Internal helpers ──
    void updateUidMapping(const ActiveLightpath &alp);
    void updateQoTSummary();

    // CSV/JSON export (called in finish())
    void writeQoTHistoryCsv();
    void writeQoTNodeStateCsv();
    void writeQoTVisualizationJson();

    /// Look up per-element metrics for a given demand and element UID.
    const ElementQoTMetrics *findElementMetrics(int demandId, const std::string &elementUid) const;
};

#endif // GNPY_INTEGRATION
#endif // __GNPY_MODULE_H
