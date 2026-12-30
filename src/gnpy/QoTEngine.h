//
// OMNeT Optical Network Simulator — GNPy Integration
//
// QoTEngine.h — Quality of Transmission engine.
//
// Defines data structures for describing lightpaths (from XML or automatic RSA)
// and provides evaluatePath(), which builds GNPy Python objects and runs
// per-step propagation to compute GSNR, OSNR, CD, and PMD at each element.
//
// Called by QoTEvaluator after RSA assigns a path and spectrum slots.
// All GNPy interaction is contained here and in GnpyBridge — no other ONS
// module needs to know about Python or pybind11.
//

#ifndef __QOT_ENGINE_H
#define __QOT_ENGINE_H

#include "oos_features.h"
#ifdef GNPY_INTEGRATION

#include <cmath>
#include <map>
#include <omnetpp.h>
#include <pybind11/pybind11.h>
#include <set>
#include <tuple>
#include <string>
#include <vector>
namespace py = pybind11;

using namespace omnetpp;

// Forward declarations
class NetworkQoTState;
struct ChannelState;
struct SpanInfo;
struct ActiveLightpath;

/// EDFA saturation event: emitted when GNPy clamps effective_gain below gainTarget.
struct EdfaSaturationEvent {
    std::string uid;        ///< EDFA element UID
    std::string spanKey;    ///< Span containing this EDFA
    double gainTargetDb;    ///< Configured gain target (dB)
    double effectiveGainDb; ///< Actual gain after saturation (dB)
    double gainReductionDb; ///< How much gain was lost (gainTarget - effective)
    double pinDb;           ///< Total input power (dBm)
    double poutDb;          ///< Total output power (dBm)
    int nch;                ///< Number of channels
};

// Result of a QoT_update() call.
struct QoTUpdateResult {
    bool success = false;
    int totalLightpaths = 0;
    int feasibleCount = 0;
    int infeasibleCount = 0;
    std::vector<int> degradedIds;                      // Previously feasible, now infeasible
    std::vector<int> improvedIds;                      // Previously infeasible, now feasible
    std::vector<EdfaSaturationEvent> saturationEvents; // EDFAs that saturated

    bool hasDegradation() const { return !degradedIds.empty(); }
    bool hasSaturation() const { return !saturationEvents.empty(); }
};

// Per-element QoT metrics recorded after each propagation step
struct ElementQoTMetrics {
    std::string uid;
    std::string type;      // "Fiber", "Edfa", "Roadm", "Transceiver"
    double signal_dbm;     // Signal power [dBm]
    double ase_dbm;        // ASE noise power [dBm]
    double nli_dbm;        // NLI noise power [dBm]
    double gsnr_db;        // Generalized SNR [dB]
    double osnr_db;        // OSNR (signal / ASE) [dB]
    double cd_ps_nm;       // Chromatic dispersion [ps/nm]
    double pmd_ps;         // PMD [ps]
    double gain_db = 0;    // EDFA effective gain [dB] (0 for non-EDFA elements)
    double out_voa_db = 0; // EDFA output VOA [dB] (0 for non-EDFA elements)
};

/// QoT of a lightpath against its OpenROADM operational mode (all OSNR values in 0.1 nm)
struct ModeQoT {
    double osnr01nmDb = NAN;      ///< final GSNR converted to the 0.1 nm reference
    double cdPenaltyDb = NAN;     ///< CD penalty, computed by GNPy; +inf out of spec
    double pmdPenaltyDb = NAN;    ///< PMD penalty, computed by GNPy; +inf out of spec
    double penaltyDb = NAN;       ///< cdPenaltyDb + pmdPenaltyDb
    double requiredOsnrDb = NAN;  ///< tolerance + GNPy penalty + RX-power penalty
    double marginDb = NAN;        ///< osnr01nmDb - requiredOsnrDb
};

struct OperationalMode;
/// QoT of a lightpath ending with these metrics. finalGsnrDb is in the signal bandwidth (baudRate).
ModeQoT evaluateModeQoT(const OperationalMode &mode, double finalGsnrDb, double baudRate, const ElementQoTMetrics &atReceiver);

// Full path QoT result including per-step evolution
struct PathQoTResult {
    std::string lightpathId;
    std::vector<ElementQoTMetrics> perElement;
    double finalGsnrDb;
    double finalOsnrDb;
    bool feasible;
    ModeQoT modeQoT;              ///< against the lightpath's operational mode
};

// Element descriptor parsed from XML <qot-lightpath>
struct QoTElementDesc {
    std::string type; // "Transceiver", "Fiber", "Edfa", "Roadm"
    std::string uid;
    std::string typeVariety;   // Equipment type variety (for Edfa)
    double length = 0;         // km (Fiber)
    double attenuation = 0.2;  // dB/km (Fiber)
    double dispersion = 16.7;  // ps/(nm*km) (Fiber)
    double gamma = 1.27e-3;    // 1/(W*m) (Fiber) — GNPy uses per-meter
    double pmdCoef = 0.1;      // ps/sqrt(km) (Fiber)
    double gainTarget = 0;     // dB (Edfa)
    bool gainFixed = false;    // Edfa: a gain set on the device, kept by power mode and the GA optimizer
    double tiltTarget = 0;     // dB (Edfa)
    double noiseFigure = 5.0;  // dB (Edfa, fallback)
    double txPower = 0;        // dBm (Transceiver)
    double targetPchOut = -99; // dBm (Roadm, -99 means use catalog default)
    double dropPchOut = -99;   // dBm (Roadm drop toward a transceiver, -99 means targetPchOut)
    std::string roadmPathType; // "add", "drop" or "express" (Roadm), set by assignRoadmPathTypes()

    // Power mode fields (computed at runtime by computePowerModeGains)
    double effectiveGain = 0; // dB, computed in power mode (-1 = use gainTarget)
    double outVoa = 0;         // dB, computed in power mode
    double deltaP = 0;         // dB, target power deviation
};

// Lightpath descriptor parsed from XML
struct QoTLightpathDesc {
    std::string id;
    std::string operationalMode;  // OpenROADM operational mode: sets baud rate and TX OSNR, judges the QoT
    std::string src;
    std::string dst;
    double txPower = 0.0;        // dBm
    double baudRate = 32e9;      // Baud
    double spacing = 50e9;       // Hz
    double rollOff = 0.15;
    double txOsnr = 40.0;   // dB
    double fMin = 191.6e12; // Hz (C-band start, matches ONS grid)
    double fMax = 195.9e12; // Hz (C-band end, matches ONS grid)
    std::vector<QoTElementDesc> elements;
};

// Feature toggles read from NED parameters at initialization.
// Controls which GNPy impairments are enabled during QoT_update().
struct GnpyFeatureToggles {
    // Master switch
    bool enabled = false;

    // QoT update triggers
    bool qotUpdateOnAllocation = true;
    bool qotUpdateOnTeardown = true;

    // Physical impairment toggles
    bool nliEnabled = true;              // Nonlinear interference (fiber)
    bool aseEnabled = true;              // ASE noise (amplifiers)
    bool pmdEnabled = true;              // PMD accumulation
    bool cdEnabled = true;               // Chromatic dispersion tracking
    bool roadmImpairmentEnabled = true;  // ROADM filtering/loss/PMD
    bool transceiverNoiseEnabled = true; // TX OSNR modeling

    // Optimization toggles
    bool powerMode = false;               // true = EDFA gains from span loss (constant-power), false = fixed from XML
    bool nfOptimizedAgc = false;          // true = run EDFAs at gain_flatmax (min NF), VOA absorbs excess
    bool powerEqualizationEnabled = true; // true = ROADM equalizes to target_pch_out, false = loss only

    // Routing impact
    bool affectsRouting = false; // QoT feasibility can reject demands

    // NLI model selection
    std::string nliMethod = "gn_model_analytic"; // "gn_model_analytic", "ggn_spectrally_separated", "ggn_approx"
    bool ramanEnabled = false;

    // Degradation policy: "log-only", "block-new", "tear-down-weakest"
    std::string degradationPolicy = "log-only";

    // Probe channels (noise floor observation at unused spectrum positions)
    bool probeChannelsEnabled = false;
    double probeFMin = 191.6e12; // Hz (matches ONS grid)
    double probeFMax = 195.9e12; // Hz (matches ONS grid)
    double probeSpacing = 50e9;  // Hz

    // ITU-T grid definition. Read from OpticalGrid module
    double onsGridMinFreqHz;
    double gridMaxFreqHz;
    double gridSlotWidthHz;

    // AGC convergence parameters (iterative gain regulation).
    // After the initial gain setup, QoT_update is repeated until EDFA gains
    // stabilize (max change < agcConvergenceDb) or agcMaxIterations is reached.
    int agcMaxIterations = 3;      // Max propagation passes
    double agcConvergenceDb = 0.1; // Stop when max gain change < this (dB)
};

/// Per-EDFA before/after information when amplifier optimization is applied.
struct EdfaOptimizationInfo {
    std::string uid;          ///< EDFA element UID (e.g., "edfa amp1")
    std::string spanKey;      ///< Span containing this EDFA ("srcNode->dstNode")
    double originalGainDb;    ///< Gain before optimization (from XML gainTarget)
    double optimizedGainDb;   ///< Gain after optimization (power-mode computed)
    double optimizedDeltaPDb; ///< Computed delta_p power deviation [dB]
    double optimizedOutVoaDb; ///< Computed output VOA [dB]
};

/// Complete result from evaluateLightpathQoT().
struct EvaluateLightpathResult {
    QoTUpdateResult networkResult;                     ///< Feasibility of all lightpaths
    bool amplifiersOptimized = false;                  ///< Whether optimization was applied
    std::vector<EdfaOptimizationInfo> edfaChanges;     ///< Per-EDFA changes (empty if not optimized)
    std::vector<EdfaSaturationEvent> saturationEvents; ///< EDFAs that saturated during propagation
    int agcIterations = 1;                             ///< How many AGC iterations ran
    double agcMaxGainChangeDb = 0.0;                   ///< Final max gain change at convergence
};

// EdfaPowerParams and SpanDesignParams are defined in GnpyBridge.h
// (nested inside GnpyBridge) and accessed via GnpyBridge::getEdfaPowerParams()
// and GnpyBridge::getSpanDesignParams().

class QoTEngine
{
  public:
    QoTEngine() = default;
    ~QoTEngine() = default;

    // --- Legacy API (kept for backward compatibility with <qot-lightpath> XML) ---

    // Evaluate a single lightpath independently (no inter-channel NLI)
    PathQoTResult evaluatePath(const QoTLightpathDesc &lightpath);

    // Parse <qot-lightpath> XML elements into descriptors
    static std::vector<QoTLightpathDesc> parseLightpaths(cXMLElement *timeConfig);

    // Sets roadmPathType on every Roadm of an element chain. A transparent segment runs
    // between two transceivers: its first ROADM adds the channel, its last drops it, and
    // the ones in between express it. A segment with a single ROADM (add and drop on the
    // same node) is modeled as add only, since GNPy has no add-drop path type.
    static void assignRoadmPathTypes(std::vector<QoTElementDesc> &elements);

    // --- Developer-Friendly QoT API ---

    // Add a lightpath to the network. Can be called multiple times before evaluation.
    // The lightpath's element chain, spectrum assignment, and signal parameters
    // are stored in networkState for the next evaluateLightpathQoT() call.
    void registerLightpath(NetworkQoTState &networkState,
                           int demandId,
                           const ActiveLightpath &lightpath);

    // Remove a lightpath from the network. Frees its spectrum and spans.
    // Call evaluateLightpathQoT() afterwards to see the updated network state.
    void removeLightpath(NetworkQoTState &networkState,
                         int demandId);

    // Propagate all registered lightpaths through the network using GNPy.
    // Returns per-lightpath feasibility, per-element metrics, and EDFA changes.
    //
    // When toggles.powerMode=false: Use fixed gains from XML (constant-gain mode).
    //   Shows the network "as deployed" with user-specified EDFA settings.
    //
    // When toggles.powerMode=true: Compute optimal gains for every EDFA
    //   based on span loss, power targets, and equipment catalog limits.
    //   The optimized gains are written back to networkState spans so they
    //   persist in snapshots and CSV output.
    EvaluateLightpathResult evaluateLightpathQoT(
        NetworkQoTState &networkState,
        const GnpyFeatureToggles &toggles);

    // --- Network-wide QoT (internal engine) ---

    // Re-evaluate all active lightpaths in the network.
    // Propagates through physical spans with all co-propagating channels
    // so that NLI correctly reflects multi-channel loading.
    // Updates channel states and per-lightpath metrics in networkState.
    QoTUpdateResult QoT_update(NetworkQoTState &networkState,
                               const GnpyFeatureToggles &toggles);

  private:
    // Build a GNPy element Python object from a QoTElementDesc.
    // Uses equipment catalog for default parameters.
    // toggles control which impairments are active.
    py::object buildGnpyElement(const QoTElementDesc &desc,
                                const GnpyFeatureToggles &toggles,
                                double refPowerDbm);

    // Propagate SI through a single span (fiber segments + EDFAs).
    // Updates channel states in the output vectors.
    // After each EDFA, reads back GNPy's actual operating state (effective_gain,
    // out_voa, nch, pin_db) and writes it to the span element descriptor.
    // If elementStates is non-null, stores per-channel SI at the output of
    // every internal element (Fiber, Edfa) keyed by element UID.
    // If saturationEvents is non-null, appends any EDFA saturation detections.
    void propagateSpan(SpanInfo &span,
                       std::vector<ChannelState> &channels,
                       const GnpyFeatureToggles &toggles,
                       std::map<std::string, std::map<int, ChannelState>> *elementStates = nullptr,
                       std::map<std::string, std::string> *elementTypes = nullptr,
                       std::vector<EdfaSaturationEvent> *saturationEvents = nullptr);

    // Process a ROADM/OXC node: route channels from input degrees to output degrees.
    // Applies ROADM impairments if enabled.
    void processRoadmNode(const std::string &nodeUid,
                          NetworkQoTState &networkState,
                          const GnpyFeatureToggles &toggles);

    // Compute topological ordering of spans for propagation.
    // Returns span keys in order such that all input spans of a node
    // are processed before its output spans.
    std::vector<std::string> topologicalSortSpans(
        const NetworkQoTState &networkState) const;

    // Extract per-lightpath metrics from network state after propagation.
    void extractLightpathMetrics(NetworkQoTState &networkState, const GnpyFeatureToggles &toggles);

    // roadm-osnr (dB, 0.1 nm reference) of a ROADM path type in the equipment catalog,
    // or NaN if the catalog sets none. Cached by (typeVariety, pathType, frequency).
    double roadmOsnrDb(const QoTElementDesc &roadm, double frequencyHz);
    std::map<std::tuple<std::string, std::string, double>, double> roadmOsnrCache_;

    // Compute EDFA gain/VOA in power mode (mirrors GNPy's network.py logic).
    // Modifies element descriptors in-place with computed effectiveGain and outVoa.
    // sourceOffsetDb is the per-channel power entering the span minus refPowerDbm:
    // 0 after a transceiver, the equalized output minus the reference after a ROADM.
    void computePowerModeGains(
        std::vector<QoTElementDesc> &elements,
        double refPowerDbm,
        int numChannels,
        const GnpyFeatureToggles &toggles,
        double sourceOffsetDb = 0.0);

    // Per-channel output power (dBm) a ROADM equalizes to: its targetPchOut, or the
    // catalog's target_pch_out_db for its typeVariety. Cached by typeVariety.
    double roadmTargetPchOutDbm(const QoTElementDesc &roadm);
    std::map<std::string, double> roadmTargetCache_;

    // Compute optimal EDFA gains network-wide using power-mode formula.
    // Writes optimized gains back into networkState span elements and
    // returns per-EDFA before/after information.
    std::vector<EdfaOptimizationInfo> optimizeNetworkAmplifiers(
        NetworkQoTState &networkState,
        const GnpyFeatureToggles &toggles);

    // AGC convergence helpers
    std::map<std::string, double> captureEdfaGains(const NetworkQoTState &state) const;
    double computeMaxGainChange(const std::map<std::string, double> &prev,
                                const std::map<std::string, double> &curr) const;
};

#endif // GNPY_INTEGRATION
#endif // __QOT_ENGINE_H
