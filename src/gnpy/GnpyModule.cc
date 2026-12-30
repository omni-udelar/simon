//
// OMNeT Optical Network Simulator
//
// GnpyModule.cc — Centralized GNPy physical-layer impairment simulation service.
//

#include "gnpy/GnpyModule.h"
#ifdef GNPY_INTEGRATION

#include "common/BuildTopology.h"
#include "common/OpticalRole.h"
#include "common/elementAccess.h"
#include "gnpy/GnpyBridge.h"
#include "gnpy/QoTOptimizer.h"
#include "rsa/Modulation.h"
#include "rsa/OperationalMode.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>

using namespace omnetpp;

Define_Module(GnpyModule);

// =====================================================================
// Lifecycle
// =====================================================================

GnpyModule::~GnpyModule()
{
    cancelAndDelete(reevaluateMsg_);
    for (auto &[id, vec] : gsnrVectors_)
        delete vec;
    for (auto &[id, vec] : osnrVectors_)
        delete vec;
    for (auto &[id, vec] : marginVectors_)
        delete vec;
    for (auto &[uid, vec] : nodeMarginVectors_)
        delete vec;
    gsnrVectors_.clear();
    osnrVectors_.clear();
    marginVectors_.clear();
    nodeMarginVectors_.clear();

    delete qotEngine_;
    qotEngine_ = nullptr;
}

void GnpyModule::initialize()
{
    enabled_ = true;
    interruptedLightpathsVector_.setName("interruptedLightpaths");

    std::string eqptConfig = par("eqptConfig").stdstringValue();
    std::string venvSitePkgs = par("venvSitePkgs").stdstringValue();

    // Resolve relative eqptConfig path to absolute
    if (!eqptConfig.empty() && eqptConfig[0] != '/') {
        char resolved[PATH_MAX];
        if (realpath(eqptConfig.c_str(), resolved) != nullptr) {
            eqptConfig = resolved;
        } else {
            EV_WARN << "GnpyModule: cannot resolve eqptConfig path: " << eqptConfig << std::endl;
        }
    }

    GnpyBridge::getInstance().initialize(eqptConfig, venvSitePkgs);
    qotEngine_ = new QoTEngine();

    // Read signal parameters
    gnpyAffectsRouting_ = par("gnpyAffectsRouting").boolValue();
    gnpyGaOptimizer_ = par("gnpyGaOptimizer").boolValue();

    // Read feature toggles
    gnpyToggles_.enabled = true;
    gnpyToggles_.qotUpdateOnAllocation = par("gnpyQotUpdateOnAllocation").boolValue();
    gnpyToggles_.qotUpdateOnTeardown = par("gnpyQotUpdateOnTeardown").boolValue();
    gnpyToggles_.nliEnabled = par("gnpyNliEnabled").boolValue();
    gnpyToggles_.aseEnabled = par("gnpyAseEnabled").boolValue();
    gnpyToggles_.pmdEnabled = par("gnpyPmdEnabled").boolValue();
    gnpyToggles_.cdEnabled = par("gnpyCdEnabled").boolValue();
    gnpyToggles_.roadmImpairmentEnabled = par("gnpyRoadmImpairmentEnabled").boolValue();
    gnpyToggles_.transceiverNoiseEnabled = par("gnpyTransceiverNoiseEnabled").boolValue();
    gnpyToggles_.powerMode = par("gnpyPowerMode").boolValue();
    gnpyToggles_.nfOptimizedAgc = par("gnpyNfOptimizedAgc").boolValue();
    gnpyToggles_.powerEqualizationEnabled = par("gnpyPowerEqualizationEnabled").boolValue();
    gnpyToggles_.affectsRouting = gnpyAffectsRouting_;
    gnpyToggles_.nliMethod = par("gnpyNliMethod").stdstringValue();
    gnpyToggles_.ramanEnabled = par("gnpyRamanEnabled").boolValue();
    gnpyToggles_.degradationPolicy = par("gnpyDegradationPolicy").stdstringValue();
    if (gnpyToggles_.degradationPolicy != "log-only" && !gnpyAffectsRouting_)
        throw cRuntimeError("GnpyModule: gnpyDegradationPolicy '%s' acts on GNPy results; it needs gnpyAffectsRouting = true",
                            gnpyToggles_.degradationPolicy.c_str());
    gnpyToggles_.probeChannelsEnabled = par("gnpyProbeChannelsEnabled").boolValue();
    gnpyToggles_.probeSpacing = par("gnpyProbeSpacing").doubleValueInUnit("Hz");
    gnpyToggles_.agcMaxIterations = par("gnpyAgcMaxIterations").intValue();
    gnpyToggles_.agcConvergenceDb = par("gnpyAgcConvergenceDb").doubleValueInUnit("dB");

    // The OpticalGrid submodule is the source of truth for grid geometry.
    cModule *gridMod = getParentModule()->getSubmodule("grid");
    if (!gridMod)
        throw cRuntimeError("GnpyModule requires an OpticalGrid submodule named 'grid' in the "
                            "parent network; it is the source of truth for grid geometry "
                            "(minEdgeFreq / maxEdgeFreq / slotWidthGranularity)");

    gnpyToggles_.onsGridMinFreqHz = gridMod->par("minEdgeFreq").doubleValue() * 1e12;
    gnpyToggles_.gridMaxFreqHz = gridMod->par("maxEdgeFreq").doubleValue() * 1e12;
    gnpyToggles_.gridSlotWidthHz = gridMod->par("slotWidthGranularity").doubleValue() * 1e12;
    gnpyToggles_.probeFMin = gnpyToggles_.onsGridMinFreqHz;
    gnpyToggles_.probeFMax = gnpyToggles_.gridMaxFreqHz;
    EV << "GnpyModule: ONS grid minEdgeFreq=" << gnpyToggles_.onsGridMinFreqHz / 1e12
       << " THz, maxEdgeFreq=" << gnpyToggles_.gridMaxFreqHz / 1e12
       << " THz, slotWidth=" << gnpyToggles_.gridSlotWidthHz / 1e9 << " GHz\n";

    EV << "GnpyModule: GNPy integration initialized"
       << " (affectsRouting=" << (gnpyAffectsRouting_ ? "true" : "false")
       << ", policy=" << gnpyToggles_.degradationPolicy
       << ", powerMode=" << (gnpyToggles_.powerMode ? "on" : "off")
       << ", gaOpt=" << (gnpyGaOptimizer_ ? "on" : "off")
       << ", nfOptAgc=" << (gnpyToggles_.nfOptimizedAgc ? "on" : "off")
       << ", NLI=" << (gnpyToggles_.nliEnabled ? "on" : "off")
       << ", ASE=" << (gnpyToggles_.aseEnabled ? "on" : "off")
       << ", PMD=" << (gnpyToggles_.pmdEnabled ? "on" : "off")
       << ", CD=" << (gnpyToggles_.cdEnabled ? "on" : "off")
       << ", nliMethod=" << gnpyToggles_.nliMethod
       << ", raman=" << (gnpyToggles_.ramanEnabled ? "on" : "off")
       << ")" << endl;
    EV << "GnpyModule: qotUpdateOnAllocation = " << gnpyToggles_.qotUpdateOnAllocation << endl;

    // Output directory
    qotOutputDir_ = par("gnpyOutputDir").stdstringValue();
    if (!qotOutputDir_.empty()) {
        std::filesystem::create_directories(qotOutputDir_);
        if (qotOutputDir_.back() != '/')
            qotOutputDir_ += '/';
    }

    qotSummary_ = "0 active";
    WATCH(qotSummary_);
}

void GnpyModule::handleMessage(cMessage *msg)
{
    if (msg == reevaluateMsg_) {
        std::string trigger;
        trigger.swap(pendingTrigger_);
        reevaluateAfterPhysicalChange(trigger);
        return;
    }
    // Service module — no gates, no other messages expected
    delete msg;
}

void GnpyModule::finish()
{
    // Record GNPy QoT results as OMNeT++ scalars
    recordScalar("gnpy.totalDemands", (double)qotResults_.size());

    for (const auto &[demandId, result] : qotResults_) {
        std::string prefix = "gnpy.demand_" + std::to_string(demandId);
        recordScalar((prefix + ".feasible").c_str(), result.feasible ? 1.0 : 0.0);
        recordScalar((prefix + ".finalGsnr_dB").c_str(), result.finalGsnrDb);
        recordScalar((prefix + ".finalOsnr_dB").c_str(), result.finalOsnrDb);
        recordScalar((prefix + ".osnr01nm_dB").c_str(), result.modeQoT.osnr01nmDb);
        recordScalar((prefix + ".requiredOsnr_dB").c_str(), result.modeQoT.requiredOsnrDb);
        recordScalar((prefix + ".margin_dB").c_str(), result.modeQoT.marginDb);

        for (size_t i = 0; i < result.perElement.size(); i++) {
            const auto &m = result.perElement[i];
            std::string ep = prefix + ".elem_" + std::to_string(i) + "_" + m.type;
            recordScalar((ep + ".signal_dBm").c_str(), m.signal_dbm);
            recordScalar((ep + ".gsnr_dB").c_str(), m.gsnr_db);
            recordScalar((ep + ".osnr_dB").c_str(), m.osnr_db);
            recordScalar((ep + ".cd_ps_nm").c_str(), m.cd_ps_nm);
            recordScalar((ep + ".pmd_ps").c_str(), m.pmd_ps);
            recordScalar((ep + ".ase_dBm").c_str(), m.ase_dbm);
            recordScalar((ep + ".nli_dBm").c_str(), m.nli_dbm);
        }
    }

    recordScalar("gnpy.networkQoT.activeLightpaths",
                 (double)networkQoTState_.activeLightpaths.size());
    for (const auto &[demandId, lp] : networkQoTState_.activeLightpaths) {
        std::string prefix = "gnpy.networkQoT.demand_" + std::to_string(demandId);
        recordScalar((prefix + ".feasible").c_str(), lp.feasible ? 1.0 : 0.0);
        recordScalar((prefix + ".finalGsnr_dB").c_str(), lp.finalGsnrDb);
        recordScalar((prefix + ".finalOsnr_dB").c_str(), lp.finalOsnrDb);
    }

    // Write CSV/JSON exports
    writeQoTHistoryCsv();
    writeQoTNodeStateCsv();
    writeQoTVisualizationJson();

    networkQoTState_.clear();
    GnpyBridge::getInstance().finalize();
}

void GnpyModule::refreshDisplay() const
{
    if (networkQoTState_.activeLightpaths.empty())
        return;
    getDisplayString().setTagArg("t", 0, qotSummary_.c_str());
}

// =====================================================================
// Interface 1: QoTEvaluator (provisioning-time)
// =====================================================================

QoTLightpathDesc GnpyModule::buildQoTFromCandidatePath(
    const CandidatePath &path,
    const std::string &demandId,
    int startSlot,
    int slotsUsed,
    const std::string &modulationName,
    double rateGbps,
    const std::string &operationalMode)
{
    Enter_Method("buildQoTFromCandidatePath");

    // Source-line-port signal characteristics (launch power, baud rate, roll-off,
    // tx OSNR). Read from the chosen transceiver's tx submodule on the source
    // transponder.
    QoTLightpathDesc lp;
    lp.id = demandId;
    lp.src = path.nodes.front();
    lp.dst = path.nodes.back();
    // Channel spacing is the width the RSA reserved: slotsUsed × grid slot width.
    lp.spacing = slotsUsed * getSlotBandwidthGHz() * 1e9;
    if (!path.links.empty()) {
        int srcPort = std::stoi(extractIndex(path.links.front()->srcGate));
        cModule *transponder = findModuleByPath(path.nodes.front().c_str());
        cModule *transceiver = transponder ? transponder->getSubmodule("transceiver", srcPort) : nullptr;
        cModule *tx = transceiver ? transceiver->getSubmodule("tx") : nullptr;
        if (tx) {
            lp.txPower = tx->par("txPower").doubleValueInUnit("dBm");
            lp.baudRate = tx->par("baudrate").doubleValueInUnit("bps");
            lp.rollOff = tx->par("rollOff").doubleValue();
            lp.txOsnr = tx->par("txOsnr").doubleValueInUnit("dB");
        }
        // The transponder is only configured later (dispatchPath), from the operational
        // mode the RSA chose: take baud rate and TX OSNR from that mode
        if (const OperationalMode *mode = findOperationalMode(operationalMode)) {
            lp.operationalMode = mode->name;
            lp.baudRate = mode->baudRate;
            lp.txOsnr = mode->txOsnr;
        }
    }

    double slotWidthHz = getSlotBandwidthGHz() * 1e9;
    double channelCenter = gnpyToggles_.onsGridMinFreqHz + (startSlot + slotsUsed / 2.0) * slotWidthHz;
    // Band edges bound the reserved block, so GNPy's automatic_nch(fMin, fMax,
    // spacing) yields exactly one channel, centred on channelCenter.
    lp.fMin = channelCenter - lp.spacing / 2.0;
    lp.fMax = channelCenter + lp.spacing / 2.0;

    for (size_t i = 0; i < path.nodes.size(); ++i) {
        const std::string &nodeName = path.nodes[i];
        cModule *mod = findModuleByPath(nodeName.c_str());
        if (!mod)
            continue;

        OpticalRole role = opticalRole(mod);

        if (role == OpticalRole::Transponder) {
            QoTElementDesc elem;
            elem.type = "Transceiver";
            // One GNPy Transceiver element per LINE PORT, not per transponder.
            // Each Transceiver element also carries the launch power of the
            // specific line port used on this lightpath (source or destination).
            int linePort = 0;
            if (i == 0 && !path.links.empty()) {
                linePort = std::stoi(extractIndex(path.links.front()->srcGate));
                elem.txPower = lp.txPower;
            } else if (i == path.nodes.size() - 1 && !path.links.empty()) {
                linePort = std::stoi(extractIndex(path.links.back()->dstGate));
                elem.txPower = getTransceiverTxPowerDbm(nodeName, linePort, this);
            }
            elem.uid = makeTransceiverUid(nodeName, linePort);
            lp.elements.push_back(elem);
        } else if (isSwitchingNode(role)) {
            // GNPy has no OXC element: an OXC is a Roadm that only ever expresses,
            // since transponders attach to ROADM add/drop ports only
            QoTElementDesc elem;
            elem.type = "Roadm";
            elem.uid = "roadm " + nodeName;
            elem.typeVariety = mod->par("typeVariety").stdstringValue();
            double targetPchOut = mod->par("targetPchOut").doubleValueInUnit("dBm");
            if (!std::isnan(targetPchOut))
                elem.targetPchOut = targetPchOut;
            double dropPchOut = mod->par("dropPchOut").doubleValueInUnit("dBm");
            if (!std::isnan(dropPchOut))
                elem.dropPchOut = dropPchOut;
            lp.elements.push_back(elem);
        } else {
            throw cRuntimeError(this, "Path node %s has no switching or transponder @opticalRole", nodeName.c_str());
        }

        if (i < path.links.size()) {
            const Link *link = path.links[i];
            cModule *dstMod = findModuleByPath(path.nodes[i + 1].c_str());

            if (link->intermediates.empty()) {
                if (link->length > 0.01) {
                    QoTElementDesc fiber;
                    fiber.type = "Fiber";
                    fiber.uid = makeFiberUid(mod, link->srcGate, dstMod, link->dstGate);
                    fiber.length = link->length;
                    fiber.attenuation = link->lastSegmentAttenuation;
                    applyFiberOverride(fiber);
                    lp.elements.push_back(fiber);
                }
            } else {
                for (size_t j = 0; j < link->intermediates.size(); ++j) {
                    const auto &ie = link->intermediates[j];

                    if (ie.fiberLengthBefore > 0.01) {
                        QoTElementDesc fiber;
                        fiber.type = "Fiber";
                        fiber.uid = j > 0 ? makeFiberUid(findModuleByPath(link->intermediates[j - 1].moduleName.c_str()), "",
                                                        findModuleByPath(ie.moduleName.c_str()), "")
                                         : makeFiberUid(mod, link->srcGate, findModuleByPath(ie.moduleName.c_str()), "");
                        fiber.length = ie.fiberLengthBefore;
                        fiber.attenuation = ie.fiberAttenuationBefore;
                        applyFiberOverride(fiber);
                        lp.elements.push_back(fiber);
                    }

                    QoTElementDesc edfa;
                    edfa.type = "Edfa";
                    edfa.uid = "edfa " + ie.moduleName;

                    cModule *edfaMod = findModuleByPath(ie.moduleName.c_str());
                    if (edfaMod) {
                        edfa.typeVariety = edfaMod->par("typeVariety").stdstringValue();
                        edfa.gainTarget = edfaMod->par("gainTarget").doubleValue();
                        edfa.tiltTarget = edfaMod->par("tiltTarget").doubleValue();
                        edfa.noiseFigure = edfaMod->par("noiseFigure").doubleValue();
                    }
                    applyEdfaOverride(edfa);
                    lp.elements.push_back(edfa);
                }

                if (link->lastSegmentLength > 0.01) {
                    QoTElementDesc fiber;
                    fiber.type = "Fiber";
                    fiber.uid = makeFiberUid(findModuleByPath(link->intermediates.back().moduleName.c_str()), "", dstMod, link->dstGate);
                    fiber.length = link->lastSegmentLength;
                    fiber.attenuation = link->lastSegmentAttenuation;
                    applyFiberOverride(fiber);
                    lp.elements.push_back(fiber);
                }
            }
        }
    }

    QoTEngine::assignRoadmPathTypes(lp.elements);
    return lp;
}

ActiveLightpath GnpyModule::buildActiveLightpath(int demandId, const CandidatePath &path,
                                                 int startSlot, int slotsUsed,
                                                 const std::string &modulationName,
                                                 double rateGbps,
                                                 const std::string &operationalMode)
{
    Enter_Method("buildActiveLightpath");

    QoTLightpathDesc lpDesc = buildQoTFromCandidatePath(path, "demand_" + std::to_string(demandId),
                                                        startSlot, slotsUsed, modulationName, rateGbps, operationalMode);

    ActiveLightpath alp;
    alp.demandId = demandId;
    alp.src = lpDesc.src;
    alp.dst = lpDesc.dst;
    alp.elements = lpDesc.elements;
    alp.txPowerDbm = lpDesc.txPower;
    alp.baudRate = lpDesc.baudRate;
    alp.rollOff = lpDesc.rollOff;
    alp.txOsnr = lpDesc.txOsnr;
    alp.operationalMode = lpDesc.operationalMode;

    alp.modulationName = modulationName;
    EV_INFO << "QoT: demand " << demandId << " operational mode=" << alp.operationalMode << "\n";

    for (int s = startSlot; s < startSlot + slotsUsed; s++) {
        alp.assignedSlots.push_back(s);
    }

    return alp;
}

void GnpyModule::registerLightpath(int demandId, ActiveLightpath &alp)
{
    Enter_Method("registerLightpath");
    updateUidMapping(alp);
    if (crossesDownElement(alp)) {
        // The controller does not know about the failure yet: the lightpath is
        // provisioned but carries no light, so it is kept out of the propagation.
        EV_WARN << "GnpyModule: lightpath " << demandId
                << " crosses a down element, registered as interrupted" << endl;
        interruptedLightpaths_[demandId] = alp;
        return;
    }
    qotEngine_->registerLightpath(networkQoTState_, demandId, alp);
}

void GnpyModule::removeLightpath(int demandId)
{
    Enter_Method("removeLightpath");
    if (interruptedLightpaths_.erase(demandId) > 0)
        return;
    qotEngine_->removeLightpath(networkQoTState_, demandId);
}

// =====================================================================
// Physical-layer changes (dynamic topology)
// =====================================================================

void GnpyModule::applyEdfaOverride(QoTElementDesc &elem) const
{
    auto it = edfaGainOverrides_.find(elem.uid);
    if (elem.type != "Edfa" || it == edfaGainOverrides_.end())
        return;
    elem.gainTarget = it->second;
    elem.gainFixed = true;
    elem.effectiveGain = 0;   // recomputed from gainTarget
}

void GnpyModule::updateEdfaGain(const std::string &edfaUid, double gainDb)
{
    Enter_Method("updateEdfaGain");

    edfaGainOverrides_[edfaUid] = gainDb;
    int patched = 0;
    auto patch = [&](ActiveLightpath &lp) {
        for (auto &elem : lp.elements)
            if (elem.type == "Edfa" && elem.uid == edfaUid) {
                applyEdfaOverride(elem);
                patched++;
            }
    };
    for (auto &[id, lp] : networkQoTState_.activeLightpaths)
        patch(lp);
    for (auto &[id, lp] : interruptedLightpaths_)
        patch(lp);

    EV_INFO << "GnpyModule: EDFA '" << edfaUid << "' gain set to " << gainDb << " dB (" << patched
            << " lightpath element(s) patched)" << endl;

    // coalesced: one evaluation for all the changes at this simulation time
    pendingTrigger_ += (pendingTrigger_.empty() ? "edfaGain:" : ";") + edfaUid;
    if (!reevaluateMsg_)
        reevaluateMsg_ = new cMessage("reevaluateQoT");
    if (!reevaluateMsg_->isScheduled())
        scheduleAt(simTime(), reevaluateMsg_);
}

void GnpyModule::applyFiberOverride(QoTElementDesc &elem) const
{
    if (elem.type != "Fiber")
        return;
    auto it = fiberAttenuationOverrides_.find(elem.uid);
    if (it != fiberAttenuationOverrides_.end())
        elem.attenuation = it->second;
}

bool GnpyModule::crossesDownElement(const ActiveLightpath &alp) const
{
    if (downElements_.empty())
        return false;
    for (const auto &elem : alp.elements)
        if (downElements_.count(elem.uid))
            return true;
    return false;
}

void GnpyModule::refreshInterruptedLightpaths()
{
    auto &active = networkQoTState_.activeLightpaths;

    // Active → interrupted
    for (auto it = active.begin(); it != active.end();) {
        if (crossesDownElement(it->second)) {
            EV_WARN << "GnpyModule: lightpath " << it->first << " interrupted" << endl;
            ActiveLightpath &lp = it->second;
            lp.previouslyFeasible = lp.feasible;
            lp.feasible = false;
            lp.perElementMetrics.clear(); // no light: data plane gets no QoT
            interruptedLightpaths_[it->first] = lp;
            it = active.erase(it);
        }
        else
            ++it;
    }

    // Interrupted → active
    for (auto it = interruptedLightpaths_.begin(); it != interruptedLightpaths_.end();) {
        if (!crossesDownElement(it->second)) {
            EV_INFO << "GnpyModule: lightpath " << it->first << " restored" << endl;
            active[it->first] = it->second;
            it = interruptedLightpaths_.erase(it);
        }
        else
            ++it;
    }

    networkQoTState_.rebuildSpanChannelMap();
}

void GnpyModule::reevaluateAfterPhysicalChange(const std::string &trigger)
{
    if (!qotEngine_)
        return; // not initialized yet (e.g. element down at network setup)

    networkQoTState_.rebuildSpanChannelMap();
    if (networkQoTState_.activeLightpaths.empty())
        networkQoTState_.elementStates.clear(); // QoT_update() is a no-op without lightpaths

    EvaluateLightpathResult evalResult = isGaOptimizerEnabled() ? evaluateWithGaOptimizer() : evaluateNetwork();
    takeSnapshot(simTime(), -1, trigger,
                 evalResult.amplifiersOptimized, evalResult.edfaChanges,
                 evalResult.saturationEvents, evalResult.agcIterations, evalResult.agcMaxGainChangeDb);
    recordQoTVectors();
    interruptedLightpathsVector_.record((double)interruptedLightpaths_.size());

    const auto &qot = evalResult.networkResult;
    EV_INFO << "GnpyModule: re-evaluated after '" << trigger << "': "
            << qot.feasibleCount << " feasible, " << qot.infeasibleCount << " infeasible, "
            << interruptedLightpaths_.size() << " interrupted";
    if (!qot.degradedIds.empty())
        EV_INFO << ", " << qot.degradedIds.size() << " degraded";
    if (!qot.improvedIds.empty())
        EV_INFO << ", " << qot.improvedIds.size() << " improved";
    EV_INFO << endl;
    // Note: no degradation policy is applied here. Reacting to the change is
    // the controller's job, once it is informed by the local nodes.
}

void GnpyModule::updateFiberAttenuation(const std::string &fiberUid, double attenuationDbPerKm, double nominalDbPerKm)
{
    Enter_Method("updateFiberAttenuation");

    fiberAttenuationOverrides_[fiberUid] = attenuationDbPerKm;

    int patched = 0;
    auto patch = [&](ActiveLightpath &lp) {
        for (auto &elem : lp.elements) {
            if (elem.type == "Fiber" && elem.uid == fiberUid) {
                elem.attenuation = attenuationDbPerKm;
                patched++;
            }
        }
    };
    for (auto &[id, lp] : networkQoTState_.activeLightpaths)
        patch(lp);
    for (auto &[id, lp] : interruptedLightpaths_)
        patch(lp);

    EV_INFO << "GnpyModule: fiber '" << fiberUid << "' attenuation set to "
            << attenuationDbPerKm << " dB/km (" << patched << " lightpath element(s) patched)" << endl;

    // coalesced: one evaluation for all the changes at this simulation time
    pendingTrigger_ += (pendingTrigger_.empty() ? "fiberAttenuation:" : ";") + fiberUid;
    if (!reevaluateMsg_)
        reevaluateMsg_ = new cMessage("reevaluateQoT");
    if (!reevaluateMsg_->isScheduled())
        scheduleAt(simTime(), reevaluateMsg_);
}

void GnpyModule::updateTransceiverTxPower(const std::string &transceiverUid, double txPowerDbm)
{
    Enter_Method("updateTransceiverTxPower");

    int patched = 0;
    auto patch = [&](ActiveLightpath &lp) {
        for (size_t i = 0; i < lp.elements.size(); i++) {
            auto &elem = lp.elements[i];
            if (elem.type != "Transceiver" || elem.uid != transceiverUid)
                continue;
            elem.txPower = txPowerDbm;
            // the first transceiver launches the lightpath
            if (i == 0) {
                lp.txPowerDbm = txPowerDbm;
                patched++;
            }
        }
    };
    for (auto &[id, lp] : networkQoTState_.activeLightpaths)
        patch(lp);
    for (auto &[id, lp] : interruptedLightpaths_)
        patch(lp);

    EV_INFO << "GnpyModule: transceiver '" << transceiverUid << "' launch power set to " << txPowerDbm << " dBm ("
            << patched << " lightpath(s) launched by it)" << endl;
    if (patched == 0)
        return;

    // coalesced: one evaluation for all the changes at this simulation time
    pendingTrigger_ += (pendingTrigger_.empty() ? "txPower:" : ";") + transceiverUid;
    if (!reevaluateMsg_)
        reevaluateMsg_ = new cMessage("reevaluateQoT");
    if (!reevaluateMsg_->isScheduled())
        scheduleAt(simTime(), reevaluateMsg_);
}

void GnpyModule::setElementState(const std::string &elementUid, bool up)
{
    Enter_Method("setElementState");

    bool changed = up ? downElements_.erase(elementUid) > 0
                      : downElements_.insert(elementUid).second;
    if (!changed)
        return;

    EV_INFO << "GnpyModule: element '" << elementUid << "' is now " << (up ? "UP" : "DOWN") << endl;

    refreshInterruptedLightpaths();
    reevaluateAfterPhysicalChange(std::string(up ? "elementUp:" : "elementDown:") + elementUid);
}

EvaluateLightpathResult GnpyModule::evaluateNetwork()
{
    Enter_Method("evaluateNetwork");
    EvaluateLightpathResult result = qotEngine_->evaluateLightpathQoT(networkQoTState_, gnpyToggles_);
    if (evaluationListener_)
        evaluationListener_();
    return result;
}

EvaluateLightpathResult GnpyModule::evaluateWithGaOptimizer()
{
    Enter_Method("evaluateWithGaOptimizer");

    QoTOptimizer::OptimizerConfig optCfg;
    optCfg.populationSize = par("gnpyGaPopulationSize").intValue();
    optCfg.generations = par("gnpyGaGenerations").intValue();
    optCfg.mutationRate = par("gnpyGaMutationRate").doubleValue();
    optCfg.lambdaOpEx = par("gnpyGaLambdaOpEx").doubleValue();

    QoTOptimizer optimizer;
    optimizer.optimize(networkQoTState_, *qotEngine_, gnpyToggles_, optCfg);

    // Build EvaluateLightpathResult from final network state
    EvaluateLightpathResult result;
    result.networkResult.success = true;
    result.networkResult.totalLightpaths = networkQoTState_.activeLightpaths.size();
    for (const auto &[demId, lp] : networkQoTState_.activeLightpaths) {
        if (lp.feasible)
            result.networkResult.feasibleCount++;
        else
            result.networkResult.infeasibleCount++;
        if (lp.previouslyFeasible && !lp.feasible)
            result.networkResult.degradedIds.push_back(demId);
        else if (!lp.previouslyFeasible && lp.feasible)
            result.networkResult.improvedIds.push_back(demId);
    }
    result.amplifiersOptimized = true;
    result.agcIterations = optCfg.generations;
    result.agcMaxGainChangeDb = optimizer.getLastMaxGainChange();

    return result;
}

PathQoTResult GnpyModule::evaluateSinglePath(int demandId, const CandidatePath &path,
                                             int startSlot, int slotsUsed,
                                             const std::string &modulationName,
                                             double rateGbps,
                                             const std::string &operationalMode)
{
    Enter_Method("evaluateSinglePath");

    QoTLightpathDesc lp = buildQoTFromCandidatePath(path, "demand_" + std::to_string(demandId),
                                                    startSlot, slotsUsed, modulationName, rateGbps, operationalMode);

    EV << "\n=== [GNPy QoT Evaluation] Demand " << demandId << " ===\n";
    EV << "Path: ";
    for (size_t i = 0; i < path.nodes.size(); ++i) {
        EV << path.nodes[i];
        if (i < path.nodes.size() - 1)
            EV << " → ";
    }
    EV << " (" << path.totalLengthKm << " km, " << path.hops << " hops)\n";
    EV << "Assigned spectrum: slots " << startSlot << ".." << (startSlot + slotsUsed - 1)
       << " (" << slotsUsed << " slots), channel=" << ((lp.fMin + lp.fMax) / 2.0) / 1e12
       << " THz (fMin=" << lp.fMin / 1e12 << " THz, fMax=" << lp.fMax / 1e12 << " THz)\n";
    EV << "GNPy element chain: ";
    for (const auto &e : lp.elements) {
        EV << e.type << "(" << e.uid << ") ";
    }
    EV << "\n";

    PathQoTResult result = qotEngine_->evaluatePath(lp);
    qotResults_[demandId] = result;

    EV << "Result: " << (result.feasible ? "FEASIBLE" : "INFEASIBLE")
       << " (GSNR=" << result.finalGsnrDb << " dB, " << lp.operationalMode << " margin=" << result.modeQoT.marginDb
       << " dB)\n";

    EV << "Per-element evolution:\n";
    for (const auto &m : result.perElement) {
        EV << "  " << m.type << " '" << m.uid << "': "
           << "signal=" << m.signal_dbm << " dBm, "
           << "GSNR=" << m.gsnr_db << " dB, "
           << "CD=" << m.cd_ps_nm << " ps/nm, "
           << "PMD=" << m.pmd_ps << " ps\n";
    }
    EV << "=========================================\n";

    return result;
}

void GnpyModule::evaluateXmlLightpaths(cXMLElement *timeConfig)
{
    Enter_Method("evaluateXmlLightpaths");

    auto lightpaths = QoTEngine::parseLightpaths(timeConfig);
    for (const auto &lp : lightpaths) {
        PathQoTResult result = qotEngine_->evaluatePath(lp);
        EV << "QoT evaluation for lightpath '" << lp.id << "': "
           << (result.feasible ? "FEASIBLE" : "INFEASIBLE")
           << " (GSNR=" << result.finalGsnrDb << " dB)" << endl;
    }
}

GnpyModule::DegradationResult GnpyModule::applyDegradationPolicy(int triggeringDemandId, const QoTUpdateResult &qotResult)
{
    Enter_Method("applyDegradationPolicy");

    DegradationResult result;

    if (!qotResult.hasDegradation())
        return result;

    const std::string &policy = gnpyToggles_.degradationPolicy;

    if (policy == "log-only") {
        for (int id : qotResult.degradedIds) {
            EV_WARN << "[GNPy DEGRADATION] Lightpath " << decodeDemandId(id)
                    << " (encoded " << id << ") degraded below threshold"
                    << " (was feasible, now infeasible)" << std::endl;
        }
    } else if (policy == "block-new") {
        EV_WARN << "[GNPy DEGRADATION] Blocking new demand " << decodeDemandId(triggeringDemandId)
                << " (encoded " << triggeringDemandId << ") because it degrades "
                << qotResult.degradedIds.size()
                << " existing lightpath(s)" << std::endl;
        result.rejectTriggering = true;
    } else if (policy == "tear-down-weakest") {
        // Candidates: the established lightpaths the new one pushed below their threshold
        int worstId = -1;
        double worstMargin = 1e9;
        int decodedTriggering = decodeDemandId(triggeringDemandId);

        for (int id : qotResult.degradedIds) {
            auto it = networkQoTState_.activeLightpaths.find(id);
            if (it == networkQoTState_.activeLightpaths.end() || decodeDemandId(id) == decodedTriggering)
                continue;
            double margin = it->second.modeQoT.marginDb;
            if (margin < worstMargin) {
                worstMargin = margin;
                worstId = id;
            }
        }

        if (worstId >= 0) {
            EV_WARN << "[GNPy DEGRADATION] Tearing down weakest lightpath " << worstId
                    << " (OSNR margin=" << worstMargin << " dB)" << std::endl;
            // the demand goes as a whole: both of its directions
            int worstDemand = decodeDemandId(worstId);
            for (int direction : {0, 1})
                if (networkQoTState_.activeLightpaths.count(encodeDemandId(worstDemand, direction)))
                    qotEngine_->removeLightpath(networkQoTState_, encodeDemandId(worstDemand, direction));
            result.teardownIds.push_back(worstDemand);
            // Re-evaluate after teardown
            qotEngine_->evaluateLightpathQoT(networkQoTState_, gnpyToggles_);
        }
    }

    return result;
}

void GnpyModule::recordQoTVectors()
{
    Enter_Method("recordQoTVectors");

    // Per-demand vectors
    for (const auto &[id, lp] : networkQoTState_.activeLightpaths) {
        if (gsnrVectors_.find(id) == gsnrVectors_.end()) {
            std::string name = "demand_" + std::to_string(id);
            gsnrVectors_[id] = new cOutVector((name + "_gsnr_dB").c_str());
            osnrVectors_[id] = new cOutVector((name + "_osnr_dB").c_str());
            marginVectors_[id] = new cOutVector((name + "_margin_dB").c_str());
        }
        gsnrVectors_[id]->record(lp.finalGsnrDb);
        osnrVectors_[id]->record(lp.finalOsnrDb);
        marginVectors_[id]->record(lp.modeQoT.marginDb);
    }

    // Per-element vectors: worst-channel GSNR margin at each element
    for (const auto &[elemUid, slotMap] : networkQoTState_.elementStates) {
        if (slotMap.empty())
            continue;

        double worstMargin = 1e9;
        for (const auto &[slot, cs] : slotMap) {
            if (cs.demandId < 0)
                continue;
            auto lpIt = networkQoTState_.activeLightpaths.find(cs.demandId);
            if (lpIt == networkQoTState_.activeLightpaths.end())
                continue;
            // the element's GSNR in 0.1 nm against the lightpath's required OSNR at its receiver
            const ActiveLightpath &lp = lpIt->second;
            double margin = cs.gsnrDb() + 10.0 * std::log10(lp.baudRate / 12.5e9) - lp.modeQoT.requiredOsnrDb;
            if (margin < worstMargin)
                worstMargin = margin;
        }
        if (worstMargin > 1e8)
            continue;

        if (nodeMarginVectors_.find(elemUid) == nodeMarginVectors_.end()) {
            std::string name = "elem_" + elemUid + "_worstMargin_dB";
            for (char &c : name) {
                if (c == ' ')
                    c = '_';
            }
            nodeMarginVectors_[elemUid] = new cOutVector(name.c_str());
        }
        nodeMarginVectors_[elemUid]->record(worstMargin);
    }

    updateQoTSummary();
}

void GnpyModule::takeSnapshot(simtime_t time, int demandId, const std::string &trigger,
                              bool amplifiersOptimized,
                              const std::vector<EdfaOptimizationInfo> &edfaChanges,
                              const std::vector<EdfaSaturationEvent> &saturationEvents,
                              int agcIterations, double agcMaxGainChangeDb)
{
    Enter_Method("takeSnapshot");
    networkQoTState_.takeSnapshot(time, demandId, trigger,
                                  amplifiersOptimized, edfaChanges, saturationEvents,
                                  agcIterations, agcMaxGainChangeDb);
}

// ── Queries ──

bool GnpyModule::hasLightpath(int demandId) const
{
    return networkQoTState_.hasLightpath(demandId) || interruptedLightpaths_.count(demandId) > 0;
}

bool GnpyModule::isFeasible(int demandId) const
{
    auto it = networkQoTState_.activeLightpaths.find(demandId);
    if (it != networkQoTState_.activeLightpaths.end())
        return it->second.feasible;
    if (interruptedLightpaths_.count(demandId))
        return false;
    // Fall back to legacy single-path result
    auto qIt = qotResults_.find(demandId);
    if (qIt != qotResults_.end())
        return qIt->second.feasible;
    return false;
}

const ActiveLightpath &GnpyModule::getLightpath(int demandId) const
{
    auto it = interruptedLightpaths_.find(demandId);
    if (it != interruptedLightpaths_.end())
        return it->second;
    return networkQoTState_.activeLightpaths.at(demandId);
}

// =====================================================================
// Interface 2: Dataplane modules (packet-time queries)
// =====================================================================

const ElementQoTMetrics *GnpyModule::findElementMetrics(int demandId, const std::string &elementUid) const
{
    auto lpIt = networkQoTState_.activeLightpaths.find(demandId);
    if (lpIt == networkQoTState_.activeLightpaths.end())
        return nullptr;

    for (const auto &m : lpIt->second.perElementMetrics) {
        if (m.uid == elementUid)
            return &m;
    }
    return nullptr;
}

GnpyModule::EdfaQoTResult GnpyModule::queryEdfaResult(int demandId, const std::string &elementUid) const
{
    EdfaQoTResult result;
    const auto *m = findElementMetrics(demandId, elementUid);
    if (m) {
        result.power_dBm = m->signal_dbm;
        result.gsnr_dB = m->gsnr_db;
        result.valid = true;
    } else {
        EV << "No QoT metrics found for demand " << demandId << " element '" << elementUid << endl;
    }
    return result;
}

GnpyModule::RoadmQoTResult GnpyModule::queryRoadmResult(int demandId, const std::string &elementUid) const
{
    RoadmQoTResult result;
    const auto *m = findElementMetrics(demandId, elementUid);
    if (m) {
        result.power_dBm = m->signal_dbm;
        result.gsnr_dB = m->gsnr_db;
        result.valid = true;
    } else {
        EV << "No QoT metrics found for demand " << demandId << " element '" << elementUid << endl;
    }
    return result;
}

GnpyModule::TxQoTResult GnpyModule::queryTxResult(int demandId, const std::string &elementUid) const
{
    TxQoTResult result;
    const auto *m = findElementMetrics(demandId, elementUid);
    if (m) {
        result.power_dBm = m->signal_dbm;
        result.gsnr_dB = m->gsnr_db;
        result.osnr_dB = m->osnr_db;
        result.ase_dBm = m->ase_dbm;
        result.nli_dBm = m->nli_dbm;
        result.cd_ps_nm = m->cd_ps_nm;
        result.pmd_ps = m->pmd_ps;
        result.valid = true;
        const ActiveLightpath &lp = networkQoTState_.activeLightpaths.at(demandId);
        if (&lp.perElementMetrics.back() == m) {
            result.modeQotValid = true;
            result.modeQoT = lp.modeQoT;
        }
    } else {
        EV << "No QoT metrics found for demand " << demandId << " element '" << elementUid << endl;
    }
    return result;
}

GnpyModule::FiberQoTResult GnpyModule::queryFiberResult(int demandId, const std::string &elementUid) const
{
    FiberQoTResult result;
    const auto *m = findElementMetrics(demandId, elementUid);
    if (m) {
        result.power_dBm = m->signal_dbm;
        result.gsnr_dB = m->gsnr_db;
        result.valid = true;
    } else {
        EV << "No QoT metrics found for demand " << demandId << " element '" << elementUid << endl;
    }
    return result;
}

// =====================================================================
// Internal helpers
// =====================================================================

void GnpyModule::updateUidMapping(const ActiveLightpath &alp)
{
    for (const auto &elem : alp.elements) {
        std::string prefix;
        if (elem.type == "Transceiver")
            prefix = "trx ";
        else if (elem.type == "Roadm")
            prefix = "roadm ";
        else if (elem.type == "Edfa")
            prefix = "edfa ";
        else
            continue;

        if (elem.uid.size() > prefix.size()) {
            std::string modPath = elem.uid.substr(prefix.size());
            // Transceiver uids are per line port ("trx tx_core:1"); the module
            // path is the transponder, so drop the port suffix.
            if (elem.type == "Transceiver")
                modPath = transceiverKeyToModulePath(modPath);
            uidToModulePath_[elem.uid] = modPath;
        }
    }
}

void GnpyModule::updateQoTSummary()
{
    int active = (int)networkQoTState_.activeLightpaths.size();
    int feasible = 0;
    double worstMargin = 1e9;

    for (const auto &[id, lp] : networkQoTState_.activeLightpaths) {
        if (lp.feasible)
            feasible++;
        double margin = lp.modeQoT.marginDb;
        if (margin < worstMargin)
            worstMargin = margin;
    }

    char buf[256];
    if (active > 0)
        snprintf(buf, sizeof(buf), "%d active, %d feasible, worst margin: %.1f dB",
                 active, feasible, worstMargin);
    else
        snprintf(buf, sizeof(buf), "0 active");
    qotSummary_ = buf;
}

// =====================================================================
// CSV/JSON Export
// =====================================================================

void GnpyModule::writeQoTHistoryCsv()
{
    if (networkQoTState_.history.empty())
        return;

    auto wattToDbm = [](double w) -> double {
        return (w > 0) ? 10.0 * std::log10(w) + 30.0 : -99.0;
    };

    std::string cfgName = getEnvir()->getConfigEx()->getActiveConfigName();

    // Element-level history
    {
        std::string filename = qotOutputDir_ + "qot_history_" + cfgName + ".csv";
        std::ofstream f(filename);
        if (!f.is_open()) {
            EV_WARN << "Cannot open " << filename << " for writing\n";
        } else {
            f << std::setprecision(12);
            f << "timestamp,trigger,triggering_demand,active_count,"
              << "element_uid,element_type,element_order,slot,demand_id,original_demand_id,lp_direction,"
              << "freq_hz,signal_dbm,ase_dbm,nli_dbm,gsnr_db,osnr_db,cd_ps_nm,pmd_ps,"
              << "gain_target_db,effective_gain_db,out_voa_db,delta_p_db,saturated\n";

            for (const auto &snap : networkQoTState_.history) {
                std::map<std::string, QoTSnapshot::EdfaGainSnapshot> edfaLookup;
                for (const auto &eg : snap.edfaGains)
                    edfaLookup[eg.uid] = eg;

                std::set<std::string> saturatedUids;
                for (const auto &evt : snap.saturationEvents)
                    saturatedUids.insert(evt.uid);

                for (const auto &[elemUid, slotMap] : snap.elementStates) {
                    std::string elemType = "Unknown";
                    auto typeIt = snap.elementTypes.find(elemUid);
                    if (typeIt != snap.elementTypes.end())
                        elemType = typeIt->second;

                    for (const auto &[key, cs] : slotMap) {
                        int order = -1;
                        auto orderIt = snap.elementOrder.find({cs.demandId, elemUid});
                        if (orderIt != snap.elementOrder.end())
                            order = orderIt->second;

                        f << snap.timestamp << ","
                          << snap.triggerType << ","
                          << decodeDemandId(snap.triggeringDemandId) << ","
                          << snap.activeLightpathCount << ","
                          << elemUid << ","
                          << elemType << ","
                          << order << ","
                          << cs.slotIndex << ","
                          << cs.demandId << ","
                          << decodeDemandId(cs.demandId) << ","
                          << (cs.demandId & 1) << ","
                          << cs.frequencyHz << ","
                          << wattToDbm(cs.signalW) << ","
                          << wattToDbm(cs.aseW) << ","
                          << wattToDbm(cs.nliW) << ","
                          << cs.gsnrDb() << ","
                          << cs.osnrDb() << ","
                          << cs.cdPsNm() << ","
                          << cs.pmdPs();

                        auto egIt = edfaLookup.find(elemUid);
                        if (egIt != edfaLookup.end()) {
                            f << "," << egIt->second.gainTargetDb
                              << "," << egIt->second.effectiveGainDb
                              << "," << egIt->second.outVoaDb
                              << "," << egIt->second.deltaPDb
                              << "," << (saturatedUids.count(elemUid) ? "true" : "false");
                        } else {
                            f << ",,,,,";
                        }
                        f << "\n";
                    }
                }
            }
            f.close();
            EV << "Wrote " << networkQoTState_.history.size()
               << " snapshots (" << networkQoTState_.history.back().elementStates.size()
               << " elements) to " << filename << "\n";
        }
    }

    // Lightpath summary history
    {
        std::string filename = qotOutputDir_ + "qot_lightpath_history_" + cfgName + ".csv";
        std::ofstream f(filename);
        if (!f.is_open()) {
            EV_WARN << "Cannot open " << filename << " for writing\n";
        } else {
            f << "timestamp,trigger,triggering_demand,demand_id,original_demand_id,lp_direction,src,dst,"
              << "gsnr_db,osnr_db,margin_db,feasible,active_count,"
              << "agc_iterations,agc_max_gain_change_db\n";

            for (const auto &snap : networkQoTState_.history) {
                for (const auto &ls : snap.lightpathSnapshots) {
                    f << snap.timestamp << ","
                      << snap.triggerType << ","
                      << decodeDemandId(snap.triggeringDemandId) << ","
                      << ls.demandId << ","
                      << decodeDemandId(ls.demandId) << ","
                      << (ls.demandId & 1) << ","
                      << ls.src << ","
                      << ls.dst << ","
                      << ls.finalGsnrDb << ","
                      << ls.finalOsnrDb << ","
                      << ls.marginDb << ","
                      << (ls.feasible ? "true" : "false") << ","
                      << snap.activeLightpathCount << ","
                      << snap.agcIterations << ","
                      << snap.agcMaxGainChangeDb << "\n";
                }
            }
            f.close();
            EV << "Wrote lightpath history to " << filename << "\n";
        }
    }
}

void GnpyModule::writeQoTNodeStateCsv()
{
    if (networkQoTState_.nodeStates.empty())
        return;

    std::string cfgName = getEnvir()->getConfigEx()->getActiveConfigName();
    std::string filename = qotOutputDir_ + "qot_node_state_" + cfgName + ".csv";
    std::ofstream f(filename);
    if (!f.is_open()) {
        EV_WARN << "Cannot open " << filename << " for writing\n";
        return;
    }

    f << "node_uid,node_type,degree,direction,slot,demand_id,original_demand_id,lp_direction,freq_hz,signal_dbm,ase_dbm,nli_dbm,gsnr_db,osnr_db,cd_ps_nm,pmd_ps\n";

    auto wattToDbm = [](double w) -> double {
        return (w > 0) ? 10.0 * std::log10(w) + 30.0 : -99.0;
    };

    for (const auto &[nodeUid, ns] : networkQoTState_.nodeStates) {
        for (const auto &[degree, slots] : ns.outputChannels) {
            for (const auto &[slot, cs] : slots) {
                f << nodeUid << ","
                  << ns.nodeType << ","
                  << degree << ","
                  << "output" << ","
                  << slot << ","
                  << cs.demandId << ","
                  << decodeDemandId(cs.demandId) << ","
                  << (cs.demandId & 1) << ","
                  << cs.frequencyHz << ","
                  << wattToDbm(cs.signalW) << ","
                  << wattToDbm(cs.aseW) << ","
                  << wattToDbm(cs.nliW) << ","
                  << cs.gsnrDb() << ","
                  << cs.osnrDb() << ","
                  << cs.cdPsNm() << ","
                  << cs.pmdPs() << "\n";
            }
        }
        for (const auto &[degree, slots] : ns.inputChannels) {
            for (const auto &[slot, cs] : slots) {
                f << nodeUid << ","
                  << ns.nodeType << ","
                  << degree << ","
                  << "input" << ","
                  << slot << ","
                  << cs.demandId << ","
                  << decodeDemandId(cs.demandId) << ","
                  << (cs.demandId & 1) << ","
                  << cs.frequencyHz << ","
                  << wattToDbm(cs.signalW) << ","
                  << wattToDbm(cs.aseW) << ","
                  << wattToDbm(cs.nliW) << ","
                  << cs.gsnrDb() << ","
                  << cs.osnrDb() << ","
                  << cs.cdPsNm() << ","
                  << cs.pmdPs() << "\n";
            }
        }
    }

    f.close();
    EV << "Wrote node state to " << filename << "\n";
}

void GnpyModule::writeQoTVisualizationJson()
{
    if (networkQoTState_.history.empty())
        return;

    std::string cfgName = getEnvir()->getConfigEx()->getActiveConfigName();
    std::string filename = qotOutputDir_ + "qot_visualization_" + cfgName + ".json";
    std::ofstream f(filename);
    if (!f.is_open()) {
        EV_WARN << "Cannot open " << filename << " for writing\n";
        return;
    }

    f << std::setprecision(12);

    auto jsonEsc = [](const std::string &s) -> std::string {
        std::string out;
        out.reserve(s.size() + 4);
        for (char c : s) {
            if (c == '"')
                out += "\\\"";
            else if (c == '\\')
                out += "\\\\";
            else if (c == '\n')
                out += "\\n";
            else
                out += c;
        }
        return out;
    };

    // Build element specs lookup
    std::map<std::string, QoTElementDesc> elemSpecs;
    for (const auto &[spanKey, span] : networkQoTState_.spans) {
        for (const auto &elem : span.internalElements)
            elemSpecs[elem.uid] = elem;
    }
    for (const auto &[id, lp] : networkQoTState_.activeLightpaths) {
        for (const auto &elem : lp.elements) {
            if (elemSpecs.find(elem.uid) == elemSpecs.end())
                elemSpecs[elem.uid] = elem;
        }
    }

    // Build topology
    struct TopoNode {
        std::string id;
        std::string type;
        double lengthKm;
    };
    struct TopoEdge {
        std::string src;
        std::string dst;
    };

    std::map<std::string, TopoNode> nodesMap;
    std::map<std::string, TopoEdge> edgesMap;

    // Source 1: snapshot element chains
    for (const auto &snap : networkQoTState_.history) {
        std::map<int, std::vector<std::pair<int, std::string>>> demandElements;
        for (const auto &[key, pos] : snap.elementOrder) {
            demandElements[key.first].push_back({pos, key.second});
        }

        for (auto &[demandId, elems] : demandElements) {
            std::sort(elems.begin(), elems.end());

            std::string prevUid;
            for (const auto &[pos, uid] : elems) {
                auto typeIt = snap.elementTypes.find(uid);
                if (typeIt == snap.elementTypes.end())
                    continue;
                const std::string &etype = typeIt->second;

                if (nodesMap.find(uid) == nodesMap.end()) {
                    double len = 0;
                    if (etype == "Fiber") {
                        for (const auto &[spanKey, span] : networkQoTState_.spans) {
                            for (const auto &ie : span.internalElements) {
                                if (ie.uid == uid && ie.type == "Fiber")
                                    len = ie.length;
                            }
                        }
                    }
                    nodesMap[uid] = {uid, etype, len};
                }

                if (!prevUid.empty()) {
                    std::string edgeKey = prevUid + "->" + uid;
                    if (edgesMap.find(edgeKey) == edgesMap.end())
                        edgesMap[edgeKey] = {prevUid, uid};
                }
                prevUid = uid;
            }
        }
    }

    // Source 2: full physical topology
    if (builder_) {
        const TopologyData &physTopo = builder_->getTopology();

        // Keyed by the uid without its prefix: "roadm_core" for ROADMs,
        // "tx_core:1" for a transponder line port (see makeTransceiverUid).
        std::map<std::string, std::string> nameToUid;
        for (const auto &[uid, node] : nodesMap) {
            for (const std::string &pfx : {"trx ", "roadm "}) {
                if (uid.size() > pfx.size() && uid.substr(0, pfx.size()) == pfx) {
                    nameToUid[uid.substr(pfx.size())] = uid;
                    break;
                }
            }
        }

        // `gate` is the link's gate on this node's side, used to recover the
        // line port of a transponder — a multi-line-port transponder appears as
        // one Transceiver node per port, each with its own edge to the ROADM.
        auto getOrCreateNodeUid = [&](const std::string &modName, const std::string &gate) -> std::string {
            cModule *mod = findModuleByPath(modName.c_str());
            bool isTransceiver = opticalRole(mod) == OpticalRole::Transponder;

            std::string key = isTransceiver
                ? transceiverUidKey(modName, std::stoi(extractIndex(gate)))
                : modName;

            auto it = nameToUid.find(key);
            if (it != nameToUid.end())
                return it->second;

            std::string nodeType = isTransceiver ? "Transceiver" : "Roadm";
            std::string uid = (isTransceiver ? "trx " : "roadm ") + key;
            nodesMap[uid] = {uid, nodeType, 0};
            nameToUid[key] = uid;
            return uid;
        };

        for (const auto &linkPtr : physTopo.allLinks) {
            const Link &link = *linkPtr;
            std::string srcUid = getOrCreateNodeUid(link.srcModule, link.srcGate);
            std::string dstUid = getOrCreateNodeUid(link.dstModule, link.dstGate);
            std::string prevUid = srcUid;
            cModule *srcMod = findModuleByPath(link.srcModule.c_str());
            cModule *dstMod = findModuleByPath(link.dstModule.c_str());

            if (link.intermediates.empty()) {
                if (link.length > 0.01) {
                    std::string fUid = makeFiberUid(srcMod, link.srcGate, dstMod, link.dstGate);
                    if (nodesMap.find(fUid) == nodesMap.end())
                        nodesMap[fUid] = {fUid, "Fiber", link.length};
                    if (elemSpecs.find(fUid) == elemSpecs.end()) {
                        QoTElementDesc fiber;
                        fiber.type = "Fiber";
                        fiber.uid = fUid;
                        fiber.length = link.length;
                        fiber.attenuation = link.lastSegmentAttenuation;
                        elemSpecs[fUid] = fiber;
                    }
                    std::string ek = prevUid + "->" + fUid;
                    if (edgesMap.find(ek) == edgesMap.end())
                        edgesMap[ek] = {prevUid, fUid};
                    prevUid = fUid;
                }
            } else {
                for (size_t j = 0; j < link.intermediates.size(); ++j) {
                    const auto &ie = link.intermediates[j];
                    if (ie.fiberLengthBefore > 0.01) {
                        cModule *ieMod = findModuleByPath(ie.moduleName.c_str());
                        std::string fUid = j > 0 ? makeFiberUid(findModuleByPath(link.intermediates[j - 1].moduleName.c_str()), "", ieMod, "")
                                                 : makeFiberUid(srcMod, link.srcGate, ieMod, "");
                        if (nodesMap.find(fUid) == nodesMap.end())
                            nodesMap[fUid] = {fUid, "Fiber", ie.fiberLengthBefore};
                        if (elemSpecs.find(fUid) == elemSpecs.end()) {
                            QoTElementDesc fiber;
                            fiber.type = "Fiber";
                            fiber.uid = fUid;
                            fiber.length = ie.fiberLengthBefore;
                            fiber.attenuation = ie.fiberAttenuationBefore;
                            elemSpecs[fUid] = fiber;
                        }
                        std::string ek = prevUid + "->" + fUid;
                        if (edgesMap.find(ek) == edgesMap.end())
                            edgesMap[ek] = {prevUid, fUid};
                        prevUid = fUid;
                    }
                    std::string eUid = "edfa " + ie.moduleName;
                    if (nodesMap.find(eUid) == nodesMap.end())
                        nodesMap[eUid] = {eUid, "Edfa", 0};
                    if (elemSpecs.find(eUid) == elemSpecs.end()) {
                        QoTElementDesc edfa;
                        edfa.type = "Edfa";
                        edfa.uid = eUid;
                        cModule *edfaMod = findModuleByPath(ie.moduleName.c_str());
                        if (edfaMod) {
                            edfa.typeVariety = edfaMod->par("typeVariety").stdstringValue();
                            edfa.gainTarget = edfaMod->par("gainTarget").doubleValue();
                            edfa.tiltTarget = edfaMod->par("tiltTarget").doubleValue();
                            edfa.noiseFigure = edfaMod->par("noiseFigure").doubleValue();
                        }
                        applyEdfaOverride(edfa);
                        elemSpecs[eUid] = edfa;
                    }
                    std::string ek2 = prevUid + "->" + eUid;
                    if (edgesMap.find(ek2) == edgesMap.end())
                        edgesMap[ek2] = {prevUid, eUid};
                    prevUid = eUid;
                }
                if (link.lastSegmentLength > 0.01) {
                    std::string fUid = makeFiberUid(findModuleByPath(link.intermediates.back().moduleName.c_str()), "", dstMod, link.dstGate);
                    if (nodesMap.find(fUid) == nodesMap.end())
                        nodesMap[fUid] = {fUid, "Fiber", link.lastSegmentLength};
                    if (elemSpecs.find(fUid) == elemSpecs.end()) {
                        QoTElementDesc fiber;
                        fiber.type = "Fiber";
                        fiber.uid = fUid;
                        fiber.length = link.lastSegmentLength;
                        fiber.attenuation = link.lastSegmentAttenuation;
                        elemSpecs[fUid] = fiber;
                    }
                    std::string ek = prevUid + "->" + fUid;
                    if (edgesMap.find(ek) == edgesMap.end())
                        edgesMap[ek] = {prevUid, fUid};
                    prevUid = fUid;
                }
            }
            std::string ek = prevUid + "->" + dstUid;
            if (edgesMap.find(ek) == edgesMap.end())
                edgesMap[ek] = {prevUid, dstUid};
        }
    }

    // --- Write JSON ---
    f << "{\n";

    // metadata
    f << "  \"metadata\": {\n";
    f << "    \"onsGridMinFreqTHz\": " << gnpyToggles_.onsGridMinFreqHz / 1e12 << ",\n";
    // Grid geometry, sourced from the OpticalGrid submodule.
    f << "    \"fMinTHz\": " << gnpyToggles_.onsGridMinFreqHz / 1e12 << ",\n";
    f << "    \"fMaxTHz\": " << gnpyToggles_.gridMaxFreqHz / 1e12 << ",\n";
    f << "    \"spacingGHz\": " << gnpyToggles_.gridSlotWidthHz / 1e9 << ",\n";
    f << "    \"probeChannelsEnabled\": " << (gnpyToggles_.probeChannelsEnabled ? "true" : "false") << ",\n";
    f << "    \"numSnapshots\": " << networkQoTState_.history.size() << "\n";
    f << "  },\n";

    // Equipment catalog
    {
        std::string eqptPath = par("eqptConfig").stdstringValue();
        if (!eqptPath.empty() && eqptPath[0] != '/') {
            char resolved[PATH_MAX];
            if (realpath(eqptPath.c_str(), resolved) != nullptr)
                eqptPath = resolved;
        }
        std::ifstream eqptFile(eqptPath);
        if (eqptFile.is_open()) {
            std::string eqptContent((std::istreambuf_iterator<char>(eqptFile)),
                                    std::istreambuf_iterator<char>());
            eqptFile.close();
            f << "  \"equipment\": " << eqptContent << ",\n";
        } else {
            f << "  \"equipment\": {},\n";
            EV_WARN << "Cannot read eqpt config for JSON export: " << eqptPath << "\n";
        }
    }

    // topology.nodes
    f << "  \"topology\": {\n";
    f << "    \"nodes\": [\n";
    {
        int i = 0;
        for (const auto &[uid, node] : nodesMap) {
            f << "      {\"id\": \"" << jsonEsc(node.id)
              << "\", \"type\": \"" << jsonEsc(node.type) << "\"";
            if (node.lengthKm > 0)
                f << ", \"length_km\": " << node.lengthKm;

            auto specIt = elemSpecs.find(uid);
            if (specIt != elemSpecs.end()) {
                const auto &e = specIt->second;
                if (!e.typeVariety.empty())
                    f << ", \"type_variety\": \"" << jsonEsc(e.typeVariety) << "\"";

                if (e.type == "Fiber") {
                    f << ", \"attenuation_db_km\": " << e.attenuation
                      << ", \"dispersion_ps_nm_km\": " << e.dispersion
                      << ", \"gamma_per_w_km\": " << (e.gamma * 1e3)
                      << ", \"pmd_coef_ps_sqrt_km\": " << e.pmdCoef;
                } else if (e.type == "Edfa") {
                    f << ", \"gain_target_db\": " << e.gainTarget
                      << ", \"tilt_target_db\": " << e.tiltTarget
                      << ", \"noise_figure_db\": " << e.noiseFigure;
                    if (e.effectiveGain > 0)
                        f << ", \"effective_gain_db\": " << e.effectiveGain;
                    if (e.outVoa > 0)
                        f << ", \"out_voa_db\": " << e.outVoa;
                    if (e.deltaP != 0)
                        f << ", \"delta_p_db\": " << e.deltaP;
                } else if (e.type == "Roadm") {
                    if (e.targetPchOut > -90)
                        f << ", \"target_pch_out_dbm\": " << e.targetPchOut;
                } else if (e.type == "Transceiver") {
                    f << ", \"tx_power_dbm\": " << e.txPower;
                }
            }

            f << "}";
            if (++i < (int)nodesMap.size())
                f << ",";
            f << "\n";
        }
    }
    f << "    ],\n";

    // topology.edges
    f << "    \"edges\": [\n";
    {
        int i = 0;
        for (const auto &[key, edge] : edgesMap) {
            f << "      {\"src\": \"" << jsonEsc(edge.src)
              << "\", \"dst\": \"" << jsonEsc(edge.dst) << "\"}";
            if (++i < (int)edgesMap.size())
                f << ",";
            f << "\n";
        }
    }
    f << "    ]\n";
    f << "  },\n";

    // snapshots
    auto wattToDbm = [](double w) -> double {
        return (w > 0) ? 10.0 * std::log10(w) + 30.0 : -99.0;
    };

    f << "  \"snapshots\": [\n";
    for (int si = 0; si < (int)networkQoTState_.history.size(); si++) {
        const auto &snap = networkQoTState_.history[si];
        f << "    {\n";
        f << "      \"timestamp\": " << snap.timestamp.dbl() << ",\n";
        f << "      \"trigger\": \"" << jsonEsc(snap.triggerType) << "\",\n";
        f << "      \"triggeringDemand\": " << decodeDemandId(snap.triggeringDemandId) << ",\n";
        f << "      \"amplifiersOptimized\": " << (snap.amplifiersOptimized ? "true" : "false") << ",\n";
        f << "      \"agcIterations\": " << snap.agcIterations << ",\n";
        f << "      \"agcMaxGainChangeDb\": " << snap.agcMaxGainChangeDb << ",\n";
        f << "      \"hasSaturation\": " << (!snap.saturationEvents.empty() ? "true" : "false") << ",\n";
        if (!snap.saturationEvents.empty()) {
            f << "      \"saturationEvents\": [\n";
            for (int sei = 0; sei < (int)snap.saturationEvents.size(); sei++) {
                const auto &evt = snap.saturationEvents[sei];
                f << "        {\"uid\": \"" << jsonEsc(evt.uid) << "\""
                  << ", \"gainTargetDb\": " << evt.gainTargetDb
                  << ", \"effectiveGainDb\": " << evt.effectiveGainDb
                  << ", \"gainReductionDb\": " << evt.gainReductionDb
                  << ", \"pinDb\": " << evt.pinDb
                  << ", \"poutDb\": " << evt.poutDb
                  << ", \"nch\": " << evt.nch
                  << "}";
                if (sei < (int)snap.saturationEvents.size() - 1)
                    f << ",";
                f << "\n";
            }
            f << "      ],\n";
        }

        // lightpaths
        f << "      \"lightpaths\": [\n";

        std::map<int, std::vector<std::pair<int, std::string>>> demandElems;
        for (const auto &[key, pos] : snap.elementOrder) {
            demandElems[key.first].push_back({pos, key.second});
        }

        int li = 0;
        for (const auto &ls : snap.lightpathSnapshots) {
            f << "        {\n";
            f << "          \"demandId\": " << ls.demandId << ",\n";
            f << "          \"originalDemandId\": " << decodeDemandId(ls.demandId) << ",\n";
            f << "          \"direction\": " << (ls.demandId & 1) << ",\n";
            f << "          \"src\": \"" << jsonEsc(ls.src) << "\",\n";
            f << "          \"dst\": \"" << jsonEsc(ls.dst) << "\",\n";
            f << "          \"gsnrDb\": " << ls.finalGsnrDb << ",\n";
            f << "          \"osnrDb\": " << ls.finalOsnrDb << ",\n";
            f << "          \"marginDb\": " << ls.marginDb << ",\n";
            f << "          \"feasible\": " << (ls.feasible ? "true" : "false") << ",\n";
            f << "          \"numSlots\": " << ls.numSlots << ",\n";
            f << "          \"slotStart\": " << ls.slotStart << ",\n";
            f << "          \"slotEnd\": " << ls.slotEnd << ",\n";
            f << "          \"requiredOsnrDb\": " << ls.requiredOsnrDb << ",\n";
            f << "          \"modulation\": \"" << jsonEsc(ls.modulationName) << "\",\n";

            f << "          \"route\": [";
            auto it = demandElems.find(ls.demandId);
            if (it != demandElems.end()) {
                auto &elems = it->second;
                std::sort(elems.begin(), elems.end());
                bool first = true;
                for (const auto &[pos, uid] : elems) {
                    auto typeIt = snap.elementTypes.find(uid);
                    if (typeIt == snap.elementTypes.end())
                        continue;
                    if (typeIt->second == "Roadm" || typeIt->second == "Transceiver") {
                        if (!first)
                            f << ", ";
                        f << "\"" << jsonEsc(uid) << "\"";
                        first = false;
                    }
                }
            }
            f << "]\n";

            f << "        }";
            if (++li < (int)snap.lightpathSnapshots.size())
                f << ",";
            f << "\n";
        }

        f << "      ],\n";

        // elementStates
        f << "      \"elementStates\": [\n";
        {
            struct ElemRecord {
                std::string uid, type;
                int order, demandId, slot;
                double freqTHz, sigDbm, aseDbm, nliDbm, gsnrDb, osnrDb, cdPsNm, pmdPs;
                bool isProbe;
                bool hasEdfaGain;
                double gainTargetDb, effectiveGainDb, outVoaDb, deltaPDb;
                bool saturated;
            };

            std::map<std::string, QoTSnapshot::EdfaGainSnapshot> edfaLookup;
            for (const auto &eg : snap.edfaGains)
                edfaLookup[eg.uid] = eg;

            std::set<std::string> saturatedUids;
            for (const auto &evt : snap.saturationEvents)
                saturatedUids.insert(evt.uid);

            std::vector<ElemRecord> records;
            for (const auto &[elemUid, channels] : snap.elementStates) {
                auto typeIt = snap.elementTypes.find(elemUid);
                std::string etype = (typeIt != snap.elementTypes.end()) ? typeIt->second : "Unknown";

                bool hasEg = false;
                double gt = 0, eg = 0, ov = 0, dp = 0;
                bool isSaturated = false;
                auto egIt = edfaLookup.find(elemUid);
                if (egIt != edfaLookup.end()) {
                    hasEg = true;
                    gt = egIt->second.gainTargetDb;
                    eg = egIt->second.effectiveGainDb;
                    ov = egIt->second.outVoaDb;
                    dp = egIt->second.deltaPDb;
                    isSaturated = saturatedUids.count(elemUid) > 0;
                }

                for (const auto &[slot, cs] : channels) {
                    bool probe = (cs.demandId == -1);
                    int order = -1;
                    if (!probe) {
                        auto ordIt = snap.elementOrder.find({cs.demandId, elemUid});
                        if (ordIt != snap.elementOrder.end())
                            order = ordIt->second;
                    }
                    records.push_back({elemUid, etype, order, cs.demandId, cs.slotIndex,
                                       cs.frequencyHz / 1e12,
                                       wattToDbm(cs.signalW), wattToDbm(cs.aseW), wattToDbm(cs.nliW),
                                       cs.gsnrDb(), cs.osnrDb(), cs.cdPsNm(), cs.pmdPs(),
                                       probe,
                                       hasEg, gt, eg, ov, dp, isSaturated});
                }
            }

            std::sort(records.begin(), records.end(), [](const ElemRecord &a, const ElemRecord &b) {
                if (a.isProbe != b.isProbe)
                    return !a.isProbe;
                if (!a.isProbe) {
                    if (a.demandId != b.demandId)
                        return a.demandId < b.demandId;
                    return a.order < b.order;
                }
                if (a.uid != b.uid)
                    return a.uid < b.uid;
                return a.freqTHz < b.freqTHz;
            });

            for (int ri = 0; ri < (int)records.size(); ri++) {
                const auto &r = records[ri];
                f << "        {"
                  << "\"uid\": \"" << jsonEsc(r.uid) << "\""
                  << ", \"type\": \"" << jsonEsc(r.type) << "\""
                  << ", \"order\": " << r.order
                  << ", \"demandId\": " << r.demandId
                  << ", \"originalDemandId\": " << decodeDemandId(r.demandId)
                  << ", \"direction\": " << (r.demandId & 1)
                  << ", \"slot\": " << r.slot
                  << ", \"freqTHz\": " << r.freqTHz
                  << ", \"signalDbm\": " << r.sigDbm
                  << ", \"aseDbm\": " << r.aseDbm
                  << ", \"nliDbm\": " << r.nliDbm
                  << ", \"gsnrDb\": " << r.gsnrDb
                  << ", \"osnrDb\": " << r.osnrDb
                  << ", \"cdPsNm\": " << r.cdPsNm
                  << ", \"pmdPs\": " << r.pmdPs
                  << ", \"isProbe\": " << (r.isProbe ? "true" : "false");
                if (r.hasEdfaGain) {
                    f << ", \"gainTargetDb\": " << r.gainTargetDb
                      << ", \"effectiveGainDb\": " << r.effectiveGainDb
                      << ", \"outVoaDb\": " << r.outVoaDb
                      << ", \"deltaPDb\": " << r.deltaPDb
                      << ", \"saturated\": " << (r.saturated ? "true" : "false");
                }
                f << "}";
                if (ri < (int)records.size() - 1)
                    f << ",";
                f << "\n";
            }
        }
        f << "      ]\n";

        f << "    }";
        if (si < (int)networkQoTState_.history.size() - 1)
            f << ",";
        f << "\n";
    }
    f << "  ]\n";
    f << "}\n";

    f.close();
    EV << "Wrote QoT visualization to " << filename
       << " (" << nodesMap.size() << " nodes, " << edgesMap.size() << " edges, "
       << networkQoTState_.history.size() << " snapshots)\n";
}
#endif
