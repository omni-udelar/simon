//
// OMNeT Optical Network Simulator
//

#include "controller/QoTEvaluator.h"

#include <chrono>
#include <filesystem>

#ifdef GNPY_INTEGRATION

namespace {

/// Adds the time it exists, minus its pauses, to a total in us
class Stopwatch
{
    using Clock = std::chrono::steady_clock;
    double &totalUs_;
    Clock::time_point start_ = Clock::now();
    bool running_ = true;

  public:
    explicit Stopwatch(double &totalUs) : totalUs_(totalUs) {}
    ~Stopwatch() { pause(); }

    void pause()
    {
        if (running_)
            totalUs_ += std::chrono::duration<double, std::micro>(Clock::now() - start_).count();
        running_ = false;
    }
    void resume()
    {
        start_ = Clock::now();
        running_ = true;
    }
};

} // namespace

void QoTEvaluator::initialize(cComponent *owner, BuildTopology *builder)
{
    builder_ = builder;
    gnpyEnabled_ = owner->par("gnpyEnabled").boolValue();
    mlSurrogateEnabled_ = owner->par("mlSurrogateEnabled").boolValue();

    if (gnpyEnabled_) {
        gnpyModule_ = check_and_cast<GnpyModule *>(owner->getParentModule()->getSubmodule("gnpyModule"));
        gnpyModule_->setTopologyBuilder(builder);
        mlLogger_.init("ml_dataset.h5");
        EV << "QoTEvaluator: GNPy integration enabled, delegating to GnpyModule\n";
    }
    else if (mlSurrogateEnabled_) {
        mlSurrogateThreshold_ = owner->par("mlSurrogateThreshold").doubleValue();
        mlRecordTiming_ = owner->par("mlRecordTiming").boolValue();
        optical_network::ml::MLBridge::getInstance().initialize(
            owner->par("mlScriptDir").stdstringValue(), owner->par("mlModuleName").stdstringValue(),
            owner->par("mlModelPath").stdstringValue(), owner->par("mlVenvSitePkgs").stdstringValue());
        mlLogger_.init("ml_dataset.h5");
        EV << "QoTEvaluator: ML Surrogate integration enabled (threshold=" << mlSurrogateThreshold_ << ")\n";
    }

    mlShadowEnabled_ = owner->par("mlShadowEnabled").boolValue();
    mlShadowCsvPath_ = owner->par("mlShadowCsvPath").stdstringValue();
    if (!mlShadowEnabled_)
        return;

    mlSurrogateThreshold_ = owner->par("mlSurrogateThreshold").doubleValue();
    mlRecordTiming_ = owner->par("mlRecordTiming").boolValue();
    optical_network::ml::MLBridge::getInstance().initialize(
        owner->par("mlScriptDir").stdstringValue(), owner->par("mlModuleName").stdstringValue(),
        owner->par("mlModelPath").stdstringValue(), owner->par("mlVenvSitePkgs").stdstringValue());

    if (mlShadowCsvPath_.empty())
        return;
    std::filesystem::path p(mlShadowCsvPath_);
    if (p.has_parent_path())
        std::filesystem::create_directories(p.parent_path());
    shadowCsvFile_.open(mlShadowCsvPath_, std::ios::out | std::ios::trunc);
    if (shadowCsvFile_.is_open()) {
        shadowCsvFile_ << "sim_time_s,demand_id,src,dst,rate_gbps,modulation,length_km,hops,"
                       << "num_slots,start_slot,occ_max_net,slots_used_net,"
                       << "gnpy_feasible,gnpy_osnr01nm_db,gnpy_required_osnr_db,gnpy_margin_db,"
                       << "logreg_prob,logreg_decision,logreg_time_us,"
                       << "svm_prob,svm_decision,svm_time_us\n";
        EV << "QoTEvaluator: Shadow mode CSV enabled at: " << mlShadowCsvPath_ << "\n";
    }
    else {
        EV_ERROR << "QoTEvaluator: Could not open shadow CSV file: " << mlShadowCsvPath_ << "\n";
    }
}

void QoTEvaluator::finish()
{
    if (gnpyEnabled_ || mlSurrogateEnabled_)
        mlLogger_.finish();
    if (mlSurrogateEnabled_)
        optical_network::ml::MLBridge::getInstance().finalize();
    if (mlShadowEnabled_) {
        if (shadowCsvFile_.is_open()) {
            shadowCsvFile_.close();
            EV << "QoTEvaluator: Shadow CSV saved successfully to: " << mlShadowCsvPath_ << "\n";
        }
        optical_network::ml::MLBridge::getInstance().finalize();
    }
}

bool QoTEvaluator::gnpyActive() const
{
    return gnpyEnabled_ && gnpyModule_;
}

std::string QoTEvaluator::mode() const
{
    return gnpyEnabled_ ? "gnpy" : mlSurrogateEnabled_ ? "ml" : "none";
}

std::string QoTEvaluator::rejectionReason() const
{
    return mlSurrogateEnabled_ ? "QOT_ML" : gnpyEnabled_ ? "QOT_GNPY" : "QOT";
}

void QoTEvaluator::evaluateXmlLightpaths(cXMLElement *timeConfig)
{
    if (gnpyActive())
        gnpyModule_->evaluateXmlLightpaths(timeConfig);
}

void QoTEvaluator::beforeCommit(const std::string &src, const std::string &dst, double rateGbps)
{
    if (!gnpyEnabled_ && !mlSurrogateEnabled_)
        return;
    optical_network::ml::RequestFeature req;
    req.req_src = src;
    req.req_dst = dst;
    req.req_rate_gbps = rateGbps;
    mlLogger_.takePhotoBefore(req, *builder_, gnpyModule_ ? &(gnpyModule_->getNetworkState()) : nullptr);
}

optical_network::ml::CandidateFeatures QoTEvaluator::candidateFeatures(double rateGbps, const CommittedLightpath &lp) const
{
    optical_network::ml::CandidateFeatures feat;
    feat.lengthKm = lp.forward.totalLengthKm;
    feat.hops = lp.forward.hops;
    feat.rateGbps = rateGbps;
    feat.numSlots = lp.slotsUsed;
    feat.startSlot = lp.startSlot;
    feat.launchPowerDbm = 0.0;
    feat.modulationFormat = lp.modulation;

    // network-wide slot statistics
    int totalSlots = 0;
    float maxOcc = 0.0f;
    for (const auto &uptr : builder_->getTopology().allLinks) {
        int occ = uptr->slots.count();
        totalSlots += occ;
        float ratio = (uptr->slots.size() > 0) ? (float)occ / (float)uptr->slots.size() : 0.0f;
        if (ratio > maxOcc)
            maxOcc = ratio;
    }
    feat.occMaxNet = maxOcc;
    feat.slotsUsedNet = totalSlots;
    return feat;
}

bool QoTEvaluator::admit(int demandId, const std::string &src, const std::string &dst, double rateGbps, LightpathAllocator &allocator)
{
    const CommittedLightpath &lp = *allocator.lightpath(demandId);
    if (gnpyEnabled_ || mlSurrogateEnabled_)
        mlLogger_.updateRequestFeatures(lp.slotsUsed, lp.startSlot, lp.forward.hops, lp.forward.totalLengthKm, lp.modulation,
                                        0.0f); // Default 0 dBm launch power

    decisionTimeUs_ = 0.0;
    Stopwatch stopwatch(decisionTimeUs_);

    bool infeasible = false;
    float logOsnr = -99.0f;
    float logRequiredOsnr = -99.0f;

    if (gnpyActive()) {
        int fwdId = GnpyModule::encodeDemandId(demandId, 0);
        int bwdId = GnpyModule::encodeDemandId(demandId, 1);

        if (gnpyModule_->getToggles().qotUpdateOnAllocation) {
            ActiveLightpath alpFwd = gnpyModule_->buildActiveLightpath(fwdId, lp.forward, lp.startSlot, lp.slotsUsed, lp.modulation,
                                                                       rateGbps, lp.operationalMode);
            gnpyModule_->registerLightpath(fwdId, alpFwd);

            if (!lp.backward.links.empty()) {
                ActiveLightpath alpBwd = gnpyModule_->buildActiveLightpath(bwdId, lp.backward, lp.startSlot, lp.slotsUsed, lp.modulation,
                                                                           rateGbps, lp.operationalMode);
                gnpyModule_->registerLightpath(bwdId, alpBwd);
            }

            EvaluateLightpathResult evalResult;
            if (gnpyModule_->isGaOptimizerEnabled()) {
                evalResult = gnpyModule_->evaluateWithGaOptimizer();
                stopwatch.pause();
                gnpyModule_->takeSnapshot(simTime(), fwdId, "allocation_ga", evalResult.amplifiersOptimized, evalResult.edfaChanges,
                                          evalResult.saturationEvents, evalResult.agcIterations, evalResult.agcMaxGainChangeDb);
            }
            else {
                evalResult = gnpyModule_->evaluateNetwork();
                stopwatch.pause();
                gnpyModule_->takeSnapshot(simTime(), fwdId, "allocation", evalResult.amplifiersOptimized, evalResult.edfaChanges,
                                          evalResult.saturationEvents, evalResult.agcIterations, evalResult.agcMaxGainChangeDb);
            }

            QoTUpdateResult qotResult = evalResult.networkResult;
            gnpyModule_->recordQoTVectors();
            stopwatch.resume();

            // the controller acts on GNPy results only when it is allowed to (gnpyAffectsRouting);
            // a new lightpath that is infeasible itself is refused below, so it degrades no one
            bool selfFeasible = (!gnpyModule_->hasLightpath(fwdId) || gnpyModule_->isFeasible(fwdId))
                             && (!gnpyModule_->hasLightpath(bwdId) || gnpyModule_->isFeasible(bwdId));
            GnpyModule::DegradationResult degradation;
            if (gnpyModule_->affectsRouting() && selfFeasible)
                degradation = gnpyModule_->applyDegradationPolicy(fwdId, qotResult);
            // the controller tears them down: devices, spectrum and service record
            tornDown_.insert(tornDown_.end(), degradation.teardownIds.begin(), degradation.teardownIds.end());

            if (degradation.rejectTriggering) {
                EV << "[GNPy] Degradation policy rejected demand " << demandId << " - Fallback triggered\n";
                gnpyModule_->removeLightpath(fwdId);
                gnpyModule_->removeLightpath(bwdId);
                allocator.release(demandId);

                gnpyModule_->evaluateNetwork();
                stopwatch.pause();
                gnpyModule_->takeSnapshot(simTime(), fwdId, "rollback");
                gnpyModule_->recordQoTVectors();
                return false;
            }
        }

        if (gnpyModule_->hasLightpath(fwdId)) {
            infeasible = !gnpyModule_->isFeasible(fwdId);
            const ActiveLightpath &lp = gnpyModule_->getLightpath(fwdId);
            // against the operational mode: OSNR and required OSNR, both in 0.1 nm
            logOsnr = lp.modeQoT.osnr01nmDb;
            logRequiredOsnr = lp.modeQoT.requiredOsnrDb;
        }
        if (!infeasible && gnpyModule_->hasLightpath(bwdId))
            infeasible = !gnpyModule_->isFeasible(bwdId);

        if (gnpyModule_->affectsRouting() && infeasible) {
            EV << "[GNPy] Path INFEASIBLE → undoing slot allocation for demand " << demandId << " - Fallback triggered\n";
            gnpyModule_->removeLightpath(fwdId);
            gnpyModule_->removeLightpath(bwdId);
            // the established lightpaths return to their state without it
            gnpyModule_->evaluateNetwork();
            stopwatch.pause();
            gnpyModule_->takeSnapshot(simTime(), fwdId, "rollback");
            gnpyModule_->recordQoTVectors();
        }

        stopwatch.pause();   // the decision is taken

        if (mlShadowEnabled_) {
            optical_network::ml::CandidateFeatures feat = candidateFeatures(rateGbps, lp);
            auto shadowRes = optical_network::ml::MLBridge::getInstance().predictShadow(feat);

            int gnpyFeas = infeasible ? 0 : 1;
            int logregDec = (shadowRes.hasLogreg && shadowRes.logregProb >= mlSurrogateThreshold_) ? 1 : 0;
            int svmDec = (shadowRes.hasSvm && shadowRes.svmProb >= mlSurrogateThreshold_) ? 1 : 0;
            double marginDb = logOsnr - logRequiredOsnr;

            if (shadowCsvFile_.is_open()) {
                shadowCsvFile_ << simTime().dbl() << "," << demandId << "," << src << "," << dst << "," << rateGbps << ","
                               << feat.modulationFormat << "," << feat.lengthKm << "," << feat.hops << "," << feat.numSlots << ","
                               << feat.startSlot << "," << feat.occMaxNet << "," << feat.slotsUsedNet << "," << gnpyFeas << ","
                               << logOsnr << "," << logRequiredOsnr << "," << marginDb << "," << shadowRes.logregProb << ","
                               << logregDec << "," << shadowRes.logregDurationUs << "," << shadowRes.svmProb << "," << svmDec << ","
                               << shadowRes.svmDurationUs << "\n";
                shadowCsvFile_.flush();
            }

            EV << "[Shadow Mode] Demand " << demandId << " (" << rateGbps << "G " << feat.modulationFormat
               << ") -> GNPy=" << (gnpyFeas ? "FEASIBLE" : "INFEASIBLE") << " (" << logOsnr << " dB)"
               << " | LogReg=" << shadowRes.logregProb << " (" << shadowRes.logregDurationUs << " us)"
               << " | SVM=" << shadowRes.svmProb << " (" << shadowRes.svmDurationUs << " us)\n";
        }
    }
    else if (mlSurrogateEnabled_) {
        optical_network::ml::CandidateFeatures feat = candidateFeatures(rateGbps, lp);

        std::chrono::high_resolution_clock::time_point tStart;
        if (mlRecordTiming_)
            tStart = std::chrono::high_resolution_clock::now();

        double prob = optical_network::ml::MLBridge::getInstance().predictFeasibility(feat);
        stopwatch.pause();

        if (mlRecordTiming_) {
            auto tEnd = std::chrono::high_resolution_clock::now();
            double durationUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
            EV << "[ML Surrogate] Inferencia completada en " << durationUs << " us. P(feasible)=" << prob << "\n";
        }
        else {
            EV << "[ML Surrogate] Inferencia QoT P(feasible)=" << prob << " (umbral=" << mlSurrogateThreshold_ << ")\n";
        }

        infeasible = (prob < mlSurrogateThreshold_);
    }

    if (gnpyEnabled_ || mlSurrogateEnabled_)
        mlLogger_.takePhotoAfterAndLog(infeasible ? 0 : 1, logOsnr, logRequiredOsnr);

    // the ML surrogate always affects routing
    bool affectsRouting = gnpyActive() ? gnpyModule_->affectsRouting() : mlSurrogateEnabled_;
    if (affectsRouting && infeasible) {
        allocator.release(demandId);
        return false;
    }
    return true;
}

void QoTEvaluator::registerCommitted(int demandId, const LightpathAllocator &allocator, const char *trigger)
{
    const CommittedLightpath *lp = allocator.lightpath(demandId);
    if (!gnpyActive() || !lp)
        return;
    int fwdId = GnpyModule::encodeDemandId(demandId, 0);
    int bwdId = GnpyModule::encodeDemandId(demandId, 1);
    ActiveLightpath fwd = gnpyModule_->buildActiveLightpath(fwdId, lp->forward, lp->startSlot, lp->slotsUsed, lp->modulation,
                                                            lp->rateGbps, lp->operationalMode);
    gnpyModule_->registerLightpath(fwdId, fwd);
    if (!lp->backward.links.empty()) {
        ActiveLightpath bwd = gnpyModule_->buildActiveLightpath(bwdId, lp->backward, lp->startSlot, lp->slotsUsed, lp->modulation,
                                                                lp->rateGbps, lp->operationalMode);
        gnpyModule_->registerLightpath(bwdId, bwd);
    }
    evaluate(demandId, trigger);
}

void QoTEvaluator::remove(int demandId, bool evaluate)
{
    if (!gnpyActive())
        return;
    int fwdId = GnpyModule::encodeDemandId(demandId, 0);
    int bwdId = GnpyModule::encodeDemandId(demandId, 1);
    if (!gnpyModule_->hasLightpath(fwdId) && !gnpyModule_->hasLightpath(bwdId))
        return;
    gnpyModule_->removeLightpath(fwdId);
    gnpyModule_->removeLightpath(bwdId);
    if (evaluate)
        this->evaluate(demandId, "teardown");
}

void QoTEvaluator::removeOnTeardown(int demandId)
{
    if (!gnpyActive() || !gnpyModule_->getToggles().qotUpdateOnTeardown)
        return;
    int fwdId = GnpyModule::encodeDemandId(demandId, 0);
    int bwdId = GnpyModule::encodeDemandId(demandId, 1);
    bool hadFwd = gnpyModule_->hasLightpath(fwdId);
    bool hadBwd = gnpyModule_->hasLightpath(bwdId);
    gnpyModule_->removeLightpath(fwdId);
    gnpyModule_->removeLightpath(bwdId);
    if (!hadFwd && !hadBwd)
        return;
    auto evalResult = gnpyModule_->evaluateNetwork();
    QoTUpdateResult qotResult = evalResult.networkResult;
    gnpyModule_->takeSnapshot(simTime(), fwdId, "teardown", evalResult.amplifiersOptimized, evalResult.edfaChanges,
                              evalResult.saturationEvents, evalResult.agcIterations, evalResult.agcMaxGainChangeDb);
    gnpyModule_->recordQoTVectors();
    if (!qotResult.improvedIds.empty())
        EV << "[GNPy] After teardown of " << demandId << ": " << qotResult.improvedIds.size() << " lightpath(s) improved\n";
}

void QoTEvaluator::evaluate(int demandId, const char *trigger)
{
    if (!gnpyActive())
        return;
    auto evalResult = gnpyModule_->evaluateNetwork();
    gnpyModule_->takeSnapshot(simTime(), GnpyModule::encodeDemandId(demandId, 0), trigger, evalResult.amplifiersOptimized,
                              evalResult.edfaChanges, evalResult.saturationEvents, evalResult.agcIterations,
                              evalResult.agcMaxGainChangeDb);
    gnpyModule_->recordQoTVectors();
}

void QoTEvaluator::setEvaluationListener(std::function<void()> listener)
{
    if (gnpyModule_)
        gnpyModule_->setEvaluationListener(std::move(listener));
}

#else // GNPY_INTEGRATION

void QoTEvaluator::initialize(cComponent *, BuildTopology *) {}
void QoTEvaluator::finish() {}
bool QoTEvaluator::gnpyActive() const { return false; }
std::string QoTEvaluator::mode() const { return "none"; }
std::string QoTEvaluator::rejectionReason() const { return "QOT"; }
void QoTEvaluator::evaluateXmlLightpaths(cXMLElement *) {}
void QoTEvaluator::beforeCommit(const std::string &, const std::string &, double) {}
bool QoTEvaluator::admit(int, const std::string &, const std::string &, double, LightpathAllocator &) { return true; }
void QoTEvaluator::registerCommitted(int, const LightpathAllocator &, const char *) {}
void QoTEvaluator::remove(int, bool) {}
void QoTEvaluator::removeOnTeardown(int) {}
void QoTEvaluator::evaluate(int, const char *) {}
void QoTEvaluator::setEvaluationListener(std::function<void()>) {}

#endif // GNPY_INTEGRATION
