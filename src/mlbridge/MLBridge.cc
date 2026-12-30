#include "MLBridge.h"
#include <omnetpp.h>
#include <pybind11/embed.h>
#include <pybind11/stl.h>
#include <iostream>
#include <climits>
#include <cstdlib>
#include <chrono>

using namespace omnetpp;
namespace py = pybind11;

namespace optical_network {
namespace ml {

// Never destroyed, like GnpyBridge's: finalizing the interpreter from a static destructor
// crashed at program exit, when pybind11's internals were already gone.
static py::scoped_interpreter *s_ml_interpreter = nullptr;

struct MLBridge::Impl {
    py::module_ module;
    py::object predict_fn;
};

MLBridge &MLBridge::getInstance()
{
    static MLBridge instance;
    return instance;
}

MLBridge::MLBridge() : pimpl_(new Impl()) {}

MLBridge::~MLBridge()
{
    finalize();
    delete pimpl_;
    pimpl_ = nullptr;
}

void MLBridge::initialize(const std::string &scriptDir,
                          const std::string &moduleName,
                          const std::string &modelPath,
                          const std::string &venvSitePkgs)
{
    if (initialized_)
        return;

    // Start embedded Python interpreter if not already started
    if (!Py_IsInitialized()) {
        s_ml_interpreter = new py::scoped_interpreter();
    }

    py::gil_scoped_acquire gil;

    try {
        py::module_ sys = py::module_::import("sys");
        py::list path = sys.attr("path");

        // 1. Inject venv site-packages if specified
        std::string sitePkgs = venvSitePkgs;
        if (!sitePkgs.empty() && sitePkgs[0] == '~') {
            const char *home = getenv("HOME");
            if (home) {
                sitePkgs = std::string(home) + sitePkgs.substr(1);
            }
        }
        if (!sitePkgs.empty()) {
            path.attr("insert")(0, sitePkgs);
            EV_INFO << "MLBridge: added venv site-packages: " << sitePkgs << std::endl;
        }

        // 2. Inject script directory to sys.path
        std::string resolvedScriptDir = scriptDir;
        if (!resolvedScriptDir.empty()) {
            char resolved[PATH_MAX];
            if (realpath(resolvedScriptDir.c_str(), resolved) != nullptr) {
                resolvedScriptDir = resolved;
            }
            path.attr("insert")(0, resolvedScriptDir);
            EV_INFO << "MLBridge: added script directory to sys.path: " << resolvedScriptDir << std::endl;
        } else {
            // Add current working directory
            path.attr("insert")(0, ".");
        }

        // 3. Import ML module (e.g. "ml_surrogate")
        std::string modToImport = moduleName.empty() ? "ml_surrogate" : moduleName;
        EV_INFO << "MLBridge: importing Python module: " << modToImport << std::endl;
        pimpl_->module = py::module_::import(modToImport.c_str());

        if (py::hasattr(pimpl_->module, "predict")) {
            pimpl_->predict_fn = pimpl_->module.attr("predict");
        } else {
            throw cRuntimeError("MLBridge: Python module '%s' does not export a 'predict' function.", modToImport.c_str());
        }

        // 4. Call load(modelPath) if load function exists and modelPath is provided
        if (!modelPath.empty()) {
            std::string resolvedModelPath = modelPath;
            char resolved[PATH_MAX];
            if (realpath(resolvedModelPath.c_str(), resolved) != nullptr) {
                resolvedModelPath = resolved;
            }

            if (py::hasattr(pimpl_->module, "load")) {
                EV_INFO << "MLBridge: loading model from: " << resolvedModelPath << std::endl;
                pimpl_->module.attr("load")(resolvedModelPath);
            }
        }

        initialized_ = true;
        EV_INFO << "MLBridge: initialized successfully." << std::endl;

    } catch (py::error_already_set &e) {
        throw cRuntimeError("MLBridge: Python error during initialization: %s", e.what());
    } catch (const std::exception &e) {
        throw cRuntimeError("MLBridge: Exception during initialization: %s", e.what());
    }
}

void MLBridge::finalize()
{
    if (!initialized_)
        return;

    if (Py_IsInitialized()) {
        py::gil_scoped_acquire gil;
        pimpl_->predict_fn = py::none();
        pimpl_->module = py::module_();
    }
    initialized_ = false;
}

double MLBridge::predictFeasibility(const CandidateFeatures &feat)
{
    if (!initialized_ || !pimpl_->predict_fn) {
        throw cRuntimeError("MLBridge::predictFeasibility called before initialization!");
    }

    py::gil_scoped_acquire gil;

    try {
        py::dict f;
        f["length_km"]         = feat.lengthKm;
        f["hops"]              = feat.hops;
        f["rate_gbps"]         = feat.rateGbps;
        f["num_slots"]         = feat.numSlots;
        f["start_slot"]        = feat.startSlot;
        f["launch_power_dbm"]  = feat.launchPowerDbm;
        f["occ_max_net"]       = feat.occMaxNet;
        f["slots_used_net"]    = feat.slotsUsedNet;
        f["modulation_format"] = feat.modulationFormat;

        py::object result = pimpl_->predict_fn(f);
        return result.cast<double>();
    } catch (py::error_already_set &e) {
        EV_ERROR << "MLBridge: Python exception during predict(): " << e.what() << std::endl;
        return 0.0; // Fail-safe: return 0.0 probability (infeasible)
    }
}

ShadowPrediction MLBridge::predictShadow(const CandidateFeatures &feat)
{
    ShadowPrediction result;
    if (!initialized_) {
        return result;
    }

    py::gil_scoped_acquire gil;

    try {
        py::dict f;
        f["length_km"]         = feat.lengthKm;
        f["hops"]              = feat.hops;
        f["rate_gbps"]         = feat.rateGbps;
        f["num_slots"]         = feat.numSlots;
        f["start_slot"]        = feat.startSlot;
        f["launch_power_dbm"]  = feat.launchPowerDbm;
        f["occ_max_net"]       = feat.occMaxNet;
        f["slots_used_net"]    = feat.slotsUsedNet;
        f["modulation_format"] = feat.modulationFormat;

        if (py::hasattr(pimpl_->module, "predict_model")) {
            py::object predict_model_fn = pimpl_->module.attr("predict_model");

            // Evaluate LogReg
            try {
                auto tStart = std::chrono::high_resolution_clock::now();
                py::object p = predict_model_fn(f, "logreg");
                auto tEnd = std::chrono::high_resolution_clock::now();
                result.logregProb = p.cast<double>();
                result.logregDurationUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
                result.hasLogreg = true;
            } catch (const std::exception &e) {
                EV_WARN << "MLBridge: could not predict logreg in shadow mode: " << e.what() << std::endl;
            }

            // Evaluate SVM
            try {
                auto tStart = std::chrono::high_resolution_clock::now();
                py::object p = predict_model_fn(f, "svm");
                auto tEnd = std::chrono::high_resolution_clock::now();
                result.svmProb = p.cast<double>();
                result.svmDurationUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
                result.hasSvm = true;
            } catch (const std::exception &e) {
                EV_WARN << "MLBridge: could not predict svm in shadow mode: " << e.what() << std::endl;
            }
        } else if (pimpl_->predict_fn) {
            auto tStart = std::chrono::high_resolution_clock::now();
            py::object p = pimpl_->predict_fn(f);
            auto tEnd = std::chrono::high_resolution_clock::now();
            result.svmProb = p.cast<double>();
            result.svmDurationUs = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
            result.hasSvm = true;
        }
    } catch (py::error_already_set &e) {
        EV_ERROR << "MLBridge: Python exception during predictShadow(): " << e.what() << std::endl;
    }

    return result;
}

} // namespace ml
} // namespace optical_network
