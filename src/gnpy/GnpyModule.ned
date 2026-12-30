//
// OMNeT Optical Network Simulator
//
// GnpyModule — Centralized GNPy physical-layer impairment simulation service.
//
// This module encapsulates all GNPy integration logic: QoT evaluation engine,
// network-wide QoT state, result storage, and observability exports.
//
// Interface:
//   QoTEvaluator → GnpyModule  (provisioning-time: register/evaluate/remove lightpaths)
//   Dataplane modules → GnpyModule  (packet-time: query power/GSNR for a demand at an element)
//
// Service module pattern: no gates, accessed via direct C++ method calls.
// Dataplane modules find this module via the global NED parameter:
//     **.gnpyModule = absPath("gnpyModule")
//

package optical_network.gnpy;

simple GnpyModule
{
    parameters:
        @display("i=block/cogwheel");
        @class(GnpyModule);

        // ── Core GNPy setup ──
        string eqptConfig = default("");           // Path to GNPy equipment JSON
        string venvSitePkgs = default("");          // Path to Python venv site-packages

        // ── Signal parameters (used for automatic RSA path evaluation) ──
        // The controller may act on GNPy results: QoT admission and gnpyDegradationPolicy. Otherwise GNPy
        // only models the deployed lightpaths, and the controller learns their QoT from the nodes' reports.
        bool gnpyAffectsRouting = default(false);

        // ── QoT update triggers ──
        bool gnpyQotUpdateOnAllocation = default(true);
        bool gnpyQotUpdateOnTeardown = default(true);

        // ── Physical impairment toggles ──
        bool gnpyNliEnabled = default(true);
        bool gnpyAseEnabled = default(true);
        bool gnpyPmdEnabled = default(true);
        bool gnpyCdEnabled = default(true);
        bool gnpyRoadmImpairmentEnabled = default(true);
        bool gnpyTransceiverNoiseEnabled = default(true);

        // ── Optimization toggles ──
        bool gnpyPowerMode = default(false);
        bool gnpyNfOptimizedAgc = default(false);
        bool gnpyPowerEqualizationEnabled = default(true);

        // ── NLI model selection ──
        string gnpyNliMethod = default("gn_model_analytic");
        bool gnpyRamanEnabled = default(false);

        // ── Degradation policy ──
        string gnpyDegradationPolicy = default("log-only");

        // ── GA optimizer ──
        bool gnpyGaOptimizer = default(false);
        int gnpyGaPopulationSize = default(10);
        int gnpyGaGenerations = default(5);
        double gnpyGaMutationRate = default(0.2);
        double gnpyGaLambdaOpEx = default(0.05);

        // ── Probe channels ──
        bool gnpyProbeChannelsEnabled = default(false);
        double gnpyProbeSpacing @unit(Hz) = default(50GHz);

        // ── AGC convergence ──
        int gnpyAgcMaxIterations = default(3);
        double gnpyAgcConvergenceDb @unit(dB) = default(0.1dB);

        // ── Output ──
        string gnpyOutputDir = default("results/qot");
}
