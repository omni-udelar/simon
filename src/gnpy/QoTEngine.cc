//
// OMNeT Optical Network Simulator — GNPy Integration
//
// QoTEngine.cc — Per-step propagation engine implementation.
//
// Main entry point: evaluatePath(QoTLightpathDesc)
//   1. Builds GNPy Python objects (Fiber, Edfa, Roadm, Transceiver) from the
//      equipment catalog, overriding only span-specific parameters.
//   2. Sets up ROADM internal paths (add/drop/express) and reference powers.
//   3. Creates SpectralInformation with txPower converted to Watts.
//   4. Propagates the signal through each element: si = element(si).
//   5. After each step, extracts signal/ASE/NLI (W→dBm), GSNR, OSNR, CD, PMD.
//   6. Checks feasibility against the operational mode: OSNR (0.1 nm) >= required OSNR.
//
// Also provides parseLightpaths() for parsing explicit <qot-lightpath> XML.
//

#include "gnpy/QoTEngine.h"
#ifdef GNPY_INTEGRATION

#include "gnpy/GnpyBridge.h"
#include "gnpy/NetworkQoTState.h"
#include "rsa/OperationalMode.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <pybind11/embed.h>
#include <pybind11/numpy.h>
#include <pybind11/stl.h>
#include <queue>

namespace py = pybind11;

// ---------------------------------------------------------------------------
// XML Parsing: <qot-lightpath> → QoTLightpathDesc
// ---------------------------------------------------------------------------

std::vector<QoTLightpathDesc> QoTEngine::parseLightpaths(cXMLElement *timeConfig)
{
    std::vector<QoTLightpathDesc> result;

    cXMLElementList lpElems = timeConfig->getChildrenByTagName("qot-lightpath");
    for (auto *lpElem : lpElems) {
        QoTLightpathDesc lp;
        lp.id = lpElem->getAttribute("id") ? lpElem->getAttribute("id") : "";
        lp.src = lpElem->getAttribute("src") ? lpElem->getAttribute("src") : "";
        lp.dst = lpElem->getAttribute("dst") ? lpElem->getAttribute("dst") : "";

        const char *modeName = lpElem->getAttribute("operationalMode");
        const OperationalMode *mode = modeName ? findOperationalMode(modeName) : nullptr;
        if (!mode)
            throw cRuntimeError("<qot-lightpath id='%s'>: operationalMode '%s' is missing or unknown", lp.id.c_str(),
                                modeName ? modeName : "");
        lp.operationalMode = mode->name;
        lp.baudRate = mode->baudRate;
        lp.txOsnr = mode->txOsnr;
        if (lpElem->getAttribute("txPower"))
            lp.txPower = atof(lpElem->getAttribute("txPower"));
        if (lpElem->getAttribute("spacing"))
            lp.spacing = atof(lpElem->getAttribute("spacing"));
        if (lpElem->getAttribute("rollOff"))
            lp.rollOff = atof(lpElem->getAttribute("rollOff"));
        if (lpElem->getAttribute("fMin"))
            lp.fMin = atof(lpElem->getAttribute("fMin"));
        if (lpElem->getAttribute("fMax"))
            lp.fMax = atof(lpElem->getAttribute("fMax"));

        cXMLElementList elemElems = lpElem->getChildrenByTagName("element");
        for (auto *elemNode : elemElems) {
            QoTElementDesc desc;
            desc.type = elemNode->getAttribute("type") ? elemNode->getAttribute("type") : "";
            desc.uid = elemNode->getAttribute("uid") ? elemNode->getAttribute("uid") : "";

            if (elemNode->getAttribute("typeVariety"))
                desc.typeVariety = elemNode->getAttribute("typeVariety");
            if (elemNode->getAttribute("length"))
                desc.length = atof(elemNode->getAttribute("length"));
            if (elemNode->getAttribute("attenuation"))
                desc.attenuation = atof(elemNode->getAttribute("attenuation"));
            if (elemNode->getAttribute("dispersion"))
                desc.dispersion = atof(elemNode->getAttribute("dispersion"));
            if (elemNode->getAttribute("gamma"))
                desc.gamma = atof(elemNode->getAttribute("gamma"));
            if (elemNode->getAttribute("pmdCoef"))
                desc.pmdCoef = atof(elemNode->getAttribute("pmdCoef"));
            if (elemNode->getAttribute("gainTarget"))
                desc.gainTarget = atof(elemNode->getAttribute("gainTarget"));
            if (elemNode->getAttribute("tiltTarget"))
                desc.tiltTarget = atof(elemNode->getAttribute("tiltTarget"));
            if (elemNode->getAttribute("noiseFigure"))
                desc.noiseFigure = atof(elemNode->getAttribute("noiseFigure"));
            if (elemNode->getAttribute("txPower"))
                desc.txPower = atof(elemNode->getAttribute("txPower"));
            if (elemNode->getAttribute("targetPchOut"))
                desc.targetPchOut = atof(elemNode->getAttribute("targetPchOut"));

            lp.elements.push_back(desc);
        }

        assignRoadmPathTypes(lp.elements);
        result.push_back(lp);
    }

    return result;
}

// ---------------------------------------------------------------------------
// Helper: Extract per-channel metrics from SpectralInformation (channel 0)
// ---------------------------------------------------------------------------

static ElementQoTMetrics extractMetrics(py::object &si, const std::string &uid,
                                        const std::string &type, py::module_ &utils)
{
    ElementQoTMetrics m;
    m.uid = uid;
    m.type = type;

    // Get numpy arrays for channel 0
    py::object signal_arr = si.attr("signal");
    py::object ase_arr = si.attr("ase");
    py::object nli_arr = si.attr("nli");
    py::object cd_arr = si.attr("chromatic_dispersion");
    py::object pmd_arr = si.attr("pmd");

    // Extract first channel values (index 0)
    double signal_w = signal_arr.attr("__getitem__")(0).cast<double>();
    double ase_w = ase_arr.attr("__getitem__")(0).cast<double>();
    double nli_w = nli_arr.attr("__getitem__")(0).cast<double>();
    double cd_val = cd_arr.attr("__getitem__")(0).cast<double>();
    double pmd_val = pmd_arr.attr("__getitem__")(0).cast<double>();

    // Convert W → dBm using GNPy's watt2dbm
    py::object watt2dbm = utils.attr("watt2dbm");
    m.signal_dbm = watt2dbm(signal_w).cast<double>();

    // Handle zero/negative values for noise (log of zero)
    if (ase_w > 0)
        m.ase_dbm = watt2dbm(ase_w).cast<double>();
    else
        m.ase_dbm = -99.0;

    if (nli_w > 0)
        m.nli_dbm = watt2dbm(nli_w).cast<double>();
    else
        m.nli_dbm = -99.0;

    // OSNR = signal / ASE (linear, convert to dB)
    if (ase_w > 0)
        m.osnr_db = 10.0 * std::log10(signal_w / ase_w);
    else
        m.osnr_db = 99.0;

    // GSNR = signal / (ASE + NLI)
    double noise_total = ase_w + nli_w;
    if (noise_total > 0)
        m.gsnr_db = 10.0 * std::log10(signal_w / noise_total);
    else
        m.gsnr_db = 99.0;

    // CD: s/m → ps/nm (multiply by 1e12 / 1e-9 = 1e3... actually GNPy stores in s/m)
    // GNPy chromatic_dispersion is accumulated in s/m
    // To convert to ps/nm: value_s_per_m * 1e12 (s→ps) * 1e-9 (m→nm) = value * 1e3
    m.cd_ps_nm = cd_val * 1e3;

    // PMD: s → ps
    m.pmd_ps = pmd_val * 1e12;

    return m;
}

// Adds SNR penalties (dB, 0.1 nm reference: transceiver tx_osnr, ROADM roadm-osnr) to a
// propagated SNR (dB at baudRate). GNPy does this in Transceiver.update_snr(), which needs
// a Transceiver that GNPy propagated itself; the network-wide engine has none, so the sum
// of the penalties is repeated here and the combination is GNPy's snr_sum().
static double addSnrPenalties(double rawDb, double baudRate, const std::vector<double> &penaltiesDb)
{
    double addedLin = 0.0;
    for (double p : penaltiesDb)
        if (!std::isnan(p))
            addedLin += std::pow(10.0, -p / 10.0);
    if (addedLin == 0.0)
        return rawDb;
    double addedDb = -10.0 * std::log10(addedLin);
    py::object snrSum = GnpyBridge::getInstance().utilsMod().attr("snr_sum");
    return snrSum(rawDb, baudRate, addedDb).cast<double>();
}

static py::dict penaltyCurveDict(const PenaltyCurve &curve)
{
    py::dict d;
    d["up_to_boundary"] = py::cast(curve.upToBoundary);
    d["penalty_value"] = py::cast(curve.penaltyDb);
    return d;
}

ModeQoT evaluateModeQoT(const OperationalMode &mode, double finalGsnrDb, double baudRate, const ElementQoTMetrics &atReceiver)
{
    ModeQoT q;
    // GNPy computes the CD and PMD penalties (Transceiver.calc_penalties); the transceiver
    // here only carries the received impairments, it does not propagate anything
    py::object rx = GnpyBridge::getInstance().elementsMod().attr("Transceiver")(py::arg("uid") = "mode-penalty");
    rx.attr("chromatic_dispersion") = atReceiver.cd_ps_nm;
    rx.attr("pmd") = atReceiver.pmd_ps;
    py::dict penalties;
    penalties["chromatic_dispersion"] = penaltyCurveDict(mode.chromaticDispersion);
    penalties["pmd"] = penaltyCurveDict(mode.pmd);
    rx.attr("calc_penalties")(penalties);
    py::dict computed = rx.attr("penalties");
    q.cdPenaltyDb = computed["chromatic_dispersion"].cast<double>();
    q.pmdPenaltyDb = computed["pmd"].cast<double>();
    q.penaltyDb = rx.attr("total_penalty").cast<double>();

    q.osnr01nmDb = finalGsnrDb + 10.0 * std::log10(baudRate / 12.5e9);
    q.requiredOsnrDb = requiredOsnrDb(mode, q.penaltyDb, atReceiver.signal_dbm);
    q.marginDb = q.osnr01nmDb - q.requiredOsnrDb;
    return q;
}

static double rxPowerDbm(const PathQoTResult &r) { return r.perElement.empty() ? NAN : r.perElement.back().signal_dbm; }
static double rxPowerDbm(const ActiveLightpath &lp) { return lp.perElementMetrics.empty() ? NAN : lp.perElementMetrics.back().signal_dbm; }

// Judges a lightpath against its operational mode
static bool judgeFeasible(const std::string &modeName, double finalGsnrDb, double baudRate,
                          const std::vector<ElementQoTMetrics> &perElement, ModeQoT &modeQoT)
{
    modeQoT = ModeQoT();
    const OperationalMode *mode = findOperationalMode(modeName);
    if (!mode)
        throw cRuntimeError("QoTEngine: lightpath without a known operational mode ('%s')", modeName.c_str());
    if (perElement.empty())
        return false;
    modeQoT = evaluateModeQoT(*mode, finalGsnrDb, baudRate, perElement.back());
    return modeQoT.marginDb >= 0;
}

void QoTEngine::assignRoadmPathTypes(std::vector<QoTElementDesc> &elements)
{
    std::vector<size_t> segment;
    auto closeSegment = [&]() {
        for (size_t k = 0; k < segment.size(); ++k)
            elements[segment[k]].roadmPathType = k == 0 ? "add" : k + 1 == segment.size() ? "drop" : "express";
        segment.clear();
    };
    for (size_t i = 0; i < elements.size(); ++i) {
        if (elements[i].type == "Transceiver")
            closeSegment();
        else if (elements[i].type == "Roadm")
            segment.push_back(i);
    }
    closeSegment();
}

// A drop toward a transceiver has its own per-channel output (OpenROADM MW-Wr); GNPy takes it
// as the output power of that degree
static void setDropPower(py::object &roadm, const QoTElementDesc &desc, const std::string &pathType, const std::string &degree)
{
    if (desc.dropPchOut > -90 && pathType == "drop" && !degree.empty()) {
        py::dict perDegree = roadm.attr("per_degree_pch_out_dbm");
        perDegree[py::str(degree)] = desc.dropPchOut;
    }
}

double QoTEngine::roadmTargetPchOutDbm(const QoTElementDesc &roadm)
{
    if (roadm.targetPchOut > -90)
        return roadm.targetPchOut;
    auto it = roadmTargetCache_.find(roadm.typeVariety);
    if (it != roadmTargetCache_.end())
        return it->second;
    GnpyFeatureToggles toggles;
    toggles.powerEqualizationEnabled = true;
    double target = buildGnpyElement(roadm, toggles, 0.0).attr("target_pch_out_dbm").cast<double>();
    roadmTargetCache_[roadm.typeVariety] = target;
    return target;
}

double QoTEngine::roadmOsnrDb(const QoTElementDesc &roadm, double frequencyHz)
{
    auto key = std::make_tuple(roadm.typeVariety, roadm.roadmPathType, frequencyHz);
    auto it = roadmOsnrCache_.find(key);
    if (it != roadmOsnrCache_.end())
        return it->second;

    // The degrees only name the internal path; the impairment depends on the catalog
    // entry, the path type and the frequency.
    GnpyFeatureToggles toggles;
    py::object elem = buildGnpyElement(roadm, toggles, 0.0);
    elem.attr("set_roadm_paths")(py::arg("from_degree") = "in", py::arg("to_degree") = "out",
                                 py::arg("path_type") = roadm.roadmPathType);
    py::object freqs = py::module_::import("numpy").attr("array")(py::make_tuple(frequencyHz));
    py::object value = elem.attr("get_impairment")("roadm-osnr", freqs, "in", "out");
    double osnr = value.is_none() ? std::nan("") : value.attr("__getitem__")(0).cast<double>();
    roadmOsnrCache_[key] = osnr;
    return osnr;
}

// ---------------------------------------------------------------------------
// Core: Per-Step Propagation
// ---------------------------------------------------------------------------

PathQoTResult QoTEngine::evaluatePath(const QoTLightpathDesc &lightpath)
{
    PathQoTResult result;
    result.lightpathId = lightpath.id;

    GnpyBridge &bridge = GnpyBridge::getInstance();
    if (!bridge.isInitialized()) {
        EV_ERROR << "QoTEngine: GnpyBridge not initialized!" << std::endl;
        result.feasible = false;
        result.finalGsnrDb = -99.0;
        result.finalOsnrDb = -99.0;
        return result;
    }

    py::gil_scoped_acquire gil;

    try {
        py::module_ &elements = bridge.elementsMod();
        py::module_ &info = bridge.infoMod();
        py::module_ &utils = bridge.utilsMod();
        py::object &eqpt = bridge.equipment();

        // --- Build GNPy element objects ---
        // These are INDEPENDENT objects — they do NOT modify OMNeT++ topology parameters.
        // GNPy elements are constructed from XML/config values and used only for QoT computation.
        py::module_ builtins = py::module_::import("builtins");
        py::object py_vars = builtins.attr("vars");
        auto spanParams = bridge.getSpanDesignParams();

        std::vector<py::object> gnpyElements;
        for (const auto &desc : lightpath.elements) {
            py::object elem;

            if (desc.type == "Fiber") {
                // Start from equipment catalog defaults (SSMF) if available.
                // The catalog params are already in GNPy's internal SI units
                // (dispersion in s/m², gamma in 1/(W·m), pmd_coef in s/√m),
                // so we do NOT override them with XML values that use
                // user-facing units (ps/nm/km, 1/(W·km), ps/√km).
                // We only override length, loss_coef, and connector losses.
                std::string fiberVariety = desc.typeVariety.empty()
                                               ? "SSMF"
                                               : desc.typeVariety;
                py::dict params;
                bool fromCatalog = false;
                if (eqpt.contains("Fiber")) {
                    py::object fiber_cat = eqpt["Fiber"];
                    if (fiber_cat.contains(fiberVariety)) {
                        params = py::dict(py_vars(fiber_cat[py::str(fiberVariety)]).cast<py::dict>());
                        fromCatalog = true;
                    }
                }

                // Override span-specific params (same units in catalog and XML)
                params["length"] = desc.length;
                params["length_units"] = "km";
                params["loss_coef"] = desc.attenuation;
                params["att_in"] = 0.0;
                params["con_in"] = spanParams.conIn;
                params["con_out"] = spanParams.conOut;

                // Only set dispersion/gamma/pmd_coef from XML if no catalog
                // (requires unit conversion from user-facing to SI)
                if (!fromCatalog) {
                    // dispersion: ps/(nm·km) → s/m² (multiply by 1e-6)
                    params["dispersion"] = desc.dispersion * 1e-6;
                    // gamma: 1/(W·km) → 1/(W·m) (multiply by 1e-3)
                    params["gamma"] = desc.gamma * 1e-3;
                    // pmd_coef: ps/√km → s/√m (multiply by 1e-12 / √1000)
                    params["pmd_coef"] = desc.pmdCoef * 1e-12 / std::sqrt(1000.0);
                }

                elem = elements.attr("Fiber")(
                    py::arg("uid") = desc.uid,
                    py::arg("params") = params);

                // Set ref_pch_in_dbm (normally done by design_network)
                // Use TX power as reference input power for the first fiber,
                // otherwise estimate from previous element
                elem.attr("ref_pch_in_dbm") = lightpath.txPower;
            } else if (desc.type == "Edfa") {
                // Edfa REQUIRES full params from equipment catalog (type_def, nf_model, etc.)
                std::string variety = desc.typeVariety.empty()
                                          ? "std_medium_gain"
                                          : desc.typeVariety;
                py::dict params;
                if (eqpt.contains("Edfa")) {
                    py::object edfa_cat = eqpt["Edfa"];
                    if (edfa_cat.contains(variety)) {
                        params = py::dict(py_vars(edfa_cat[py::str(variety)]).cast<py::dict>());
                    } else {
                        EV_WARN << "QoTEngine: Edfa variety '" << variety
                                << "' not found in equipment" << std::endl;
                    }
                }

                py::dict operational;
                operational["gain_target"] = desc.gainTarget;
                operational["tilt_target"] = desc.tiltTarget;
                operational["out_voa"] = 0.0;

                elem = elements.attr("Edfa")(
                    py::arg("uid") = desc.uid,
                    py::arg("params") = params,
                    py::arg("operational") = operational);
            } else if (desc.type == "Roadm") {
                // Load ROADM params from equipment catalog (requires add_drop_osnr)
                py::dict params;
                if (eqpt.contains("Roadm")) {
                    py::object roadm_cat = eqpt["Roadm"];
                    // Use default variety (first entry without type_variety key)
                    std::string variety = desc.typeVariety.empty()
                                              ? "default"
                                              : desc.typeVariety;
                    if (roadm_cat.contains(variety)) {
                        params = py::dict(py_vars(roadm_cat[py::str(variety)]).cast<py::dict>());
                    }
                }
                elem = elements.attr("Roadm")(
                    py::arg("uid") = desc.uid,
                    py::arg("params") = params);

                // Override target output power if specified in XML
                if (desc.targetPchOut > -90) {
                    elem.attr("target_pch_out_dbm") = desc.targetPchOut;
                }
            } else if (desc.type == "Transceiver") {
                py::dict params;
                elem = elements.attr("Transceiver")(
                    py::arg("uid") = desc.uid,
                    py::arg("params") = params);
            } else {
                EV_WARN << "QoTEngine: unknown element type '" << desc.type
                        << "' for uid '" << desc.uid << "'" << std::endl;
                continue;
            }

            gnpyElements.push_back(elem);
        }

        if (gnpyElements.empty()) {
            EV_ERROR << "QoTEngine: no valid elements in lightpath " << lightpath.id << std::endl;
            result.feasible = false;
            result.finalGsnrDb = -99.0;
            result.finalOsnrDb = -99.0;
            return result;
        }

        // --- Set up ROADM internal paths and reference input powers ---
        // GNPy's Roadm.propagate() requires roadm_paths (list of RoadmPath)
        // and ref_pch_in_dbm (dict mapping from_degree UID → input power dBm).
        // Normally populated by design_network(); for standalone elements we
        // call set_roadm_paths() directly and fill ref_pch_in_dbm manually.
        for (size_t i = 0; i < gnpyElements.size(); i++) {
            if (lightpath.elements[i].type != "Roadm")
                continue;

            py::object &roadm = gnpyElements[i];

            // Determine from_degree (previous element UID) and to_degree (next element UID)
            std::string fromDegree = (i > 0)
                                         ? lightpath.elements[i - 1].uid
                                         : "";
            std::string toDegree = (i + 1 < lightpath.elements.size())
                                       ? lightpath.elements[i + 1].uid
                                       : "";

            const std::string &pathType = lightpath.elements[i].roadmPathType;
            if (pathType.empty())
                throw cRuntimeError("QoTEngine: ROADM '%s' has no path type, assignRoadmPathTypes() was not called",
                                    lightpath.elements[i].uid.c_str());

            // Register the internal path (creates RoadmPath with impairments from catalog)
            roadm.attr("set_roadm_paths")(
                py::arg("from_degree") = fromDegree,
                py::arg("to_degree") = toDegree,
                py::arg("path_type") = pathType);

            // Set reference input power for this from_degree
            py::object refDict = roadm.attr("ref_pch_in_dbm");
            refDict[py::str(fromDegree)] = lightpath.txPower;

            EV_INFO << "QoTEngine: ROADM '" << lightpath.elements[i].uid
                    << "' set_roadm_paths(" << fromDegree << " → " << toDegree
                    << ", " << pathType << "), ref_pch_in=" << lightpath.txPower
                    << " dBm" << std::endl;
        }

        // --- Create SpectralInformation ---
        // Convert txPower from dBm to Watts
        py::object dbm2watt = utils.attr("dbm2watt");
        double txPowerW = dbm2watt(lightpath.txPower).cast<double>();

        py::object si = info.attr("create_input_spectral_information")(
            py::arg("f_min") = lightpath.fMin,
            py::arg("f_max") = lightpath.fMax,
            py::arg("roll_off") = lightpath.rollOff,
            py::arg("baud_rate") = lightpath.baudRate,
            py::arg("spacing") = lightpath.spacing,
            py::arg("tx_osnr") = lightpath.txOsnr,
            py::arg("tx_power") = txPowerW);

        // --- Configure NLI method (default: gn_model_analytic) ---
        bridge.setSimParams("gn_model_analytic", false);

        // --- Per-step propagation loop ---
        EV_INFO << "QoTEngine: evaluating lightpath '" << lightpath.id
                << "' with " << gnpyElements.size() << " elements" << std::endl;

        std::vector<double> penaltiesDb = {lightpath.txOsnr};
        for (size_t i = 0; i < gnpyElements.size(); i++) {
            const auto &desc = lightpath.elements[i];
            py::object &elem = gnpyElements[i];

            if (desc.type == "Roadm") {
                // ROADM needs degree (next element UID) and from_degree (previous element UID)
                std::string fromDegree = (i > 0) ? lightpath.elements[i - 1].uid : "";
                std::string toDegree = (i + 1 < lightpath.elements.size())
                                           ? lightpath.elements[i + 1].uid
                                           : "";

                setDropPower(elem, desc, desc.roadmPathType, toDegree);
                si = elem(si, py::arg("degree") = toDegree,
                          py::arg("from_degree") = fromDegree);
                // As in GNPy's request.propagate(): the ROADM path's roadm-osnr is a
                // penalty applied at the receiver, not noise added to the signal
                py::object osnr = elem.attr("get_impairment")("roadm-osnr", si.attr("frequency"), fromDegree, toDegree);
                if (!osnr.is_none())
                    penaltiesDb.push_back(osnr.attr("__getitem__")(0).cast<double>());
            } else {
                si = elem(si);
            }

            // Record metrics after this element
            ElementQoTMetrics metrics = extractMetrics(si, desc.uid, desc.type, utils);
            result.perElement.push_back(metrics);

            EV_INFO << "  [" << i << "] " << desc.type << " '" << desc.uid
                    << "': signal=" << metrics.signal_dbm << " dBm"
                    << ", ASE=" << metrics.ase_dbm << " dBm"
                    << ", NLI=" << metrics.nli_dbm << " dBm"
                    << ", GSNR=" << metrics.gsnr_db << " dB"
                    << ", OSNR=" << metrics.osnr_db << " dB"
                    << ", CD=" << metrics.cd_ps_nm << " ps/nm"
                    << ", PMD=" << metrics.pmd_ps << " ps" << std::endl;
        }

        // --- Final results ---
        if (!result.perElement.empty()) {
            const auto &last = result.perElement.back();
            result.finalGsnrDb = addSnrPenalties(last.gsnr_db, lightpath.baudRate, penaltiesDb);
            result.finalOsnrDb = addSnrPenalties(last.osnr_db, lightpath.baudRate, penaltiesDb);
        } else {
            result.finalGsnrDb = -99.0;
            result.finalOsnrDb = -99.0;
        }

        result.feasible = judgeFeasible(lightpath.operationalMode, result.finalGsnrDb, lightpath.baudRate,
                                        result.perElement, result.modeQoT);

        EV_INFO << "QoTEngine: lightpath '" << lightpath.id
                << "' final GSNR=" << result.finalGsnrDb << " dB"
                << (" (" + lightpath.operationalMode + ": OSNR "
                    + std::to_string(result.modeQoT.osnr01nmDb) + " dB/0.1nm, required "
                    + std::to_string(result.modeQoT.requiredOsnrDb) + " dB, CD/PMD penalty "
                    + std::to_string(result.modeQoT.penaltyDb) + " dB, RX " + std::to_string(rxPowerDbm(result)) + " dBm)")
                << " → " << (result.feasible ? "FEASIBLE" : "INFEASIBLE") << std::endl;

    } catch (const py::error_already_set &e) {
        EV_ERROR << "QoTEngine: Python error during evaluation of '"
                 << lightpath.id << "': " << e.what() << std::endl;
        result.feasible = false;
        result.finalGsnrDb = -99.0;
        result.finalOsnrDb = -99.0;
    }

    return result;
}

// =====================================================================
// Network-Wide QoT Engine (QoT_update)
// =====================================================================

// ---------------------------------------------------------------------------
// buildGnpyElement — Construct a single GNPy Python element from descriptor
// ---------------------------------------------------------------------------

py::object QoTEngine::buildGnpyElement(const QoTElementDesc &desc,
                                       const GnpyFeatureToggles &toggles,
                                       double refPowerDbm)
{
    GnpyBridge &bridge = GnpyBridge::getInstance();
    py::module_ &elements = bridge.elementsMod();
    py::object &eqpt = bridge.equipment();
    py::module_ builtins = py::module_::import("builtins");
    py::object py_vars = builtins.attr("vars");

    py::object elem;

    if (desc.type == "Fiber") {
        std::string fiberVariety = desc.typeVariety.empty()
                                       ? "SSMF"
                                       : desc.typeVariety;
        py::dict params;
        bool fromCatalog = false;
        if (eqpt.contains("Fiber")) {
            py::object fiber_cat = eqpt["Fiber"];
            if (fiber_cat.contains(fiberVariety)) {
                params = py::dict(py_vars(fiber_cat[py::str(fiberVariety)]).cast<py::dict>());
                fromCatalog = true;
            }
        }

        auto spanParams = bridge.getSpanDesignParams();
        params["length"] = desc.length;
        params["length_units"] = "km";
        params["loss_coef"] = desc.attenuation;
        params["att_in"] = 0.0;
        params["con_in"] = spanParams.conIn;
        params["con_out"] = spanParams.conOut;

        if (!fromCatalog) {
            params["dispersion"] = desc.dispersion * 1e-6;
            params["gamma"] = desc.gamma * 1e-3;
            params["pmd_coef"] = desc.pmdCoef * 1e-12 / std::sqrt(1000.0);
        }

        // Feature toggle: disable NLI by setting gamma to 0
        if (!toggles.nliEnabled) {
            params["gamma"] = 0.0;
        }

        elem = elements.attr("Fiber")(
            py::arg("uid") = desc.uid,
            py::arg("params") = params);
        elem.attr("ref_pch_in_dbm") = refPowerDbm;
    } else if (desc.type == "Edfa") {
        std::string variety = desc.typeVariety.empty()
                                  ? "std_medium_gain"
                                  : desc.typeVariety;
        py::dict params;
        if (eqpt.contains("Edfa")) {
            py::object edfa_cat = eqpt["Edfa"];
            if (edfa_cat.contains(variety)) {
                params = py::dict(py_vars(edfa_cat[py::str(variety)]).cast<py::dict>());
            }
        }

        py::dict operational;
        // Use power-mode computed gain if available, otherwise XML gain
        operational["gain_target"] = (desc.effectiveGain > 0) ? desc.effectiveGain : desc.gainTarget;
        operational["tilt_target"] = desc.tiltTarget;
        operational["out_voa"] = desc.outVoa;

        elem = elements.attr("Edfa")(
            py::arg("uid") = desc.uid,
            py::arg("params") = params,
            py::arg("operational") = operational);
    } else if (desc.type == "Roadm") {
        py::dict params;
        if (eqpt.contains("Roadm")) {
            py::object roadm_cat = eqpt["Roadm"];
            std::string variety = desc.typeVariety.empty()
                                      ? "default"
                                      : desc.typeVariety;
            if (roadm_cat.contains(variety)) {
                params = py::dict(py_vars(roadm_cat[py::str(variety)]).cast<py::dict>());
            }
        }
        elem = elements.attr("Roadm")(
            py::arg("uid") = desc.uid,
            py::arg("params") = params);
        if (desc.targetPchOut > -90) {
            elem.attr("target_pch_out_dbm") = desc.targetPchOut;
        }
        // When equalization disabled, set impossibly high target so ROADM
        // applies insertion loss only, without flattening channel powers.
        if (!toggles.powerEqualizationEnabled) {
            elem.attr("target_pch_out_dbm") = 99.0;
        }
    } else if (desc.type == "Transceiver") {
        py::dict params;
        elem = elements.attr("Transceiver")(
            py::arg("uid") = desc.uid,
            py::arg("params") = params);
    }

    return elem;
}

// ---------------------------------------------------------------------------
// topologicalSortSpans — BFS from source transceivers
// ---------------------------------------------------------------------------

std::vector<std::string> QoTEngine::topologicalSortSpans(
    const NetworkQoTState &networkState) const
{
    // Topological sort ensuring all input spans to a node are processed before
    // any output spans from that node.  Uses Kahn's algorithm on the span graph.
    //
    // Dependency: span B depends on span A if A.dstNode == B.srcNode
    // (i.e., span B starts from a node that span A feeds into).
    // Exception: Transceiver source nodes have no dependencies — they originate signals.

    // Build node → incoming/outgoing span maps
    std::map<std::string, std::set<std::string>> nodeInSpans;
    std::map<std::string, std::set<std::string>> nodeOutSpans;

    for (const auto &[key, span] : networkState.spans) {
        nodeOutSpans[span.srcNode].insert(key);
        nodeInSpans[span.dstNode].insert(key);
    }

    // Compute in-degree for each span: number of prerequisite spans.
    // A span's prerequisites are all spans that feed into its source node,
    // UNLESS the source node is a Transceiver (which originates signals).
    std::map<std::string, int> inDegree;
    for (const auto &[key, span] : networkState.spans) {
        auto srcIt = networkState.nodeStates.find(span.srcNode);
        bool srcIsTransceiver = (srcIt != networkState.nodeStates.end() && srcIt->second.nodeType == "Transceiver");
        if (srcIsTransceiver) {
            inDegree[key] = 0;
        } else {
            // Depends on all spans arriving at srcNode
            auto inIt = nodeInSpans.find(span.srcNode);
            inDegree[key] = (inIt != nodeInSpans.end()) ? (int)inIt->second.size() : 0;
        }
    }

    // BFS from zero-indegree spans
    std::queue<std::string> ready;
    for (const auto &[key, deg] : inDegree) {
        if (deg == 0)
            ready.push(key);
    }

    std::vector<std::string> order;
    while (!ready.empty()) {
        std::string spanKey = ready.front();
        ready.pop();
        order.push_back(spanKey);

        const SpanInfo &span = networkState.spans.at(spanKey);

        // Decrement in-degree of spans starting from this span's dstNode
        auto outIt = nodeOutSpans.find(span.dstNode);
        if (outIt != nodeOutSpans.end()) {
            for (const auto &outKey : outIt->second) {
                inDegree[outKey]--;
                if (inDegree[outKey] == 0)
                    ready.push(outKey);
            }
        }
    }

    // If some spans weren't reached (cycles), append them anyway
    // (optical networks can have bidirectional links which look like cycles)
    if (order.size() < networkState.spans.size()) {
        for (const auto &[key, span] : networkState.spans) {
            if (std::find(order.begin(), order.end(), key) == order.end()) {
                order.push_back(key);
            }
        }
    }

    return order;
}

// ---------------------------------------------------------------------------
// computePowerModeGains — Compute EDFA gain/VOA from span loss (power mode)
// ---------------------------------------------------------------------------

void QoTEngine::computePowerModeGains(
    std::vector<QoTElementDesc> &elements,
    double refPowerDbm,
    int numChannels,
    const GnpyFeatureToggles &toggles,
    double sourceOffsetDb)
{
    GnpyBridge &bridge = GnpyBridge::getInstance();

    // Read span design parameters from equipment catalog
    auto spanParams = bridge.getSpanDesignParams();
    double voaMargin = spanParams.voaMargin;
    double voaStep = spanParams.voaStep;

    // Track accumulated fiber loss between EDFAs
    double accumulatedLoss = 0.0; // dB
    double prevVoa = 0.0;         // dB
    // As in GNPy, the span source counts as the previous amplifier: a ROADM that
    // equalized below the reference leaves the first amplifier more to make up
    double prevDeltaP = sourceOffsetDb; // dB
    double inputOffsetDb = sourceOffsetDb;

    // Total reference power = per-channel power + 10*log10(numChannels)
    double refTotalDb = refPowerDbm + 10.0 * std::log10(std::max(numChannels, 1));

    bool nfOpt = toggles.nfOptimizedAgc;

    for (size_t i = 0; i < elements.size(); i++) {
        auto &elem = elements[i];

        if (elem.type == "Fiber") {
            // Accumulate span loss: attenuation * length + connector losses
            double fiberLoss = elem.attenuation * elem.length + spanParams.conIn + spanParams.conOut;
            accumulatedLoss += fiberLoss;
        } else if (elem.type == "Edfa") {
            // Get EDFA power limits from equipment catalog
            auto edfaParams = bridge.getEdfaPowerParams(elem.typeVariety);

            double spanLoss = accumulatedLoss;

            // Input power to this EDFA
            double pinDb = refTotalDb + inputOffsetDb - spanLoss;
            inputOffsetDb = 0.0;

            double gainTarget;
            double outVoa;
            double deltaP;

            if (nfOpt) {
                // --- NF-Optimized AGC ---
                // Run EDFA at gain_flatmax where NF is minimized.
                // VOA absorbs excess output power to maintain correct levels.

                // Compute delta_p: longer spans get higher launch power (more ASE
                // headroom), shorter spans get lower (less NLI).
                double dp = (spanLoss - spanParams.spanLossRef) * spanParams.powerSlope;
                double dpLimit = spanParams.deltaPowerRangeDb / 2.0;
                dp = std::max(-dpLimit, std::min(dp, dpLimit));
                deltaP = dp;

                // Start with gain_flatmax (minimum NF operating point)
                gainTarget = edfaParams.gainFlatmax;

                // Respect p_max: if input + gain > p_max, reduce gain
                if (pinDb + gainTarget > edfaParams.pMax)
                    gainTarget = edfaParams.pMax - pinDb;

                // Clamp to [gainMin, gainFlatmax]
                gainTarget = std::max(edfaParams.gainMin,
                                      std::min(gainTarget, edfaParams.gainFlatmax));

                // Compute needed gain (what span loss requires for correct output power)
                double neededGain = spanLoss + deltaP - prevDeltaP + prevVoa;

                // VOA absorbs the excess gain
                double voaFromGain = std::max(gainTarget - neededGain, 0.0);
                double voaFromPmax = std::max(pinDb + gainTarget - edfaParams.pMax, 0.0);
                outVoa = std::max(voaFromGain, voaFromPmax);

                // Round VOA down to step size and apply margin
                if (voaStep > 0 && outVoa > 0) {
                    outVoa = std::floor(outVoa / voaStep) * voaStep - voaMargin;
                }
                if (outVoa < 0)
                    outVoa = 0.0;

                EV_INFO << "QoTEngine [NF-opt AGC]: EDFA '" << elem.uid
                        << "' span_loss=" << spanLoss << " dB"
                        << ", gain_target=" << gainTarget << " dB (flatmax="
                        << edfaParams.gainFlatmax << ")"
                        << ", delta_p=" << deltaP << " dB"
                        << ", out_voa=" << outVoa << " dB"
                        << ", pin=" << pinDb << " dBm"
                        << ", p_max=" << edfaParams.pMax << " dBm"
                        << std::endl;
            } else {
                // --- Standard span-loss compensation ---
                deltaP = spanParams.deltaPowerRangeDbMin;

                // Compute gain target to compensate span loss
                gainTarget = spanLoss + deltaP - prevDeltaP + prevVoa;

                // NOTE: p_max saturation is handled by GNPy's EDFA model during
                // propagation, not pre-clamped here.  This allows the AGC convergence
                // loop to detect and iteratively correct saturation-induced gain changes,
                // mimicking real EDFA AGC behavior where the controller initially sets
                // gain to compensate span loss and the amplifier physically saturates.

                // Clamp gain: cannot exceed flatmax
                if (gainTarget > edfaParams.gainFlatmax)
                    gainTarget = edfaParams.gainFlatmax;

                // Clamp gain: cannot go below minimum
                if (gainTarget < edfaParams.gainMin)
                    gainTarget = edfaParams.gainMin;

                // Compute out_voa to absorb excess gain.
                // VOA is needed when gainTarget exceeds the gain actually required
                // (e.g., when gain_min forces a higher gain than span loss),
                // or when the output power would exceed p_max.
                double neededGain = spanLoss + deltaP - prevDeltaP + prevVoa;
                double voaFromGain = std::max(gainTarget - neededGain, 0.0);
                double voaFromPmax = std::max(pinDb + gainTarget - edfaParams.pMax, 0.0);
                outVoa = std::max(voaFromGain, voaFromPmax);

                // Round VOA down to step size and apply margin
                if (voaStep > 0 && outVoa > 0) {
                    outVoa = std::floor(outVoa / voaStep) * voaStep - voaMargin;
                }
                if (outVoa < 0)
                    outVoa = 0.0;

                EV_INFO << "QoTEngine [power mode]: EDFA '" << elem.uid
                        << "' span_loss=" << spanLoss << " dB"
                        << ", gain_target=" << gainTarget << " dB"
                        << " (XML was " << elem.gainTarget << " dB)"
                        << ", out_voa=" << outVoa << " dB"
                        << ", pin=" << pinDb << " dB"
                        << ", p_max=" << edfaParams.pMax << " dBm"
                        << std::endl;
            }

            // A gain set on the device stays: the deviation it leaves carries on to the next span
            if (elem.gainFixed) {
                gainTarget = elem.gainTarget;
                outVoa = 0.0;
                deltaP = prevDeltaP - prevVoa + gainTarget - spanLoss;
            }

            // Store computed values
            elem.effectiveGain = gainTarget;
            elem.outVoa = outVoa;
            elem.deltaP = deltaP;

            // Update state for next EDFA
            prevDeltaP = deltaP;
            prevVoa = outVoa;
            accumulatedLoss = 0.0; // Reset after EDFA
        }
    }
}

// ---------------------------------------------------------------------------
// generateGridAlignedProbes — Place probes at centers of empty flexi-grid slots
// ---------------------------------------------------------------------------
//
// Probes are placed at the center frequency of each empty slot in the ITU-T
// flexi-grid.  This ensures that probe GSNR measurements correspond to the
// exact frequency a new channel would use if allocated to that slot, giving
// realistic NLI cross-channel interference and ASE noise floor estimates.
//
// Each active channel occupies a range of slots derived from its center
// frequency and spectral width.  All slots outside those ranges are candidates
// for probe placement.  A stride parameter allows thinning (e.g., every 4th
// empty slot) to limit the number of probes in wide spectra.

static std::vector<double> generateGridAlignedProbes(
    double minEdgeFreqHz,                        // Lower edge of slot 0 (Hz)
    double slotWidthHz,                          // ITU-T flexi-grid slot width (Hz), e.g., 12.5e9
    double fMin,                                 // Probe lower bound (Hz)
    double fMax,                                 // Probe upper bound (Hz)
    const std::vector<double> &activeFreqs,      // Active channel center freqs (Hz)
    const std::vector<double> &activeSlotWidths, // Active channel spectral widths (Hz)
    int stride = 1)                              // Place a probe every N-th empty slot (1 = all)
{
    if (slotWidthHz <= 0)
        return {};

    // 1. Build set of occupied slot indices from active channels
    std::set<int> occupiedSlots;
    for (size_t i = 0; i < activeFreqs.size(); i++) {
        // Channel center → slot index
        int centerSlot = static_cast<int>(
            std::round((activeFreqs[i] - minEdgeFreqHz) / slotWidthHz - 0.5));
        // Number of slots this channel occupies (rounded up)
        int halfSlots = static_cast<int>(
            std::ceil(activeSlotWidths[i] / (2.0 * slotWidthHz) - 0.001));
        for (int s = centerSlot - halfSlots; s <= centerSlot + halfSlots; s++) {
            occupiedSlots.insert(s);
        }
    }

    // 2. Determine slot range within [fMin, fMax]
    int firstSlot = static_cast<int>(std::ceil((fMin - minEdgeFreqHz) / slotWidthHz));
    int lastSlot = static_cast<int>(std::floor((fMax - minEdgeFreqHz) / slotWidthHz)) - 1;
    if (firstSlot < 0)
        firstSlot = 0;

    // 3. Collect empty slots, applying stride
    std::vector<double> probes;
    int emptyCount = 0;
    for (int s = firstSlot; s <= lastSlot; s++) {
        if (occupiedSlots.count(s) == 0) {
            if (emptyCount % stride == 0) {
                double center = minEdgeFreqHz + (s + 0.5) * slotWidthHz;
                probes.push_back(center);
            }
            emptyCount++;
        }
    }
    return probes;
}
// ---------------------------------------------------------------------------
// propagateSpan — Propagate through fiber segments + EDFAs on one span
// ---------------------------------------------------------------------------

void QoTEngine::propagateSpan(SpanInfo &span,
                              std::vector<ChannelState> &channels,
                              const GnpyFeatureToggles &toggles,
                              std::map<std::string, std::map<int, ChannelState>> *elementStates,
                              std::map<std::string, std::string> *elementTypes,
                              std::vector<EdfaSaturationEvent> *saturationEvents)
{
    if (channels.empty())
        return;

    GnpyBridge &bridge = GnpyBridge::getInstance();

    // Build arrays from channel states
    size_t n = channels.size();
    std::vector<double> freqs(n), signals(n), bauds(n), osnrs(n);
    std::vector<double> aseVec(n), nliVec(n), cdVec(n), pmdVec(n);

    std::vector<double> slotWidths(n);

    for (size_t i = 0; i < n; i++) {
        freqs[i] = channels[i].frequencyHz;
        signals[i] = channels[i].signalW;
        bauds[i] = channels[i].baudRate;
        // tx_osnr is modeled as explicit ASE in aseW (injected at the source).
        // The SI's tx_osnr field is inert: no element reads it only request.py's
        // update_snr(), which is not used by the engine.
        // Pass it as infinite for clarity.
        osnrs[i] = 100.0;
        aseVec[i] = channels[i].aseW;
        nliVec[i] = channels[i].nliW;
        cdVec[i] = toggles.cdEnabled ? channels[i].cdSM : 0.0;
        pmdVec[i] = toggles.pmdEnabled ? channels[i].pmdS : 0.0;
        slotWidths[i] = channels[i].slotWidthHz;
    }

    double rollOff = 0.15;
    double ITU_SLOT_STEP = toggles.gridSlotWidthHz;

    // Probe channels model hypothetical signals at empty spectrum positions.
    // They use realistic power, baud rate, and slot width (matching active
    // channels) so the GN model computes cross-channel interference (XCI)
    // from active neighbors onto probes.  This predicts the GSNR a new
    // channel would experience before it is provisioned.
    double probeBaudRate = (n > 0) ? bauds[0] : 32e9;
    double probePower = (n > 0) ? signals[0] : 1e-3; // realistic launch power
    double probeSlotWidth = std::ceil((1.0 + rollOff) * probeBaudRate / ITU_SLOT_STEP) * ITU_SLOT_STEP;

    std::vector<double> probeFreqs;
    if (toggles.probeChannelsEnabled && elementStates) {
        // Compute stride from probe spacing: place one probe every N slots.
        // Default probeSpacing=50 GHz with 12.5 GHz slots → stride=4.
        int probeStride = std::max(1, static_cast<int>(
                                          std::round(toggles.probeSpacing / ITU_SLOT_STEP)));
        probeFreqs = generateGridAlignedProbes(
            toggles.onsGridMinFreqHz, ITU_SLOT_STEP,
            toggles.probeFMin, toggles.probeFMax,
            freqs, slotWidths, probeStride);
    }

    size_t nTotal = n; // active channels only

    // Sort active channels by frequency, so the index map stays valid after GNPy own sort.
    std::vector<size_t> sortIdx(nTotal);
    std::iota(sortIdx.begin(), sortIdx.end(), 0);
    std::sort(sortIdx.begin(), sortIdx.end(),
              [&freqs](size_t a, size_t b) { return freqs[a] < freqs[b]; });

    std::vector<double> sFreqs(nTotal), sSigs(nTotal), sBauds(nTotal), sOsnrs(nTotal);
    std::vector<double> sAse(nTotal), sNli(nTotal), sCd(nTotal), sPmd(nTotal);
    std::vector<double> sSlotWidths(nTotal);
    for (size_t i = 0; i < nTotal; i++) {
        size_t j = sortIdx[i];
        sFreqs[i] = freqs[j];
        sSigs[i] = signals[j];
        sBauds[i] = bauds[j];
        sOsnrs[i] = osnrs[j];
        sAse[i] = aseVec[j];
        sNli[i] = nliVec[j];
        sCd[i] = cdVec[j];
        sPmd[i] = pmdVec[j];
        sSlotWidths[i] = slotWidths[j];
    }

    // Build reverse map: for each original active index, find its sorted position
    std::vector<size_t> activeToSorted(n);
    for (size_t i = 0; i < nTotal; i++) {
        activeToSorted[sortIdx[i]] = i;
    }

    // GNPy's EDFA interpol_params crashes with a single channel.
    // With probes enabled we always have >=2 channels, so padding is
    // only needed when probes are disabled AND there is 1 active channel.
    bool addedPadding = false;
    if (nTotal == 1) {
        double padSpacing = sSlotWidths[0] + ITU_SLOT_STEP;
        // Stay inside the amplifier/fiber frequency interval: pad below the
        // active channel when padding above would leave the band.  GNPy sorts
        // the SI by frequency internally, so the padding channel must be
        // inserted at the position it will end up in, and the active channel's
        // sorted index shifted accordingly.
        bool padAbove = (sFreqs[0] + padSpacing <= toggles.probeFMax);
        double padFreq = padAbove ? sFreqs[0] + padSpacing
                                  : sFreqs[0] - padSpacing;
        size_t at = padAbove ? 1 : 0;
        double padBaud = sBauds[0];
        double padOsnr = sOsnrs[0];
        double padSlotWidth = sSlotWidths[0]; // match active channel's slot width
        sFreqs.insert(sFreqs.begin() + at, padFreq);
        sSigs.insert(sSigs.begin() + at, 1e-30); // ~-270 dBm: negligible
        sBauds.insert(sBauds.begin() + at, padBaud);
        sOsnrs.insert(sOsnrs.begin() + at, padOsnr);
        sAse.insert(sAse.begin() + at, 0.0);
        sNli.insert(sNli.begin() + at, 0.0);
        sCd.insert(sCd.begin() + at, 0.0);
        sPmd.insert(sPmd.begin() + at, 0.0);
        sSlotWidths.insert(sSlotWidths.begin() + at, padSlotWidth);
        if (!padAbove)
            activeToSorted[0] = 1;
        addedPadding = true;
    }

    // Debug: log channel frequencies and slot widths
    EV_INFO << "QoT_update: SI creation for span, " << sFreqs.size() << " channels"
            << " (" << n << " active)"
            << ", slotWidths=[";
    for (size_t i = 0; i < sFreqs.size() && i < 5; i++) {
        if (i > 0)
            EV_INFO << ", ";
        EV_INFO << sSlotWidths[i] / 1e9 << "GHz";
    }
    if (sFreqs.size() > 5)
        EV_INFO << "...";
    EV_INFO << "], freqs=[";
    for (size_t i = 0; i < sFreqs.size(); i++) {
        if (i > 0)
            EV_INFO << ", ";
        EV_INFO << sFreqs[i] / 1e12 << " THz (sig=" << sSigs[i] << " W)";
    }
    EV_INFO << "]" << std::endl;

    // Create SI with per-channel slot widths (sorted, active channels only),
    // restoring each channel's cumulative signal/ASE/NLI carried from
    // previous spans.
    py::object si = bridge.createArbitrarySIFromState(sFreqs, sSigs, sAse, sNli,
                                                       sBauds, sOsnrs, rollOff,
                                                       sSlotWidths, sCd, sPmd);

    // Use representative reference power for building GNPy elements
    double refPowerDbm = 0.0;
    if (signals[0] > 0)
        refPowerDbm = 10.0 * std::log10(signals[0] * 1000.0); // W → dBm

    // GNPy handles power mode natively during edfa(si) propagation.
    // The EDFA's gain_target is set from the element descriptor (gainTarget or
    // effectiveGain from prior optimization). GNPy's interpol_params() then
    // applies saturation clamp based on actual channel loading.
    // After propagation, extractEdfaState() reads back the actual operating state.
    const std::vector<QoTElementDesc> *activeElements = &span.internalElements;

    // Phase 1: Propagate active channels through each element (with NLI).
    // Probes are propagated separately in Phase 2 below (NLI-aware, with XCI).
    int siTotalCount = addedPadding ? (int)(nTotal + 1) : (int)nTotal;
    for (size_t elemIdx = 0; elemIdx < activeElements->size(); elemIdx++) {
        const auto &elemDesc = (*activeElements)[elemIdx];
        py::object elem; // GNPy element (kept for EDFA state extraction)

        if (elemDesc.type == "Edfa" && !toggles.aseEnabled) {
            // Skip EDFA entirely when ASE is disabled:
            // just apply gain as a power multiplier without noise
            double gain = (elemDesc.effectiveGain > 0) ? elemDesc.effectiveGain : elemDesc.gainTarget;
            double gainLinear = std::pow(10.0, gain / 10.0);
            py::object sig_arr = si.attr("signal");
            py::module_ np = py::module_::import("numpy");
            si.attr("signal") = np.attr("multiply")(sig_arr, gainLinear);
        } else {
            elem = buildGnpyElement(elemDesc, toggles, refPowerDbm);
            si = elem(si);
        }

        // After EDFA propagation: extract actual operating state from GNPy
        if (elemDesc.type == "Edfa" && !elem.is_none()) {
            double configuredGain = elemDesc.gainTarget;
            auto edfaState = bridge.extractEdfaState(elem, configuredGain, elemDesc.deltaP);

            // Write back to span's mutable element descriptor
            span.internalElements[elemIdx].effectiveGain = edfaState.effectiveGainDb;
            span.internalElements[elemIdx].outVoa = edfaState.outVoaDb;
            span.internalElements[elemIdx].deltaP = edfaState.deltaPDb;

            // Detect saturation
            if (edfaState.saturated) {
                double reduction = configuredGain - edfaState.effectiveGainDb;
                EV_WARN << "[GNPy SATURATION] EDFA '" << elemDesc.uid
                        << "': gain clamped " << configuredGain
                        << " → " << edfaState.effectiveGainDb << " dB"
                        << " (-" << reduction << " dB)"
                        << ", Pin=" << edfaState.pinDb << " dBm"
                        << ", Pout=" << edfaState.poutDb << " dBm"
                        << ", nch=" << edfaState.nch << std::endl;

                if (saturationEvents) {
                    EdfaSaturationEvent evt;
                    evt.uid = elemDesc.uid;
                    evt.spanKey = span.srcNode + "->" + span.dstNode;
                    evt.gainTargetDb = configuredGain;
                    evt.effectiveGainDb = edfaState.effectiveGainDb;
                    evt.gainReductionDb = reduction;
                    evt.pinDb = edfaState.pinDb;
                    evt.poutDb = edfaState.poutDb;
                    evt.nch = edfaState.nch;
                    saturationEvents->push_back(evt);
                }
            }
        }

        // Capture per-element SI state (if requested)
        if (elementStates) {
            std::vector<double> eSig, eAse, eNli, eCd, ePmd;
            bridge.extractSIState(si, siTotalCount, eSig, eAse, eNli, eCd, ePmd);

            auto &slotMap = (*elementStates)[elemDesc.uid];

            // Active channels: map sorted position back to original index.
            // Key by demandId so each demand gets its own entry at shared elements.
            for (size_t i = 0; i < n; i++) {
                size_t spos = activeToSorted[i];
                ChannelState cs = channels[i]; // copy current channel metadata
                cs.signalW = eSig[spos];
                cs.aseW = eAse[spos];
                cs.nliW = eNli[spos];
                cs.cdSM = toggles.cdEnabled ? eCd[spos] : 0.0;
                cs.pmdS = toggles.pmdEnabled ? ePmd[spos] : 0.0;
                slotMap[cs.demandId] = cs;
            }

            if (elementTypes) {
                (*elementTypes)[elemDesc.uid] = elemDesc.type;
            }
        }
    }

    // Extract updated active channel states (map sorted positions back)
    {
        std::vector<double> sigOut, aseOut, nliOut, cdOut, pmdOut;
        bridge.extractSIState(si, siTotalCount, sigOut, aseOut, nliOut, cdOut, pmdOut);

        for (size_t i = 0; i < n; i++) {
            size_t spos = activeToSorted[i];
            channels[i].signalW = sigOut[spos];
            channels[i].aseW = aseOut[spos];
            channels[i].nliW = nliOut[spos];
            channels[i].cdSM = toggles.cdEnabled ? cdOut[spos] : 0.0;
            channels[i].pmdS = toggles.pmdEnabled ? pmdOut[spos] : 0.0;
        }
    }

    // --- Phase 2: Probe NLI-aware pass ---
    // Probes model hypothetical channels at empty spectrum positions with
    // realistic power and baud rate.  The GN model computes XCI from active
    // neighbors onto probes, predicting the GSNR a new channel would see.
    // Active channels are included so the NLI integral and EDFA loading
    // are physically accurate.  Only probe states are stored; active channel
    // states come from Phase 1.
    if (!probeFreqs.empty() && elementStates) {
        try {
            size_t nProbe = probeFreqs.size();
            size_t nPT = n + nProbe;

            // Build combined arrays: active (span entry state) + probes
            std::vector<double> pFreqs(nPT), pSigs(nPT), pBauds(nPT), pOsnrs(nPT);
            std::vector<double> pAse(nPT), pNli(nPT), pCd(nPT), pPmd(nPT);
            std::vector<double> pSw(nPT);
            for (size_t i = 0; i < n; i++) {
                pFreqs[i] = channels[i].frequencyHz;
                pSigs[i] = channels[i].signalW;
                pBauds[i] = channels[i].baudRate;
                pOsnrs[i] = toggles.transceiverNoiseEnabled ? channels[i].txOsnr : 100.0;
                pAse[i] = channels[i].aseW;
                pNli[i] = channels[i].nliW;
                pCd[i] = toggles.cdEnabled ? channels[i].cdSM : 0.0;
                pPmd[i] = toggles.pmdEnabled ? channels[i].pmdS : 0.0;
                pSw[i] = channels[i].slotWidthHz;
            }
            for (size_t p = 0; p < nProbe; p++) {
                pFreqs[n + p] = probeFreqs[p];
                pSigs[n + p] = probePower;     // realistic launch power for XCI
                pBauds[n + p] = probeBaudRate; // match active channel baud rate
                pOsnrs[n + p] = (n > 0) ? osnrs[0] : 100.0;
                pAse[n + p] = 0.0;
                pNli[n + p] = 0.0;
                pCd[n + p] = 0.0;
                pPmd[n + p] = 0.0;
                pSw[n + p] = probeSlotWidth; // signal-appropriate slot width
            }

            // Sort by frequency
            std::vector<size_t> pSortIdx(nPT);
            std::iota(pSortIdx.begin(), pSortIdx.end(), 0);
            std::sort(pSortIdx.begin(), pSortIdx.end(),
                      [&pFreqs](size_t a, size_t b) { return pFreqs[a] < pFreqs[b]; });

            std::vector<double> psFreqs(nPT), psSigs(nPT), psBauds(nPT), psOsnrs(nPT);
            std::vector<double> psAse(nPT), psNli(nPT), psCd(nPT), psPmd(nPT);
            std::vector<double> psSw(nPT);
            for (size_t i = 0; i < nPT; i++) {
                size_t j = pSortIdx[i];
                psFreqs[i] = pFreqs[j];
                psSigs[i] = pSigs[j];
                psBauds[i] = pBauds[j];
                psOsnrs[i] = pOsnrs[j];
                psAse[i] = pAse[j];
                psNli[i] = pNli[j];
                psCd[i] = pCd[j];
                psPmd[i] = pPmd[j];
                psSw[i] = pSw[j];
            }

            // Build probe index reverse map
            std::vector<size_t> pProbeToSorted(nProbe);
            for (size_t i = 0; i < nPT; i++) {
                if (pSortIdx[i] >= n)
                    pProbeToSorted[pSortIdx[i] - n] = i;
            }

            py::object pSI = bridge.createArbitrarySIFromState(psFreqs, psSigs, psAse, psNli,
                                                               psBauds, psOsnrs, rollOff, psSw,
                                                               psCd, psPmd);
            int pSICount = (int)nPT;

            // Propagate through each element with full NLI computation.
            // The GN model computes XCI from active channels onto probes,
            // giving the predicted NLI for hypothetical new channels.
            for (size_t elemIdx = 0; elemIdx < activeElements->size(); elemIdx++) {
                const auto &elemDesc = (*activeElements)[elemIdx];

                if (elemDesc.type == "Edfa" && !toggles.aseEnabled) {
                    double gain = (elemDesc.effectiveGain > 0) ? elemDesc.effectiveGain : elemDesc.gainTarget;
                    double gainLinear = std::pow(10.0, gain / 10.0);
                    py::object sig_arr = pSI.attr("signal");
                    py::module_ np = py::module_::import("numpy");
                    pSI.attr("signal") = np.attr("multiply")(sig_arr, gainLinear);
                } else {
                    py::object pElem = buildGnpyElement(elemDesc, toggles, refPowerDbm);
                    pSI = pElem(pSI);
                }

                // Store probe channel states at this element
                std::vector<double> peSig, peAse, peNli, peCd, pePmd;
                bridge.extractSIState(pSI, pSICount, peSig, peAse, peNli, peCd, pePmd);

                auto &slotMap = (*elementStates)[elemDesc.uid];
                for (size_t p = 0; p < nProbe; p++) {
                    size_t spos = pProbeToSorted[p];
                    ChannelState cs;
                    cs.slotIndex = -(int)(p + 1);
                    cs.frequencyHz = probeFreqs[p];
                    cs.signalW = peSig[spos];
                    cs.aseW = peAse[spos];
                    cs.nliW = peNli[spos]; // XCI from active neighbors
                    cs.cdSM = peCd[spos];
                    cs.pmdS = pePmd[spos];
                    cs.demandId = -1; // PROBE MARKER
                    cs.baudRate = probeBaudRate;
                    cs.txOsnr = (n > 0) ? osnrs[0] : 100.0;
                    cs.slotWidthHz = probeSlotWidth;
                    slotMap[cs.slotIndex] = cs;
                }
            }

            EV_INFO << "QoT_update: Phase 2 probe pass — " << nProbe
                    << " probes (NLI-aware, XCI from " << n
                    << " active channels) through span ("
                    << activeElements->size() << " elements)" << std::endl;
        } catch (const py::error_already_set &e) {
            EV_WARN << "QoT_update: probe pass failed (active results unaffected): "
                    << e.what() << std::endl;
        }
    }
}

// ---------------------------------------------------------------------------
// processRoadmNode — Route channels through a ROADM/OXC
// ---------------------------------------------------------------------------

void QoTEngine::processRoadmNode(const std::string &nodeUid,
                                 NetworkQoTState &networkState,
                                 const GnpyFeatureToggles &toggles)
{
    auto nodeIt = networkState.nodeStates.find(nodeUid);
    if (nodeIt == networkState.nodeStates.end())
        return;
    NodeQoTState &nodeState = nodeIt->second;

    if (nodeState.nodeType != "Roadm")
        return; // Only process ROADM/OXC nodes

    GnpyBridge &bridge = GnpyBridge::getInstance();
    py::object watt2dbm = bridge.utilsMod().attr("watt2dbm");

    // For each active lightpath passing through this node, determine:
    // - from_degree (input side), to_degree (output side), path_type
    // Then route channels from input to output with ROADM impairments.

    // Collect routing info: for each demand at this node, find from/to degrees
    struct RouteInfo {
        int demandId;
        std::string fromDegree;
        std::string toDegree;
        std::string pathType; // "add", "drop", "express"
        double txPowerDbm;
    };
    std::vector<RouteInfo> routes;

    for (const auto &[demandId, lp] : networkState.activeLightpaths) {
        // Find this ROADM node in the lightpath's element chain
        for (size_t i = 0; i < lp.elements.size(); i++) {
            if (lp.elements[i].uid != nodeUid)
                continue;
            if (lp.elements[i].type != "Roadm")
                continue;

            RouteInfo ri;
            ri.demandId = demandId;
            ri.txPowerDbm = lp.txPowerDbm;

            ri.fromDegree = (i > 0) ? lp.elements[i - 1].uid : "";
            ri.toDegree = (i + 1 < lp.elements.size()) ? lp.elements[i + 1].uid : "";
            ri.pathType = lp.elements[i].roadmPathType;

            routes.push_back(ri);
            break;
        }
    }

    if (routes.empty())
        return;

    if (!toggles.roadmImpairmentEnabled) {
        // Skip ROADM impairments: just copy input channels to output
        for (const auto &ri : routes) {
            auto inIt = nodeState.inputChannels.find(ri.fromDegree);
            if (inIt == nodeState.inputChannels.end()) {
                // "add" channels: initialize from transmitter
                continue;
            }
            for (const auto &[slot, ch] : inIt->second) {
                if (ch.demandId == ri.demandId) {
                    nodeState.outputChannels[ri.toDegree][slot] = ch;
                }
            }
        }
        return;
    }

    // Group routes by (fromDegree, toDegree) for batch ROADM processing
    struct RoadmGroup {
        std::string fromDegree, toDegree, pathType;
        double refPowerDbm;
        std::vector<ChannelState> channels;
    };
    std::map<std::string, RoadmGroup> groups; // "from->to" → group

    for (const auto &ri : routes) {
        std::string groupKey = ri.fromDegree + "->" + ri.toDegree;
        if (groups.find(groupKey) == groups.end()) {
            RoadmGroup g;
            g.fromDegree = ri.fromDegree;
            g.toDegree = ri.toDegree;
            g.pathType = ri.pathType;
            g.refPowerDbm = ri.txPowerDbm;
            groups[groupKey] = g;
        }

        // Collect channels for this demand at this input degree
        auto inIt = nodeState.inputChannels.find(ri.fromDegree);
        if (inIt != nodeState.inputChannels.end()) {
            for (const auto &[slot, ch] : inIt->second) {
                if (ch.demandId == ri.demandId) {
                    groups[groupKey].channels.push_back(ch);
                }
            }
        }
    }

    // Process each ROADM group
    for (auto &[groupKey, group] : groups) {
        if (group.channels.empty())
            continue;

        size_t n = group.channels.size();

        // Reference input power for GNPy's ref_pch_in_dbm must reflect the
        // channels' ACTUAL total power arriving at this node (signal + ASE
        // + NLI), not the lightpath's original launch power (group.refPowerDbm
        // as set from ri.txPowerDbm above) or signal power alone.
        double totalPchW = group.channels[0].signalW + group.channels[0].aseW + group.channels[0].nliW;
        group.refPowerDbm = watt2dbm(totalPchW).cast<double>();

        // Build the ROADM element
        QoTElementDesc roadmDesc;
        roadmDesc.type = "Roadm";
        roadmDesc.uid = nodeUid;
        // Node parameters (catalog entry, target power) are the same in every
        // lightpath's element chain: take them from the first one through this node
        bool found = false;
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            for (const auto &elem : lp.elements) {
                if (elem.uid == nodeUid && elem.type == "Roadm") {
                    roadmDesc.typeVariety = elem.typeVariety;
                    roadmDesc.targetPchOut = elem.targetPchOut;
                    roadmDesc.dropPchOut = elem.dropPchOut;
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }

        py::object roadm = buildGnpyElement(roadmDesc, toggles, group.refPowerDbm);

        // Set up ROADM paths
        roadm.attr("set_roadm_paths")(
            py::arg("from_degree") = group.fromDegree,
            py::arg("to_degree") = group.toDegree,
            py::arg("path_type") = group.pathType);
        py::object refDict = roadm.attr("ref_pch_in_dbm");
        refDict[py::str(group.fromDegree)] = group.refPowerDbm;

        // Build SI from channel states
        std::vector<double> freqs(n), sigs(n), bauds(n), osnrs(n);
        std::vector<double> aseVec(n), nliVec(n), cdVec(n), pmdVec(n);
        std::vector<double> swVec(n);

        for (size_t i = 0; i < n; i++) {
            freqs[i] = group.channels[i].frequencyHz;
            sigs[i] = group.channels[i].signalW;
            bauds[i] = group.channels[i].baudRate;
            // tx_osnr is modeled as explicit ASE in aseW (injected at the source).
            // The SI's tx_osnr field is inert: no element reads it only request.py's
            // update_snr(), which is not used by the engine.
            // Pass it as infinite for clarity.
            osnrs[i] = 100.0;
            aseVec[i] = group.channels[i].aseW;
            nliVec[i] = group.channels[i].nliW;
            cdVec[i] = group.channels[i].cdSM;
            pmdVec[i] = group.channels[i].pmdS;
            swVec[i] = group.channels[i].slotWidthHz;
        }

        double roadmRollOff = 0.15;

        // Restore the channels' cumulative signal/ASE/NLI state (carried
        // from upstream spans) into the SI seen by the ROADM. See
        // GnpyBridge::createArbitrarySIFromState() for why this can't go
        // through GNPy's incremental add_ase()/add_nli() API.
        py::object si = bridge.createArbitrarySIFromState(freqs, sigs, aseVec, nliVec,
                                                           bauds, osnrs, roadmRollOff,
                                                           swVec, cdVec, pmdVec);

        // Propagate through ROADM
        setDropPower(roadm, roadmDesc, group.pathType, group.toDegree);
        si = roadm(si, py::arg("degree") = group.toDegree,
                   py::arg("from_degree") = group.fromDegree);

        // Extract updated states
        std::vector<double> sigOut, aseOut, nliOut, cdOut, pmdOut;
        bridge.extractSIState(si, (int)n, sigOut, aseOut, nliOut, cdOut, pmdOut);

        // Store in output channels
        for (size_t i = 0; i < n; i++) {
            ChannelState &ch = group.channels[i];
            ch.signalW = sigOut[i];
            ch.aseW = aseOut[i];
            ch.nliW = nliOut[i];
            ch.cdSM = cdOut[i];
            ch.pmdS = pmdOut[i];
            nodeState.outputChannels[group.toDegree][ch.slotIndex] = ch;
        }

        // --- Probe channels at ROADM nodes ---
        // Merge probe channels with active channels into a combined SI,
        // propagate through ROADM, and store probe results including NLI.
        // Probes inherit accumulated noise from the upstream span's last element.
        if (toggles.probeChannelsEnabled) {
            try {
                double ITU_SLOT_STEP = toggles.gridSlotWidthHz;
                double rProbeBaudRate = (n > 0) ? bauds[0] : 32e9;
                double rProbePower = (n > 0) ? sigs[0] : 1e-3;
                double rProbeSlotWidth = std::ceil((1.0 + roadmRollOff) * rProbeBaudRate / ITU_SLOT_STEP) * ITU_SLOT_STEP;
                int rProbeStride = std::max(1, static_cast<int>(
                                                   std::round(toggles.probeSpacing / ITU_SLOT_STEP)));
                std::vector<double> rProbeFreqs = generateGridAlignedProbes(
                    toggles.onsGridMinFreqHz, ITU_SLOT_STEP,
                    toggles.probeFMin, toggles.probeFMax,
                    freqs, swVec, rProbeStride);

                // Find upstream span's last element to inherit probe noise state
                std::string upstreamLastElem;
                for (const auto &[key, sp] : networkState.spans) {
                    if (sp.dstNode == nodeUid && sp.dstDegree == group.fromDegree) {
                        if (!sp.internalElements.empty())
                            upstreamLastElem = sp.internalElements.back().uid;
                        break;
                    }
                }
                // Build lookup: freq → (ase, nli, cd, pmd) from upstream element probes
                std::map<double, std::tuple<double, double, double, double>> upstreamProbes;
                if (!upstreamLastElem.empty()) {
                    auto eit = networkState.elementStates.find(upstreamLastElem);
                    if (eit != networkState.elementStates.end()) {
                        for (const auto &[slot, cs] : eit->second) {
                            if (slot < 0) // negative slot = probe marker
                                upstreamProbes[cs.frequencyHz] = {cs.aseW, cs.nliW, cs.cdSM, cs.pmdS};
                        }
                    }
                }

                if (!rProbeFreqs.empty()) {
                    size_t nRP = rProbeFreqs.size();
                    size_t nRT = n + nRP;

                    // Build combined arrays: active (pre-ROADM state) + probes
                    std::vector<double> rFreqs(nRT), rSigs(nRT), rBauds(nRT), rOsnrs(nRT);
                    std::vector<double> rAse(nRT), rNli(nRT), rCd(nRT), rPmd(nRT);
                    std::vector<double> rSw(nRT);
                    for (size_t i = 0; i < n; i++) {
                        rFreqs[i] = freqs[i];
                        rSigs[i] = sigs[i];
                        rBauds[i] = bauds[i];
                        rOsnrs[i] = osnrs[i];
                        rAse[i] = aseVec[i];
                        rNli[i] = nliVec[i];
                        rCd[i] = cdVec[i];
                        rPmd[i] = pmdVec[i];
                        rSw[i] = swVec[i];
                    }
                    for (size_t p = 0; p < nRP; p++) {
                        rFreqs[n + p] = rProbeFreqs[p];
                        rSigs[n + p] = rProbePower;     // realistic power for XCI
                        rBauds[n + p] = rProbeBaudRate; // match active baud rate
                        rOsnrs[n + p] = (n > 0) ? osnrs[0] : 100.0;
                        rSw[n + p] = rProbeSlotWidth;
                        // Inherit noise from upstream span's probe at same frequency
                        double pFreq = rProbeFreqs[p];
                        auto uit = upstreamProbes.lower_bound(pFreq - 1e6);
                        if (uit != upstreamProbes.end() && std::abs(uit->first - pFreq) < 1e6) {
                            auto &[uAse, uNli, uCd, uPmd] = uit->second;
                            rAse[n + p] = uAse;
                            rNli[n + p] = uNli;
                            rCd[n + p] = uCd;
                            rPmd[n + p] = uPmd;
                        } else {
                            rAse[n + p] = rNli[n + p] = rCd[n + p] = rPmd[n + p] = 0.0;
                        }
                    }

                    // Sort by frequency
                    std::vector<size_t> rSortIdx(nRT);
                    std::iota(rSortIdx.begin(), rSortIdx.end(), 0);
                    std::sort(rSortIdx.begin(), rSortIdx.end(),
                              [&rFreqs](size_t a, size_t b) { return rFreqs[a] < rFreqs[b]; });

                    std::vector<double> rsFreqs(nRT), rsSigs(nRT), rsBauds(nRT), rsOsnrs(nRT);
                    std::vector<double> rsAse(nRT), rsNli(nRT), rsCd(nRT), rsPmd(nRT);
                    std::vector<double> rsSw(nRT);
                    for (size_t i = 0; i < nRT; i++) {
                        size_t j = rSortIdx[i];
                        rsFreqs[i] = rFreqs[j];
                        rsSigs[i] = rSigs[j];
                        rsBauds[i] = rBauds[j];
                        rsOsnrs[i] = rOsnrs[j];
                        rsAse[i] = rAse[j];
                        rsNli[i] = rNli[j];
                        rsCd[i] = rCd[j];
                        rsPmd[i] = rPmd[j];
                        rsSw[i] = rSw[j];
                    }

                    // Build probe index map
                    std::vector<size_t> rProbeToSorted(nRP);
                    for (size_t i = 0; i < nRT; i++) {
                        if (rSortIdx[i] >= n)
                            rProbeToSorted[rSortIdx[i] - n] = i;
                    }

                    // Build fresh ROADM and propagate combined SI
                    py::object roadm2 = buildGnpyElement(roadmDesc, toggles, group.refPowerDbm);
                    roadm2.attr("set_roadm_paths")(
                        py::arg("from_degree") = group.fromDegree,
                        py::arg("to_degree") = group.toDegree,
                        py::arg("path_type") = group.pathType);
                    py::object refDict2 = roadm2.attr("ref_pch_in_dbm");
                    refDict2[py::str(group.fromDegree)] = group.refPowerDbm;

                    py::object si2 = bridge.createArbitrarySIFromState(rsFreqs, rsSigs, rsAse, rsNli,
                                                                       rsBauds, rsOsnrs, roadmRollOff,
                                                                       rsSw, rsCd, rsPmd);

                    setDropPower(roadm2, roadmDesc, group.pathType, group.toDegree);
                    si2 = roadm2(si2, py::arg("degree") = group.toDegree,
                                 py::arg("from_degree") = group.fromDegree);

                    // Extract probe results only
                    std::vector<double> reSig, reAse, reNli, reCd, rePmd;
                    bridge.extractSIState(si2, (int)nRT, reSig, reAse, reNli, reCd, rePmd);

                    auto &nodeSlotMap = networkState.elementStates[nodeUid];
                    for (size_t p = 0; p < nRP; p++) {
                        size_t spos = rProbeToSorted[p];
                        ChannelState cs;
                        cs.slotIndex = -(int)(p + 1);
                        cs.frequencyHz = rProbeFreqs[p];
                        cs.signalW = reSig[spos];
                        cs.aseW = reAse[spos];
                        cs.nliW = reNli[spos];
                        cs.cdSM = reCd[spos];
                        cs.pmdS = rePmd[spos];
                        cs.demandId = -1;
                        cs.baudRate = rProbeBaudRate;
                        cs.txOsnr = (n > 0) ? osnrs[0] : 100.0;
                        cs.slotWidthHz = rProbeSlotWidth;
                        nodeSlotMap[cs.slotIndex] = cs;
                    }

                    EV_INFO << "QoT_update: ROADM '" << nodeUid << "' probe pass: "
                            << nRP << " probes with " << n << " active channels"
                            << std::endl;
                }
            } catch (const py::error_already_set &e) {
                EV_WARN << "QoT_update: ROADM '" << nodeUid
                        << "' probe pass failed (active results unaffected): "
                        << e.what() << std::endl;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// extractLightpathMetrics — Collect per-element metrics for each lightpath
// ---------------------------------------------------------------------------

void QoTEngine::extractLightpathMetrics(NetworkQoTState &networkState, const GnpyFeatureToggles &toggles)
{
    GnpyBridge &bridge = GnpyBridge::getInstance();
    py::module_ &utils = bridge.utilsMod();
    py::object watt2dbm = utils.attr("watt2dbm");

    for (auto &[demandId, lp] : networkState.activeLightpaths) {
        // Save previous feasibility for degradation detection
        lp.previouslyFeasible = lp.feasible;
        lp.perElementMetrics.clear();

        // Walk the element chain and find this demand's channel state at each element.
        // For switching nodes (Transceiver, Roadm) use nodeStates; for internal
        // elements (Fiber, Edfa) use elementStates populated by propagateSpan().
        // elementStates is keyed by demandId (not slotIndex).
        int primarySlot = lp.assignedSlots.empty() ? 0 : lp.assignedSlots[0];
        double lastFrequencyHz = 0;

        for (size_t i = 0; i < lp.elements.size(); i++) {
            const auto &elem = lp.elements[i];
            bool isSwitchNode = (elem.type == "Transceiver" || elem.type == "Roadm");

            const ChannelState *chState = nullptr;

            if (isSwitchNode) {
                // Find channel state at this node
                auto nodeIt = networkState.nodeStates.find(elem.uid);
                if (nodeIt != networkState.nodeStates.end()) {
                    const NodeQoTState &ns = nodeIt->second;

                    // Check output channels first (after ROADM processing), then input
                    for (const auto &[degree, slots] : ns.outputChannels) {
                        auto slotIt = slots.find(primarySlot);
                        if (slotIt != slots.end() && slotIt->second.demandId == demandId) {
                            chState = &slotIt->second;
                            break;
                        }
                    }
                    if (!chState) {
                        for (const auto &[degree, slots] : ns.inputChannels) {
                            auto slotIt = slots.find(primarySlot);
                            if (slotIt != slots.end() && slotIt->second.demandId == demandId) {
                                chState = &slotIt->second;
                                break;
                            }
                        }
                    }
                }
            } else {
                // Fiber/Edfa: look up elementStates (keyed by demandId)
                auto elemIt = networkState.elementStates.find(elem.uid);
                if (elemIt != networkState.elementStates.end()) {
                    auto demIt = elemIt->second.find(demandId);
                    if (demIt != elemIt->second.end()) {
                        chState = &demIt->second;
                    }
                }
            }

            if (!chState)
                continue;
            lastFrequencyHz = chState->frequencyHz;

            ElementQoTMetrics m;
            m.uid = elem.uid;
            m.type = elem.type;
            m.signal_dbm = (chState->signalW > 0) ? watt2dbm(chState->signalW).cast<double>() : -99.0;
            m.ase_dbm = (chState->aseW > 0) ? watt2dbm(chState->aseW).cast<double>() : -99.0;
            m.nli_dbm = (chState->nliW > 0) ? watt2dbm(chState->nliW).cast<double>() : -99.0;
            m.gsnr_db = chState->gsnrDb();
            m.osnr_db = chState->osnrDb();
            m.cd_ps_nm = chState->cdPsNm();
            m.pmd_ps = chState->pmdPs();
            m.gain_db = elem.effectiveGain;
            m.out_voa_db = elem.outVoa;

            lp.perElementMetrics.push_back(m);
        }

        // Final metrics from last element. tx_osnr is already ASE injected at the
        // source; the ROADM paths' roadm-osnr is applied here, at the receiver.
        if (!lp.perElementMetrics.empty()) {
            const auto &last = lp.perElementMetrics.back();
            std::vector<double> penaltiesDb;
            if (toggles.roadmImpairmentEnabled && lastFrequencyHz > 0)
                for (const auto &elem : lp.elements)
                    if (elem.type == "Roadm")
                        penaltiesDb.push_back(roadmOsnrDb(elem, lastFrequencyHz));
            lp.finalGsnrDb = addSnrPenalties(last.gsnr_db, lp.baudRate, penaltiesDb);
            lp.finalOsnrDb = addSnrPenalties(last.osnr_db, lp.baudRate, penaltiesDb);
        } else {
            lp.finalGsnrDb = -99.0;
            lp.finalOsnrDb = -99.0;
        }

        lp.feasible = judgeFeasible(lp.operationalMode, lp.finalGsnrDb, lp.baudRate, lp.perElementMetrics, lp.modeQoT);

        EV_INFO << "QoT_update: lightpath " << demandId
                << " (" << lp.src << "→" << lp.dst << ")"
                << " GSNR=" << lp.finalGsnrDb << " dB"
                << (" (" + lp.operationalMode + ": OSNR "
                    + std::to_string(lp.modeQoT.osnr01nmDb) + " dB/0.1nm, required "
                    + std::to_string(lp.modeQoT.requiredOsnrDb) + " dB, CD/PMD penalty "
                    + std::to_string(lp.modeQoT.penaltyDb) + " dB, RX " + std::to_string(rxPowerDbm(lp)) + " dBm)")
                << " → " << (lp.feasible ? "FEASIBLE" : "INFEASIBLE") << std::endl;
    }
}

// =====================================================================
// Developer-Friendly QoT API
// =====================================================================

// ---------------------------------------------------------------------------
// registerLightpath — Wrapper around NetworkQoTState::registerLightpath
// ---------------------------------------------------------------------------

void QoTEngine::registerLightpath(NetworkQoTState &networkState,
                                  int demandId,
                                  const ActiveLightpath &lightpath)
{
    networkState.registerLightpath(demandId, lightpath);
    EV_INFO << "QoTEngine: registered lightpath " << demandId
            << " (" << lightpath.src << " → " << lightpath.dst
            << ", " << lightpath.assignedSlots.size() << " slots)" << std::endl;
}

// ---------------------------------------------------------------------------
// removeLightpath — Wrapper around NetworkQoTState::removeLightpath
// ---------------------------------------------------------------------------

void QoTEngine::removeLightpath(NetworkQoTState &networkState,
                                int demandId)
{
    networkState.removeLightpath(demandId);
    EV_INFO << "QoTEngine: removed lightpath " << demandId << std::endl;
}

// ---------------------------------------------------------------------------
// optimizeNetworkAmplifiers — Compute power-mode gains for all EDFAs
// ---------------------------------------------------------------------------

std::vector<EdfaOptimizationInfo> QoTEngine::optimizeNetworkAmplifiers(
    NetworkQoTState &networkState,
    const GnpyFeatureToggles &toggles)
{
    std::vector<EdfaOptimizationInfo> changes;

    // Get topological span order
    std::vector<std::string> spanOrder = topologicalSortSpans(networkState);

    for (const auto &key : spanOrder) {
        auto spanIt = networkState.spans.find(key);
        if (spanIt == networkState.spans.end())
            continue;
        SpanInfo &span = spanIt->second;

        if (span.activeDemandIds.empty())
            continue;

        // Compute reference power from the first active lightpath on this span
        double refPowerDbm = 0.0;
        int numChannels = (int)span.activeDemandIds.size();
        for (int demId : span.activeDemandIds) {
            auto lpIt = networkState.activeLightpaths.find(demId);
            if (lpIt != networkState.activeLightpaths.end()) {
                refPowerDbm = lpIt->second.txPowerDbm;
                break;
            }
        }

        // Make a mutable copy of the span's internal elements
        std::vector<QoTElementDesc> optimizedElements = span.internalElements;

        // A ROADM at the span source launches at its equalized power, not the reference
        double sourceOffsetDb = 0.0;
        if (toggles.powerEqualizationEnabled) {
            for (int demId : span.activeDemandIds) {
                auto lpIt = networkState.activeLightpaths.find(demId);
                if (lpIt == networkState.activeLightpaths.end())
                    continue;
                for (const auto &elem : lpIt->second.elements)
                    if (elem.type == "Roadm" && elem.uid == span.srcNode)
                        sourceOffsetDb = roadmTargetPchOutDbm(elem) - refPowerDbm;
                break;
            }
        }

        // Apply power-mode gain computation
        computePowerModeGains(optimizedElements, refPowerDbm, numChannels, toggles, sourceOffsetDb);

        // Record changes and write back to span
        for (size_t i = 0; i < optimizedElements.size(); i++) {
            if (optimizedElements[i].type != "Edfa")
                continue;

            const auto &orig = span.internalElements[i];
            const auto &opt = optimizedElements[i];

            EdfaOptimizationInfo info;
            info.uid = opt.uid;
            info.spanKey = key;
            info.originalGainDb = orig.gainTarget;
            info.optimizedGainDb = opt.effectiveGain;
            info.optimizedDeltaPDb = opt.deltaP;
            info.optimizedOutVoaDb = opt.outVoa;
            changes.push_back(info);

            // Write optimized values back to the span descriptor
            span.internalElements[i].effectiveGain = opt.effectiveGain;
            span.internalElements[i].outVoa = opt.outVoa;
            span.internalElements[i].deltaP = opt.deltaP;

            EV_INFO << "QoTEngine [optimize]: EDFA '" << info.uid
                    << "' on " << key
                    << ": gain " << info.originalGainDb
                    << " → " << info.optimizedGainDb << " dB"
                    << ", VOA=" << info.optimizedOutVoaDb << " dB"
                    << std::endl;
        }
    }

    EV_INFO << "QoTEngine: optimized " << changes.size()
            << " EDFAs across " << spanOrder.size() << " spans" << std::endl;

    return changes;
}

// ---------------------------------------------------------------------------
// AGC convergence helpers
// ---------------------------------------------------------------------------

std::map<std::string, double> QoTEngine::captureEdfaGains(
    const NetworkQoTState &state) const
{
    std::map<std::string, double> gains;
    for (const auto &[spanKey, span] : state.spans) {
        for (const auto &elem : span.internalElements) {
            if (elem.type == "Edfa") {
                double gain = (elem.effectiveGain > 0) ? elem.effectiveGain : elem.gainTarget;
                gains[elem.uid] = gain;
            }
        }
    }
    return gains;
}

double QoTEngine::computeMaxGainChange(
    const std::map<std::string, double> &prev,
    const std::map<std::string, double> &curr) const
{
    double maxChange = 0.0;
    for (const auto &[uid, currGain] : curr) {
        auto it = prev.find(uid);
        if (it != prev.end()) {
            double change = std::abs(currGain - it->second);
            if (change > maxChange)
                maxChange = change;
        }
    }
    return maxChange;
}

// ---------------------------------------------------------------------------
// evaluateLightpathQoT — Main developer entry point
// ---------------------------------------------------------------------------

EvaluateLightpathResult QoTEngine::evaluateLightpathQoT(
    NetworkQoTState &networkState,
    const GnpyFeatureToggles &toggles)
{
    EvaluateLightpathResult result;

    // NF-optimized AGC implies power mode (gain computation from span loss)
    bool doPowerMode = toggles.powerMode || toggles.nfOptimizedAgc;
    result.amplifiersOptimized = doPowerMode;

    // Initial gain setup (open-loop from span loss formula)
    if (doPowerMode) {
        result.edfaChanges = optimizeNetworkAmplifiers(networkState, toggles);
    }

    // Iterative AGC convergence loop.
    // In power mode, propagation may change EDFA effective gains (saturation,
    // loading effects).  Re-propagate until gains stabilize or max iterations.
    // In constant-gain mode (powerMode=false), a single pass suffices.
    int maxIter = doPowerMode ? toggles.agcMaxIterations : 1;

    // Fast toggles for intermediate AGC iterations: disable NLI (negligible
    // impact on gain computation, ~10-100x speedup), use GN model as fallback,
    // and skip probe channels (1e-30 W power doesn't affect gain).
    // The final iteration always uses the full accurate model for correct GSNR.
    GnpyFeatureToggles fastToggles = toggles;
    fastToggles.nliEnabled = false;
    fastToggles.nliMethod = "gn_model_analytic";
    fastToggles.probeChannelsEnabled = false;

    // Feasibility before this evaluation: each AGC pass overwrites previouslyFeasible, and the
    // fast passes judge without NLI
    std::map<int, bool> feasibleBefore;
    for (const auto &[demandId, lp] : networkState.activeLightpaths)
        feasibleBefore[demandId] = lp.feasible;

    for (int iter = 0; iter < maxIter; iter++) {
        bool isFinalIteration = (iter == maxIter - 1);
        const GnpyFeatureToggles &iterToggles = isFinalIteration ? toggles : fastToggles;

        // Snapshot EDFA gains before propagation
        auto prevGains = captureEdfaGains(networkState);

        // Propagate all lightpaths through network
        result.networkResult = QoT_update(networkState, iterToggles);
        result.saturationEvents = result.networkResult.saturationEvents;

        // Check convergence: propagateSpan() wrote back actual gains
        auto currGains = captureEdfaGains(networkState);
        double maxChange = computeMaxGainChange(prevGains, currGains);

        result.agcIterations = iter + 1;
        result.agcMaxGainChangeDb = maxChange;

        EV << "[AGC] Iteration " << (iter + 1) << "/" << maxIter
           << (isFinalIteration ? " (full model)" : " (fast, NLI off)")
           << ": max gain change = " << maxChange << " dB";
        if (!result.saturationEvents.empty())
            EV << " (" << result.saturationEvents.size() << " saturated)";
        EV << "\n";

        if (maxChange < toggles.agcConvergenceDb) {
            if (!isFinalIteration) {
                // Converged early — still need one final pass with the full model
                EV << "[AGC] Gains converged, running final pass with full model\n";
                result.networkResult = QoT_update(networkState, toggles);
                result.saturationEvents = result.networkResult.saturationEvents;
                result.agcIterations = iter + 2;
            }
            EV << "[AGC] Converged after " << result.agcIterations << " iteration(s)\n";
            break;
        }
    }

    // Degraded and improved over the whole evaluation, from the final (full-model) pass
    QoTUpdateResult &net = result.networkResult;
    net.degradedIds.clear();
    net.improvedIds.clear();
    for (auto &[demandId, lp] : networkState.activeLightpaths) {
        auto before = feasibleBefore.find(demandId);
        lp.previouslyFeasible = before != feasibleBefore.end() && before->second;
        if (lp.previouslyFeasible && !lp.feasible)
            net.degradedIds.push_back(demandId);
        else if (!lp.previouslyFeasible && lp.feasible)
            net.improvedIds.push_back(demandId);
    }

    return result;
}

// ---------------------------------------------------------------------------
// QoT_update — Main entry point for network-wide re-evaluation
// ---------------------------------------------------------------------------

QoTUpdateResult QoTEngine::QoT_update(NetworkQoTState &networkState,
                                      const GnpyFeatureToggles &toggles)
{
    QoTUpdateResult result;
    result.totalLightpaths = networkState.activeLightpaths.size();

    if (result.totalLightpaths == 0) {
        result.success = true;
        return result;
    }

    GnpyBridge &bridge = GnpyBridge::getInstance();
    if (!bridge.isInitialized()) {
        EV_ERROR << "QoT_update: GnpyBridge not initialized!" << std::endl;
        return result;
    }

    py::gil_scoped_acquire gil;

    try {
        py::module_ &utils = bridge.utilsMod();
        py::object dbm2watt = utils.attr("dbm2watt");

        EV_INFO << "QoT_update: re-evaluating " << result.totalLightpaths
                << " active lightpaths across " << networkState.spans.size()
                << " spans" << std::endl;

        // Step 1: Clear all channel states (will be rebuilt during propagation)
        for (auto &[uid, ns] : networkState.nodeStates) {
            ns.inputChannels.clear();
            ns.outputChannels.clear();
        }
        networkState.elementStates.clear();
        networkState.elementTypes.clear();

        // Step 2: Initialize channel states at source transceivers
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            if (lp.elements.empty())
                continue;

            const auto &srcElem = lp.elements.front();
            if (srcElem.type != "Transceiver")
                continue;

            double txPowerW = dbm2watt(lp.txPowerDbm).cast<double>();

            // Determine the output degree (next element's UID)
            std::string outDegree = (lp.elements.size() > 1) ? lp.elements[1].uid : "";

            // Each lightpath is ONE GNPy channel at the center of its assigned spectrum.
            // Slot indices map to the ONS grid starting at onsGridMinFreqHz (191.6 THz).
            // Slot n center = onsGridMinFreqHz + (n + 0.5) * gridSlotWidth.
            double slotWidthHz = toggles.gridSlotWidthHz;
            int minSlot = *std::min_element(lp.assignedSlots.begin(), lp.assignedSlots.end());
            int maxSlot = *std::max_element(lp.assignedSlots.begin(), lp.assignedSlots.end());
            double channelCenter = toggles.onsGridMinFreqHz + ((minSlot + maxSlot) / 2.0 + 0.5) * slotWidthHz;

            // Use minSlot as the canonical slot index for this channel.
            // Slot width for GNPy = actual signal spectral width, rounded up to
            // the flexi-grid granularity.  This is the minimum spectral occupancy
            // determined by baud rate and roll-off (transceiver capabilities),
            // NOT the full allocated spectrum block (which may be wider due to
            // RSA granularity).  Using the allocated block would inflate the
            // spacing requirement and cause SpectrumErrors for adjacent channels.
            int numSlots = (int)lp.assignedSlots.size();
            double allocatedBW = numSlots * slotWidthHz;
            // Cap baud rate to fit within the allocated bandwidth.
            // Low-rate demands (e.g. 12.5 Gbps / 1 slot) can't use the full
            // 32 GBaud symbol rate — their spectral occupancy is limited by
            // the allocated spectrum block.
            double effectiveBaudRate = std::min(lp.baudRate,
                                                allocatedBW / (1.0 + lp.rollOff));
            // Slot width = signal spectral occupancy rounded to flexi-grid.
            // Must use effectiveBaudRate (not lp.baudRate) so that narrow
            // demands don't claim more spectrum than they were allocated.
            double perChannelSlotWidth = std::ceil((1.0 + lp.rollOff) * effectiveBaudRate / slotWidthHz) * slotWidthHz;

            ChannelState ch;
            ch.slotIndex = minSlot;
            ch.frequencyHz = channelCenter;
            ch.signalW = txPowerW;
            ch.nliW = 0.0;
            ch.cdSM = 0.0;
            ch.pmdS = 0.0;
            ch.demandId = demandId;
            ch.baudRate = effectiveBaudRate;
            ch.txOsnr = lp.txOsnr;
            ch.slotWidthHz = perChannelSlotWidth;

            // Inject the transponder's back-to-back noise (tx_osnr) as an ASE
            // floor at the source, so it rides through the data plane like any
            // other noise.  This is physically equivalent to GNPy's destination
            // snr_sum() (noise powers add; tx-noise sees the same gain/loss as
            // the signal), so the final lightpath GSNR/OSNR is identical, but
            // every element now reports a tx-inclusive, monotonically degrading
            // SNR instead of GNPy's internal tx-free si.ase.  tx_osnr is
            // referenced to 12.5 GHz; convert to the channel's own bandwidth.
            if (toggles.transceiverNoiseEnabled) {
                double snrAddedAtBw = ch.txOsnr - 10.0 * std::log10(ch.baudRate / 12.5e9);
                ch.aseW = ch.signalW * std::pow(10.0, -snrAddedAtBw / 10.0);
            } else {
                ch.aseW = 0.0;
            }

            networkState.nodeStates[srcElem.uid].outputChannels[outDegree][minSlot] = ch;

            // Also record in elementStates for element-level tracking (keyed by demandId)
            networkState.elementStates[srcElem.uid][demandId] = ch;
            networkState.elementTypes[srcElem.uid] = "Transceiver";
        }

        // Step 2.5: Transfer add channels from Transceivers to adjacent ROADMs.
        // In ROADM topologies, element chain is Transceiver → ROADM → Fiber → ...
        // There is no physical span between a Transceiver and its local ROADM
        // (they are co-located), so we transfer channels directly and process
        // the ROADM's "add" path before span propagation begins.
        std::set<std::string> sourceRoadms;
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            if (lp.elements.size() < 2)
                continue;
            const auto &first = lp.elements[0];
            const auto &second = lp.elements[1];

            if (first.type == "Transceiver" && second.type == "Roadm") {
                // Transfer channels from Transceiver output to ROADM input
                auto srcOutIt = networkState.nodeStates.find(first.uid);
                if (srcOutIt == networkState.nodeStates.end())
                    continue;
                auto degreeIt = srcOutIt->second.outputChannels.find(second.uid);
                if (degreeIt == srcOutIt->second.outputChannels.end())
                    continue;

                for (const auto &[slot, ch] : degreeIt->second) {
                    networkState.nodeStates[second.uid].inputChannels[first.uid][slot] = ch;
                }
                sourceRoadms.insert(second.uid);

                EV_INFO << "QoT_update: transferred add channel from "
                        << first.uid << " to ROADM " << second.uid << std::endl;
            }
        }

        // Process source ROADMs so add channels are routed to output degrees
        for (const auto &roadmUid : sourceRoadms) {
            processRoadmNode(roadmUid, networkState, toggles);

            // Record ROADM output in elementStates (keyed by demandId)
            auto roadmIt = networkState.nodeStates.find(roadmUid);
            if (roadmIt != networkState.nodeStates.end()) {
                for (const auto &[degree, slots] : roadmIt->second.outputChannels) {
                    for (const auto &[slot, ch] : slots) {
                        networkState.elementStates[roadmUid][ch.demandId] = ch;
                    }
                }
                networkState.elementTypes[roadmUid] = "Roadm";
            }
        }

        // Step 2.9: Configure NLI method and Raman from toggles
        bridge.setSimParams(toggles.nliMethod, toggles.ramanEnabled);

        // Step 3: Topological sort of spans
        std::vector<std::string> spanOrder = topologicalSortSpans(networkState);

        EV_INFO << "QoT_update: propagation order (" << spanOrder.size() << " spans):";
        for (const auto &key : spanOrder) {
            EV_INFO << " " << key;
        }
        EV_INFO << std::endl;

        // Step 4: Propagate through spans in topological order.
        //
        // Bidirectional traffic creates cycles in the span dependency graph
        // (roadm A → roadm B carries forward demands; roadm B → roadm A carries
        // their reverse pairs). The topological sort breaks cycles by appending
        // stuck spans in arbitrary order, which can leave a span trying to read
        // from a Roadm whose outputs haven't been routed yet. We handle this by
        // (a) calling processRoadmNode after every span ending at a Roadm so
        // outputs are kept fresh as inputs arrive, and (b) iterating the loop
        // until no new channels are produced. The number of iterations needed
        // is bounded by the longest lightpath's roadm-hop count.
        size_t maxIters = 1;
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            size_t roadmHops = 0;
            for (const auto &elem : lp.elements)
                if (elem.type == "Roadm")
                    roadmHops++;
            if (roadmHops + 1 > maxIters)
                maxIters = roadmHops + 1;
        }

        for (size_t iter = 0; iter < maxIters; iter++) {
            bool anyProgress = false;

            for (const auto &spanKey : spanOrder) {
                auto spanIt = networkState.spans.find(spanKey);
                if (spanIt == networkState.spans.end())
                    continue;
                SpanInfo &span = spanIt->second;

                auto srcNodeIt = networkState.nodeStates.find(span.srcNode);
                if (srcNodeIt == networkState.nodeStates.end())
                    continue;

                auto outIt = srcNodeIt->second.outputChannels.find(span.srcDegree);
                if (outIt == srcNodeIt->second.outputChannels.end())
                    continue;

                std::vector<ChannelState> channels;
                for (const auto &[slot, ch] : outIt->second) {
                    channels.push_back(ch);
                }

                if (channels.empty())
                    continue;

                std::sort(channels.begin(), channels.end(),
                          [](const ChannelState &a, const ChannelState &b) {
                              return a.frequencyHz < b.frequencyHz;
                          });

                if (iter == 0) {
                    EV_INFO << "QoT_update: propagating " << channels.size()
                            << " channels through span " << spanKey << std::endl;
                }

                propagateSpan(span, channels, toggles,
                              &networkState.elementStates, &networkState.elementTypes,
                              &result.saturationEvents);
                anyProgress = true;

                auto &dstNode = networkState.nodeStates[span.dstNode];
                for (const auto &ch : channels) {
                    dstNode.inputChannels[span.dstDegree][ch.slotIndex] = ch;
                }

                if (dstNode.nodeType == "Transceiver") {
                    for (const auto &ch : channels) {
                        networkState.elementStates[span.dstNode][ch.demandId] = ch;
                    }
                    networkState.elementTypes[span.dstNode] = "Transceiver";
                } else if (dstNode.nodeType == "Roadm") {
                    // Route whatever inputs are present now. Idempotent: later
                    // spans can re-trigger this with more inputs available.
                    processRoadmNode(span.dstNode, networkState, toggles);

                    for (const auto &[degree, slots] : dstNode.outputChannels) {
                        for (const auto &[slot, ch] : slots) {
                            networkState.elementStates[span.dstNode][ch.demandId] = ch;
                        }
                    }
                    networkState.elementTypes[span.dstNode] = "Roadm";
                }
            }

            if (!anyProgress)
                break;
        }

        // Step 4.5: Transfer drop channels from destination ROADMs to Transceivers.
        // Mirror of Step 2.5: the last ROADM drops channels toward a co-located
        // Transceiver with no physical span between them.
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            if (lp.elements.size() < 2)
                continue;
            const auto &last = lp.elements.back();
            const auto &secondLast = lp.elements[lp.elements.size() - 2];

            if (last.type == "Transceiver" && secondLast.type == "Roadm") {
                auto roadmIt = networkState.nodeStates.find(secondLast.uid);
                if (roadmIt == networkState.nodeStates.end())
                    continue;
                auto outIt = roadmIt->second.outputChannels.find(last.uid);
                if (outIt == roadmIt->second.outputChannels.end())
                    continue;

                for (const auto &[slot, ch] : outIt->second) {
                    networkState.nodeStates[last.uid].inputChannels[secondLast.uid][slot] = ch;
                    // Record destination Transceiver in elementStates (keyed by demandId)
                    networkState.elementStates[last.uid][ch.demandId] = ch;
                }
                networkState.elementTypes[last.uid] = "Transceiver";

                EV_INFO << "QoT_update: transferred drop channel from ROADM "
                        << secondLast.uid << " to " << last.uid << std::endl;
            }
        }

        // Step 5: Extract per-lightpath metrics
        extractLightpathMetrics(networkState, toggles);

        // Step 6: Compile results
        result.success = true;
        for (const auto &[demandId, lp] : networkState.activeLightpaths) {
            if (lp.feasible)
                result.feasibleCount++;
            else
                result.infeasibleCount++;

            if (lp.previouslyFeasible && !lp.feasible)
                result.degradedIds.push_back(demandId);
            else if (!lp.previouslyFeasible && lp.feasible)
                result.improvedIds.push_back(demandId);
        }

        EV_INFO << "QoT_update: complete — " << result.feasibleCount << " feasible, "
                << result.infeasibleCount << " infeasible";
        if (!result.degradedIds.empty())
            EV_INFO << ", " << result.degradedIds.size() << " DEGRADED";
        if (!result.improvedIds.empty())
            EV_INFO << ", " << result.improvedIds.size() << " improved";
        EV_INFO << std::endl;

    } catch (const py::error_already_set &e) {
        EV_ERROR << "QoT_update: Python error: " << e.what() << std::endl;
        result.success = false;
    }

    return result;
}

#endif // GNPY_INTEGRATION
