#ifndef __ML_BRIDGE_H
#define __ML_BRIDGE_H

#include <string>

namespace optical_network {
namespace ml {

struct CandidateFeatures {
    double lengthKm = 0.0;
    int hops = 0;
    double rateGbps = 0.0;
    int numSlots = 0;
    int startSlot = 0;
    double launchPowerDbm = 0.0;
    double occMaxNet = 0.0;
    int slotsUsedNet = 0;
    std::string modulationFormat;
};

struct ShadowPrediction {
    double logregProb = -1.0;
    double svmProb = -1.0;
    double logregDurationUs = 0.0;
    double svmDurationUs = 0.0;
    bool hasLogreg = false;
    bool hasSvm = false;
};

class MLBridge {
  public:
    static MLBridge &getInstance();

    // Start Python (if not already started), inject search paths,
    // import module (e.g. "ml_surrogate"), and call module.load(modelPath).
    void initialize(const std::string &scriptDir,
                    const std::string &moduleName,
                    const std::string &modelPath,
                    const std::string &venvSitePkgs);

    // Release cached Python objects before OMNeT++ shutdown.
    void finalize();

    bool isInitialized() const { return initialized_; }

    // Evaluates a candidate lightpath and returns probability of feasibility [0.0, 1.0].
    double predictFeasibility(const CandidateFeatures &feat);

    // Evaluates both LogReg and SVM simultaneously on the exact same candidate features.
    ShadowPrediction predictShadow(const CandidateFeatures &feat);

  private:
    MLBridge();
    ~MLBridge();
    MLBridge(const MLBridge &) = delete;
    MLBridge &operator=(const MLBridge &) = delete;

    bool initialized_ = false;

    // PIMPL to avoid exposing pybind11 headers in .h
    struct Impl;
    Impl *pimpl_ = nullptr;
};

} // namespace ml
} // namespace optical_network

#endif // __ML_BRIDGE_H
