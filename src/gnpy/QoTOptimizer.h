//
// OMNeT Optical Network Simulator — GNPy Integration
//
// QoTOptimizer.h — Genetic algorithm optimizer for network-wide EDFA gain/VOA.
//
// Explores EDFA gain and VOA configurations using an evolutionary strategy
// to maximize worst-case GSNR margin across all active lightpaths while
// penalizing excessive total gain (OpEx proxy).  Uses QoTEngine for
// fitness evaluation (full GNPy propagation per candidate).
//
// Called by QoTEvaluator when gnpyGaOptimizer=true, after standard AGC
// seeds the initial gain configuration.
//

#ifndef __QOT_OPTIMIZER_H
#define __QOT_OPTIMIZER_H

#include "oos_features.h"
#ifdef GNPY_INTEGRATION

#include "gnpy/NetworkQoTState.h"
#include "gnpy/QoTEngine.h"
#include <random>
#include <vector>

class QoTOptimizer
{
  public:
    // Configuration for the genetic algorithm optimizer.
    // Controls the search budget, mutation behavior, and fitness function.
    //
    // Total GNPy propagation calls per demand event:
    //   1 (baseline seed) + P (initial eval) + P/2 * G (GA loop) + 1 (final)
    //   Default: 1 + 5 + 5/2*3 + 1 = 14 calls  (vs 2-4 for standard AGC)
    struct OptimizerConfig {
        int populationSize = 5;       // Number of candidate gain/VOA configurations per generation.
                                      // Larger = more diversity but more propagation calls.
        int generations = 3;          // Number of evolutionary iterations. Each generation
                                      // replaces the worst half with mutated clones of the best
                                      // half and re-evaluates them.
        double mutationRate = 0.4;    // Per-EDFA probability of mutating gain (+/-1 dB) or
                                      // VOA (+/-2 steps) when creating a child individual.
                                      // Higher = more exploration, lower = more exploitation.
        double lambdaOpEx = 0.02;     // Weight for total-gain penalty in the fitness function:
                                      //   fitness = worstMargin - lambdaOpEx * totalGain
                                      // 0.0 = pure margin maximisation (ignore power cost).
                                      // 0.05 = 1 dB margin worth 20 dB more total gain.
        double voaStep = 0.5;         // VOA attenuation granularity [dB]. Real VOAs are
                                      // discrete devices; 0.5 dB is a typical step size.
        double minMarginTarget = 0.0; // Hard constraint: if worst margin falls below this
                                      // threshold [dB], a -100 dB penalty is applied to
                                      // fitness, steering the GA away from infeasible regions.
        double gainMin = 0.0;         // Lower bound for EDFA gain search range [dB].
        double gainMax = 30.0;        // Upper bound for EDFA gain search range [dB].
                                      // Should cover [equipment gainMin, gainFlatmax].
    };

    /**
     * Optimizes EDFA gains and VOAs across the network.
     * The state is updated in-place with the best found configuration.
     * Returns true if optimization was successful, false otherwise.
     */
    bool optimize(NetworkQoTState &state,
                  QoTEngine &engine,
                  const GnpyFeatureToggles &toggles,
                  const OptimizerConfig &cfg);

    // Convenience overload with default config
    bool optimize(NetworkQoTState &state,
                  QoTEngine &engine,
                  const GnpyFeatureToggles &toggles)
    {
        OptimizerConfig defaultCfg;
        return optimize(state, engine, toggles, defaultCfg);
    }

    // Returns the max gain change between baseline and best individual (for snapshot badge)
    double getLastMaxGainChange() const { return lastMaxGainChange_; }

  private:
    struct Individual {
        std::vector<double> gains;
        std::vector<double> voas;
        double fitness = -1e9;
    };

    double lastMaxGainChange_ = 0.0;

    // Evaluates a candidate configuration and returns its fitness.
    // The state is temporarily modified, then restored.
    double evaluate(Individual &ind,
                    NetworkQoTState &state,
                    QoTEngine &engine,
                    const GnpyFeatureToggles &toggles,
                    const OptimizerConfig &cfg);

    // Collects all adjustable EDFAs from the network spans
    std::vector<QoTElementDesc *> getOptimizableEdfas(NetworkQoTState &state);

    // Helper to apply a configuration to the state
    void applyConfiguration(const Individual &ind,
                            const std::vector<QoTElementDesc *> &edfas);

    // Restore configuration from saved baseline
    void restoreConfiguration(const std::vector<QoTElementDesc *> &edfas,
                              const std::vector<double> &savedGains,
                              const std::vector<double> &savedVoas);
};

#endif // GNPY_INTEGRATION
#endif // __QOT_OPTIMIZER_H
