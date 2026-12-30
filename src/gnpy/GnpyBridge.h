//
// OMNeT Optical Network Simulator — GNPy Integration
//
// GnpyBridge.h — Singleton that manages the embedded Python interpreter and
// provides access to GNPy modules and the equipment catalog.
//
// The bridge is initialized once by QoTEvaluator at simulation startup and
// lives for the entire OMNeT++ process.  All GNPy Python interaction goes
// through this class so that module imports and the equipment catalog are
// loaded only once and reused across multiple QoTEngine evaluations.
//
// Usage:
//   GnpyBridge::getInstance().initialize(eqptJsonPath, venvSitePkgs);
//   py::module_& elems = GnpyBridge::getInstance().elementsMod();
//   ...
//   GnpyBridge::getInstance().finalize();   // in QoTEvaluator::finish()
//

#ifndef __GNPY_BRIDGE_H
#define __GNPY_BRIDGE_H

#include "oos_features.h"
#ifdef GNPY_INTEGRATION

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <string>
#include <vector>

namespace py = pybind11;

// Singleton managing the embedded CPython interpreter and cached GNPy modules.
// One interpreter per OMNeT++ process; the interpreter is started on the first
// initialize() call and destroyed at program exit (static unique_ptr).
class GnpyBridge
{
  public:
    // Return the single instance (created on first call).
    static GnpyBridge &getInstance();

    // Start Python, inject venv into sys.path, import GNPy modules,
    // and load the equipment catalog from the given JSON file.
    void initialize(const std::string &eqptJsonPath, const std::string &venvSitePkgs);

    // Release all Python objects.  Called from QoTEvaluator::finish().
    // The interpreter itself stays alive (static) until program exit.
    void finalize();

    bool isInitialized() const { return initialized_; }

    // --- Cached GNPy module references ---
    // Each accessor returns a reference to an already-imported Python module.
    // The GIL must be held by the caller when using the returned reference.

    py::module_ &jsonIoMod() { return json_io_; }    // gnpy.tools.json_io   — load_equipment()
    py::module_ &elementsMod() { return elements_; } // gnpy.core.elements   — Fiber, Edfa, Roadm, Transceiver
    py::module_ &infoMod() { return info_; }         // gnpy.core.info       — create_input_spectral_information()
    py::module_ &utilsMod() { return utils_; }       // gnpy.core.utils      — watt2dbm(), dbm2watt()
    py::module_ &networkMod() { return network_; }   // gnpy.core.network    — (reserved for future use)
    py::module_ &sciConst() { return sci_const_; }   // gnpy.core.science_utils — physical constants

    // Equipment catalog dict loaded from eqpt_config.json.
    // Keys: "Edfa", "Fiber", "Roadm", "Transceiver", "Span", "SI", "RamanFiber".
    py::object &equipment() { return equipment_; }

    // Extract Span design parameters from equipment catalog.
    // Returns defaults if Span config is not found.
    struct SpanDesignParams {
        bool powerMode = true;
        double voaMargin = 1.0;          // dB
        double voaStep = 0.5;            // dB
        double targetExtendedGain = 2.5; // dB
        double spanLossRef = 20.0;       // dB — reference span loss for delta_p optimization
        double powerSlope = 0.3;         // delta_p per dB of span loss deviation
        double deltaPowerRangeDb = 4.0;  // max |delta_p| in dB
        double conIn = 0.0;              // dB — input connector loss (Span catalog "con_in")
        double conOut = 0.0;             // dB — output connector loss (Span catalog "con_out")
        double deltaPowerRangeDbMin = 0.0; // dB — min of catalog's [min,max,step] delta_power_range_db list
    };
    SpanDesignParams getSpanDesignParams();

    // Extract EDFA power parameters for a given variety from equipment catalog.
    struct EdfaPowerParams {
        double pMax = 21.0;        // dBm (total output power limit)
        double gainFlatmax = 25.0; // dB (max flat gain)
        double gainMin = 10.0;     // dB (min gain)
    };
    EdfaPowerParams getEdfaPowerParams(const std::string &variety);

    // --- GNPy SimParams configuration ---

    // Configure the NLI computation method and Raman flag via GNPy's SimParams.
    // Must be called before any propagation to take effect.
    // nliMethod: "gn_model_analytic", "ggn_spectrally_separated", or "ggn_approx"
    void setSimParams(const std::string &nliMethod, bool ramanEnabled);

    // --- Multi-channel SI management (for network-wide QoT_update) ---

    // Create SI with per-channel individual values.
    // Wraps GNPy's create_arbitrary_spectral_information().
    // All arrays must have the same length (one entry per channel).
    py::object createArbitrarySI(
        const std::vector<double> &frequencies, // Hz per channel
        const std::vector<double> &signalW,     // Watts per channel
        const std::vector<double> &baudRates,   // Hz per channel
        const std::vector<double> &txOsnrs,     // dB per channel
        double rollOff = 0.15,
        double slotWidth = 50e9 // Hz (scalar fallback)
    );

    // Per-channel slot widths overload
    py::object createArbitrarySI(
        const std::vector<double> &frequencies,
        const std::vector<double> &signalW,
        const std::vector<double> &baudRates,
        const std::vector<double> &txOsnrs,
        double rollOff,
        const std::vector<double> &slotWidths // Hz per channel
    );

    // Build an SI representing a channel's already-accumulated cumulative
    // state (signal + ASE + NLI carried from upstream elements). Sets
    // pch = signal + ase + nli and the _signal_ratio/_ase_ratio/_nli_ratio
    // arrays directly, instead of GNPy's incremental add_ase()/add_nli(),
    // which would misinterpret cumulative totals as noise newly generated
    // at this element and can drive the signal ratio negative on
    // multi-hop paths.
    py::object createArbitrarySIFromState(
        const std::vector<double> &frequencies,
        const std::vector<double> &signalW,
        const std::vector<double> &aseW,
        const std::vector<double> &nliW,
        const std::vector<double> &baudRates,
        const std::vector<double> &txOsnrs,
        double rollOff,
        const std::vector<double> &slotWidths,
        const std::vector<double> &cdSM,
        const std::vector<double> &pmdS);

    // Extract per-channel state arrays from an SI object.
    // Reads signal, ase, nli, cd, pmd numpy arrays into C++ vectors.
    void extractSIState(const py::object &si, int numChannels,
                        std::vector<double> &signalW,
                        std::vector<double> &aseW,
                        std::vector<double> &nliW,
                        std::vector<double> &cdSM,
                        std::vector<double> &pmdS);

    // --- EDFA operating state extraction (after propagation) ---

    // Operating state read from a GNPy Edfa object after edfa(si).
    struct EdfaOperatingState {
        double effectiveGainDb = 0; // Actual gain after saturation clamp
        double outVoaDb = 0;        // Output VOA
        double deltaPDb = 0;        // Power deviation
        int nch = 0;                // Number of channels seen
        double pinDb = -99;         // Total input power (dBm)
        double poutDb = -99;        // Total output power (dBm)
        bool saturated = false;     // true if effective_gain was clamped by p_max
    };

    // Read EDFA operating state from a GNPy Edfa Python object.
    // Call AFTER edfa(si) propagation.
    // gainTargetDb is the configured gain; used to detect saturation.
    EdfaOperatingState extractEdfaState(const py::object &edfaObj, double gainTargetDb,
                                        double designDeltaPDb = 0.0);

  private:
    GnpyBridge() = default;
    ~GnpyBridge();
    GnpyBridge(const GnpyBridge &) = delete;
    GnpyBridge &operator=(const GnpyBridge &) = delete;

    bool initialized_ = false;

    // Cached Python module handles (populated in initialize())
    py::module_ json_io_ = py::module_();
    py::module_ elements_ = py::module_();
    py::module_ info_ = py::module_();
    py::module_ utils_ = py::module_();
    py::module_ network_ = py::module_();
    py::module_ sci_const_ = py::module_();

    // Equipment catalog (dict-like object with type-variety lookup)
    py::object equipment_ = py::none();
};

#endif // GNPY_INTEGRATION
#endif // __GNPY_BRIDGE_H
