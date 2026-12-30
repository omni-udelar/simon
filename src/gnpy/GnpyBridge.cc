//
// OMNeT Optical Network Simulator — GNPy Integration
//
// GnpyBridge.cc — Implementation of the Python/GNPy bridge singleton.
//
// Lifecycle:
//   1. initialize() — starts interpreter, injects venv, imports modules, loads equipment
//   2. (QoTEngine uses the cached modules/equipment for multiple evaluations)
//   3. finalize()   — releases Python objects before OMNeT++ shutdown
//
// The scoped_interpreter is created once and never destroyed, so it outlives the
// GnpyBridge singleton (which is static).
//

#include "gnpy/GnpyBridge.h"
#ifdef GNPY_INTEGRATION

#include <omnetpp.h>
#include <pybind11/embed.h>
#include <pybind11/numpy.h>
using namespace omnetpp;

namespace py = pybind11;

// The interpreter guard must live for the entire program lifetime. It is never destroyed:
// finalizing the interpreter from a static destructor at program exit crashed (pybind11's
// internals were already gone), so the process exit tears Python down instead.
static py::scoped_interpreter *s_interpreter = nullptr;

GnpyBridge &GnpyBridge::getInstance()
{
    static GnpyBridge instance;
    return instance;
}

GnpyBridge::~GnpyBridge()
{
    finalize();
}

void GnpyBridge::initialize(const std::string &eqptJsonPath, const std::string &venvSitePkgs)
{
    if (initialized_)
        return;

    // Start embedded Python interpreter
    if (!s_interpreter) {
        s_interpreter = new py::scoped_interpreter();
    }

    py::gil_scoped_acquire gil;

    // Inject venv site-packages into sys.path.
    // Expand tilde (~) if present in venvSitePkgs.
    std::string sitePkgs = venvSitePkgs;
    if (!sitePkgs.empty() && sitePkgs[0] == '~') {
        const char *home = getenv("HOME");
        if (home) {
            sitePkgs = std::string(home) + sitePkgs.substr(1);
        }
    }

    py::module_ sys = py::module_::import("sys");
    py::list path = sys.attr("path");

    if (!sitePkgs.empty()) {
        path.attr("insert")(0, sitePkgs);
        EV << "GnpyBridge: using site-packages: " << sitePkgs << std::endl;
    }

    // Always try to include user site-packages (~/.local/lib/pythonX.Y/site-packages)
    // at the front and system site-packages at the end of sys.path.
    try {
        py::module_ site = py::module_::import("site");
        try {
            py::list dirs = site.attr("getsitepackages")();
            for (size_t i = 0; i < py::len(dirs); ++i) {
                std::string d = dirs[i].cast<std::string>();
                path.attr("append")(d);
                EV << "GnpyBridge: auto-detected site-packages: " << d << std::endl;
            }
        } catch (...) {
        }

        try {
            std::string userSite = site.attr("getusersitepackages")().cast<std::string>();
            if (!userSite.empty()) {
                path.attr("insert")(0, userSite);
                EV << "GnpyBridge: auto-detected user site-packages: " << userSite << std::endl;
            }
        } catch (...) {
        }
    } catch (...) {
        // site module calls may fail in some environments; not fatal
    }

    // Import GNPy modules and cache them for reuse by QoTEngine.
    // Importing once here avoids repeated import overhead per evaluation.
    json_io_ = py::module_::import("gnpy.tools.json_io");        // load_equipment()
    elements_ = py::module_::import("gnpy.core.elements");       // Fiber, Edfa, Roadm, Transceiver
    info_ = py::module_::import("gnpy.core.info");               // create_input_spectral_information()
    utils_ = py::module_::import("gnpy.core.utils");             // watt2dbm(), dbm2watt()
    network_ = py::module_::import("gnpy.core.network");         // (reserved)
    sci_const_ = py::module_::import("gnpy.core.science_utils"); // physical constants

    // Load equipment from JSON file
    // load_equipment() expects a file Path, so pass it directly
    py::module_ pathlib = py::module_::import("pathlib");
    py::object eqpt_path = pathlib.attr("Path")(eqptJsonPath);
    equipment_ = json_io_.attr("load_equipment")(eqpt_path);

    // Count equipment categories for verification
    int category_count = py::len(equipment_);

    EV << "GnpyBridge: GNPy initialized, equipment loaded: "
       << category_count << " categories from " << eqptJsonPath << std::endl;

    initialized_ = true;
}

// Release all cached Python objects.  This must happen while the interpreter
// is still alive.  The interpreter itself (s_interpreter) is never destroyed.
void GnpyBridge::finalize()
{
    if (!initialized_)
        return;

    // Reset Python objects to release their reference counts.
    // Order does not matter — we just need to drop all references before
    // the interpreter is torn down.
    equipment_ = py::none();
    json_io_ = py::module_();
    elements_ = py::module_();
    info_ = py::module_();
    utils_ = py::module_();
    network_ = py::module_();
    sci_const_ = py::module_();

    initialized_ = false;
}

// ---------------------------------------------------------------------------
// Equipment parameter extraction (for power mode)
// ---------------------------------------------------------------------------

GnpyBridge::SpanDesignParams GnpyBridge::getSpanDesignParams()
{
    SpanDesignParams result;

    try {
        if (equipment_.contains("Span")) {
            py::object span_cat = equipment_["Span"];
            // Span config is usually a single entry (dict-like)
            // In GNPy equipment, Span has attributes directly
            py::module_ builtins = py::module_::import("builtins");
            py::object py_vars = builtins.attr("vars");

            // Try to get the default span config
            // Equipment catalog stores Span as a dict with a "default" key
            py::object span_obj = py::none();
            if (span_cat.contains("default")) {
                span_obj = span_cat[py::str("default")];
            } else {
                // Try first entry
                py::object keys = span_cat.attr("keys")();
                for (auto key : keys) {
                    span_obj = span_cat[key];
                    break;
                }
            }

            if (!span_obj.is_none()) {
                py::dict params = py::dict(py_vars(span_obj).cast<py::dict>());
                if (params.contains("power_mode"))
                    result.powerMode = params["power_mode"].cast<bool>();
                if (params.contains("con_in"))
                    result.conIn = params["con_in"].cast<double>();
                if (params.contains("con_out"))
                    result.conOut = params["con_out"].cast<double>();
                if (params.contains("delta_power_range_db")) {
                    py::object dpr = params["delta_power_range_db"];
                    if (py::isinstance<py::list>(dpr) || py::isinstance<py::tuple>(dpr)) {
                        // Current GNPy catalogs store this as [min, max, step].
                        py::list dprList = dpr.cast<py::list>();
                        if (dprList.size() > 0) {
                            try {
                                result.deltaPowerRangeDbMin = dprList[0].cast<double>();
                            } catch (...) {
                                // Unexpected element type; use default
                            }
                        }
                    } else {
                        // Legacy/simplified catalogs may store a plain scalar.
                        try {
                            result.deltaPowerRangeDb = dpr.cast<double>();
                        } catch (...) {
                            // May be stored as some other complex type; use default
                        }
                    }
                }
                if (params.contains("max_loss")) {
                    double maxLoss = params["max_loss"].cast<double>();
                    // Use midpoint of [0, max_loss] as reference span loss
                    result.spanLossRef = maxLoss / 2.0;
                }
                if (params.contains("target_extended_gain"))
                    result.targetExtendedGain = params["target_extended_gain"].cast<double>();
            }
        }
    } catch (const py::error_already_set &e) {
        EV_WARN << "GnpyBridge: could not extract Span params: " << e.what() << std::endl;
    }

    return result;
}

GnpyBridge::EdfaPowerParams GnpyBridge::getEdfaPowerParams(const std::string &variety)
{
    EdfaPowerParams result;

    try {
        if (equipment_.contains("Edfa")) {
            py::object edfa_cat = equipment_["Edfa"];
            std::string v = variety.empty() ? "std_medium_gain" : variety;

            if (edfa_cat.contains(v)) {
                py::module_ builtins = py::module_::import("builtins");
                py::object py_vars = builtins.attr("vars");
                py::dict params = py::dict(py_vars(edfa_cat[py::str(v)]).cast<py::dict>());

                if (params.contains("p_max"))
                    result.pMax = params["p_max"].cast<double>();
                if (params.contains("gain_flatmax"))
                    result.gainFlatmax = params["gain_flatmax"].cast<double>();
                if (params.contains("gain_min"))
                    result.gainMin = params["gain_min"].cast<double>();
            }
        }
    } catch (const py::error_already_set &e) {
        EV_WARN << "GnpyBridge: could not extract Edfa params for variety '"
                << variety << "': " << e.what() << std::endl;
    }

    return result;
}

// ---------------------------------------------------------------------------
// SimParams configuration (NLI method + Raman)
// ---------------------------------------------------------------------------

void GnpyBridge::setSimParams(const std::string &nliMethod, bool ramanEnabled)
{
    py::module_ params = py::module_::import("gnpy.core.parameters");
    py::object SimParams = params.attr("SimParams");

    py::dict nliParams;
    nliParams["method"] = nliMethod;

    py::dict ramanParams;
    ramanParams["flag"] = ramanEnabled;

    py::dict simDict;
    simDict["nli_params"] = nliParams;
    simDict["raman_params"] = ramanParams;

    SimParams.attr("set_params")(simDict);

    EV << "GnpyBridge: SimParams set — nli_method=" << nliMethod
       << ", raman=" << (ramanEnabled ? "true" : "false") << std::endl;
}

// ---------------------------------------------------------------------------
// Multi-channel SI management (for network-wide QoT_update)
// ---------------------------------------------------------------------------

py::object GnpyBridge::createArbitrarySI(
    const std::vector<double> &frequencies,
    const std::vector<double> &signalW,
    const std::vector<double> &baudRates,
    const std::vector<double> &txOsnrs,
    double rollOff,
    double slotWidth)
{
    size_t n = frequencies.size();

    py::array_t<double> freq_arr(n);
    py::array_t<double> sig_arr(n);
    py::array_t<double> baud_arr(n);
    py::array_t<double> osnr_arr(n);

    auto freq_buf = freq_arr.mutable_unchecked<1>();
    auto sig_buf = sig_arr.mutable_unchecked<1>();
    auto baud_buf = baud_arr.mutable_unchecked<1>();
    auto osnr_buf = osnr_arr.mutable_unchecked<1>();

    for (size_t i = 0; i < n; i++) {
        freq_buf(i) = frequencies[i];
        sig_buf(i) = signalW[i];
        baud_buf(i) = baudRates[i];
        osnr_buf(i) = txOsnrs[i];
    }

    // create_arbitrary_spectral_information(frequency, pch, baud_rate, tx_osnr, slot_width, roll_off)
    // pch = per-channel power in Watts (sets signal power)
    // slot_width = per-channel slot width in Hz (must be >= baud_rate / (1+roll_off))
    py::object si = info_.attr("create_arbitrary_spectral_information")(
        py::arg("frequency") = freq_arr,
        py::arg("pch") = sig_arr,
        py::arg("baud_rate") = baud_arr,
        py::arg("tx_osnr") = osnr_arr,
        py::arg("slot_width") = slotWidth,
        py::arg("roll_off") = rollOff);

    return si;
}

py::object GnpyBridge::createArbitrarySI(
    const std::vector<double> &frequencies,
    const std::vector<double> &signalW,
    const std::vector<double> &baudRates,
    const std::vector<double> &txOsnrs,
    double rollOff,
    const std::vector<double> &slotWidths)
{
    size_t n = frequencies.size();

    py::array_t<double> freq_arr(n);
    py::array_t<double> sig_arr(n);
    py::array_t<double> baud_arr(n);
    py::array_t<double> osnr_arr(n);
    py::array_t<double> sw_arr(n);

    auto freq_buf = freq_arr.mutable_unchecked<1>();
    auto sig_buf = sig_arr.mutable_unchecked<1>();
    auto baud_buf = baud_arr.mutable_unchecked<1>();
    auto osnr_buf = osnr_arr.mutable_unchecked<1>();
    auto sw_buf = sw_arr.mutable_unchecked<1>();

    for (size_t i = 0; i < n; i++) {
        freq_buf(i) = frequencies[i];
        sig_buf(i) = signalW[i];
        baud_buf(i) = baudRates[i];
        osnr_buf(i) = txOsnrs[i];
        sw_buf(i) = slotWidths[i];
    }

    py::object si = info_.attr("create_arbitrary_spectral_information")(
        py::arg("frequency") = freq_arr,
        py::arg("pch") = sig_arr,
        py::arg("baud_rate") = baud_arr,
        py::arg("tx_osnr") = osnr_arr,
        py::arg("slot_width") = sw_arr,
        py::arg("roll_off") = rollOff);

    return si;
}

py::object GnpyBridge::createArbitrarySIFromState(
    const std::vector<double> &frequencies,
    const std::vector<double> &signalW,
    const std::vector<double> &aseW,
    const std::vector<double> &nliW,
    const std::vector<double> &baudRates,
    const std::vector<double> &txOsnrs,
    double rollOff,
    const std::vector<double> &slotWidths,
    const std::vector<double> &cdSM,
    const std::vector<double> &pmdS)
{
    size_t n = frequencies.size();

    std::vector<double> pch(n);
    for (size_t i = 0; i < n; i++) {
        pch[i] = signalW[i] + aseW[i] + nliW[i];
    }

    py::object si = createArbitrarySI(frequencies, pch, baudRates, txOsnrs,
                                      rollOff, slotWidths);

    py::array_t<double> signalRatio(n), aseRatio(n), nliRatio(n);
    auto sr = signalRatio.mutable_unchecked<1>();
    auto ar = aseRatio.mutable_unchecked<1>();
    auto nr = nliRatio.mutable_unchecked<1>();
    for (size_t i = 0; i < n; i++) {
        sr(i) = (pch[i] > 0) ? signalW[i] / pch[i] : 1.0;
        ar(i) = (pch[i] > 0) ? aseW[i] / pch[i] : 0.0;
        nr(i) = (pch[i] > 0) ? nliW[i] / pch[i] : 0.0;
    }
    si.attr("_signal_ratio") = signalRatio;
    si.attr("_ase_ratio") = aseRatio;
    si.attr("_nli_ratio") = nliRatio;

    py::array_t<double> cdArr(n), pmdArr(n);
    auto cdb = cdArr.mutable_unchecked<1>();
    auto pmdb = pmdArr.mutable_unchecked<1>();
    for (size_t i = 0; i < n; i++) {
        cdb(i) = cdSM[i];
        pmdb(i) = pmdS[i];
    }
    si.attr("_chromatic_dispersion") = cdArr;
    si.attr("_pmd") = pmdArr;

    return si;
}

void GnpyBridge::extractSIState(const py::object &si, int numChannels,
                                std::vector<double> &signalW,
                                std::vector<double> &aseW,
                                std::vector<double> &nliW,
                                std::vector<double> &cdSM,
                                std::vector<double> &pmdS)
{
    signalW.resize(numChannels);
    aseW.resize(numChannels);
    nliW.resize(numChannels);
    cdSM.resize(numChannels);
    pmdS.resize(numChannels);

    py::object signal_arr = si.attr("signal");
    py::object ase_arr = si.attr("ase");
    py::object nli_arr = si.attr("nli");
    py::object cd_arr = si.attr("chromatic_dispersion");
    py::object pmd_arr = si.attr("pmd");

    for (int i = 0; i < numChannels; i++) {
        signalW[i] = signal_arr.attr("__getitem__")(i).cast<double>();
        aseW[i] = ase_arr.attr("__getitem__")(i).cast<double>();
        nliW[i] = nli_arr.attr("__getitem__")(i).cast<double>();
        cdSM[i] = cd_arr.attr("__getitem__")(i).cast<double>();
        pmdS[i] = pmd_arr.attr("__getitem__")(i).cast<double>();
    }
}

// ---------------------------------------------------------------------------
// extractEdfaState — Read EDFA operating state after propagation
// ---------------------------------------------------------------------------

GnpyBridge::EdfaOperatingState GnpyBridge::extractEdfaState(
    const py::object &edfaObj, double gainTargetDb, double designDeltaPDb)
{
    EdfaOperatingState state;

    // effective_gain: actual gain after saturation clamp
    py::object eg = edfaObj.attr("effective_gain");
    state.effectiveGainDb = eg.is_none() ? gainTargetDb : eg.cast<double>();

    // out_voa
    py::object ov = edfaObj.attr("out_voa");
    state.outVoaDb = ov.is_none() ? 0.0 : ov.cast<double>();

    // delta_p: GNPy leaves this None when the EDFA is driven by effective_gain
    py::object dp = edfaObj.attr("delta_p");
    state.deltaPDb = dp.is_none() ? designDeltaPDb : dp.cast<double>();

    // nch: number of channels
    py::object nch = edfaObj.attr("nch");
    state.nch = nch.is_none() ? 0 : nch.cast<int>();

    // pin_db: total input power
    py::object pin = edfaObj.attr("pin_db");
    state.pinDb = pin.is_none() ? -99.0 : pin.cast<double>();

    // pout_db: total output power
    py::object pout = edfaObj.attr("pout_db");
    state.poutDb = pout.is_none() ? -99.0 : pout.cast<double>();

    // Saturation: GNPy clamps effective_gain to min(gain_target, p_max - pin_db).
    // If effective_gain < gainTarget (with small tolerance), the EDFA is saturated.
    state.saturated = (state.effectiveGainDb < gainTargetDb - 0.01);

    return state;
}

#endif // GNPY_INTEGRATION
