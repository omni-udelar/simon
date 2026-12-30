//
// OMNeT Optical Network Simulator — GNPy Integration
//

#include "gnpy/QoTOptimizer.h"
#ifdef GNPY_INTEGRATION

#include <algorithm>
#include <cmath>

std::vector<QoTElementDesc *> QoTOptimizer::getOptimizableEdfas(NetworkQoTState &state)
{
    std::vector<QoTElementDesc *> edfas;
    for (auto &[key, span] : state.spans) {
        for (auto &elem : span.internalElements) {
            if (elem.type == "Edfa" && !elem.gainFixed) {   // a gain set on the device stays
                edfas.push_back(&elem);
            }
        }
    }
    return edfas;
}

void QoTOptimizer::applyConfiguration(const Individual &ind,
                                      const std::vector<QoTElementDesc *> &edfas)
{
    for (size_t i = 0; i < edfas.size(); ++i) {
        edfas[i]->effectiveGain = ind.gains[i];
        edfas[i]->outVoa = ind.voas[i];
    }
}

void QoTOptimizer::restoreConfiguration(const std::vector<QoTElementDesc *> &edfas,
                                        const std::vector<double> &savedGains,
                                        const std::vector<double> &savedVoas)
{
    for (size_t i = 0; i < edfas.size(); ++i) {
        edfas[i]->effectiveGain = savedGains[i];
        edfas[i]->outVoa = savedVoas[i];
    }
}

double QoTOptimizer::evaluate(Individual &ind,
                              NetworkQoTState &state,
                              QoTEngine &engine,
                              const GnpyFeatureToggles &toggles,
                              const OptimizerConfig &cfg)
{
    auto edfas = getOptimizableEdfas(state);
    if (edfas.empty())
        return 0.0;

    // 1. Save current state (gains and VOAs)
    std::vector<double> savedGains, savedVoas;
    for (auto *e : edfas) {
        savedGains.push_back(e->effectiveGain);
        savedVoas.push_back(e->outVoa);
    }

    // 2. Apply candidate
    applyConfiguration(ind, edfas);

    // 3. Propagate with AGC bypass (no gain recalculation)
    GnpyFeatureToggles tempToggles = toggles;
    tempToggles.powerMode = false;
    tempToggles.nfOptimizedAgc = false;
    // No need to modify agcMaxIterations; evaluateLightpathQoT will use maxIter = 1
    // because both powerMode and nfOptimizedAgc are false.
    auto evalResult = engine.evaluateLightpathQoT(state, tempToggles);
    const QoTUpdateResult &res = evalResult.networkResult;

    double fitness = -1e9; // large negative for failure
    if (res.success) {
        // Compute worst margin among all active lightpaths
        double worstMargin = 1e9;
        double totalGain = 0.0;
        for (const auto &[id, lp] : state.activeLightpaths) {
            double margin = lp.modeQoT.marginDb;
            if (margin < worstMargin)
                worstMargin = margin;
        }
        for (double g : ind.gains)
            totalGain += g;

        // Hard constraint: if any margin below threshold, apply heavy penalty
        if (worstMargin < cfg.minMarginTarget) {
            worstMargin -= 100.0; // severe penalty
        }

        // Objective: maximize worstMargin - lambda * totalGain
        fitness = worstMargin - cfg.lambdaOpEx * totalGain;
    }

    // 4. Restore original state
    restoreConfiguration(edfas, savedGains, savedVoas);
    ind.fitness = fitness;
    return fitness;
}

bool QoTOptimizer::optimize(NetworkQoTState &state,
                            QoTEngine &engine,
                            const GnpyFeatureToggles &toggles,
                            const OptimizerConfig &cfg)
{
    lastMaxGainChange_ = 0.0;
    auto edfas = getOptimizableEdfas(state);
    if (edfas.empty())
        return true;

    std::random_device rd;
    std::mt19937 rng(rd());
    EV << "QoTOptimizer::optimize called (" << edfas.size() << " EDFAs, pop="
       << cfg.populationSize << ", gen=" << cfg.generations << ")\n";

    // 0. Seed baseline: run the standard AGC once with real toggles so that
    //    effectiveGain/outVoa are physics-informed (span-loss comp or NF-opt).
    //    Without this, the first demand would start from effectiveGain=0.
    engine.evaluateLightpathQoT(state, toggles);

    // Re-fetch EDFA pointers (evaluateLightpathQoT may have updated spans)
    edfas = getOptimizableEdfas(state);
    if (edfas.empty())
        return true;

    // 1. Population initialization
    std::vector<Individual> population(cfg.populationSize);

    // Individual 0: baseline (AGC-seeded gains)
    for (size_t i = 0; i < edfas.size(); ++i) {
        double g = edfas[i]->effectiveGain;
        if (g <= 0)
            g = edfas[i]->gainTarget; // fallback if still unset
        population[0].gains.push_back(g);
        population[0].voas.push_back(edfas[i]->outVoa);
    }
    evaluate(population[0], state, engine, toggles, cfg);

    EV << "  Baseline (ind 0) fitness=" << population[0].fitness << "\n";

    // Fill the rest with random perturbations from baseline
    for (int p = 1; p < cfg.populationSize; ++p) {
        population[p].gains = population[0].gains; // copy baseline
        population[p].voas = population[0].voas;   // copy baseline VOAs (not zero!)
        // mutate gains
        for (size_t i = 0; i < edfas.size(); ++i) {
            std::uniform_real_distribution<double> delta(-2.0, 2.0);
            double newGain = population[p].gains[i] + delta(rng);
            newGain = std::clamp(newGain, cfg.gainMin, cfg.gainMax);
            population[p].gains[i] = newGain;
        }
        evaluate(population[p], state, engine, toggles, cfg);
    }

    // 2. Genetic algorithm loop
    for (int gen = 0; gen < cfg.generations; ++gen) {
        // Sort by fitness (descending)
        std::sort(population.begin(), population.end(),
                  [](const Individual &a, const Individual &b) {
                      return a.fitness > b.fitness;
                  });

        EV << "  Gen " << gen << ": best fitness=" << population[0].fitness
           << ", worst=" << population.back().fitness << "\n";

        // Replace the worst half with mutated copies of the best half
        int half = cfg.populationSize / 2;
        for (int p = half; p < cfg.populationSize; ++p) {
            // Select a parent from the best half
            std::uniform_int_distribution<int> parentDist(0, half - 1);
            int parentIdx = parentDist(rng);
            population[p] = population[parentIdx]; // clone

            // Mutate gains and VOAs
            for (size_t i = 0; i < edfas.size(); ++i) {
                if (std::uniform_real_distribution<double>(0, 1)(rng) < cfg.mutationRate) {
                    // mutate gain
                    std::uniform_real_distribution<double> gainDelta(-1.0, 1.0);
                    double newGain = population[p].gains[i] + gainDelta(rng);
                    newGain = std::clamp(newGain, cfg.gainMin, cfg.gainMax);
                    population[p].gains[i] = newGain;
                }
                if (std::uniform_real_distribution<double>(0, 1)(rng) < cfg.mutationRate) {
                    // mutate VOA (discrete steps)
                    std::uniform_int_distribution<int> stepChange(-2, 2);
                    int change = stepChange(rng);
                    double newVoa = population[p].voas[i] + change * cfg.voaStep;
                    if (newVoa < 0)
                        newVoa = 0.0;
                    population[p].voas[i] = newVoa;
                }
            }
            evaluate(population[p], state, engine, toggles, cfg);
        }
    }

    // 3. Select best and apply to state
    std::sort(population.begin(), population.end(),
              [](const Individual &a, const Individual &b) {
                  return a.fitness > b.fitness;
              });

    EV << "  Final best fitness=" << population[0].fitness << "\n";

    // Track max gain change between baseline (individual at init) and best
    // Baseline gains were saved as population[0]'s initial gains, but after sorting
    // population[0] may be a different individual. Use saved EDFA state instead.
    {
        std::vector<double> baselineGains;
        for (auto *e : edfas)
            baselineGains.push_back(e->effectiveGain);
        const auto &bestGains = population[0].gains;
        double maxChange = 0.0;
        for (size_t i = 0; i < edfas.size() && i < bestGains.size(); ++i) {
            double delta = std::abs(bestGains[i] - baselineGains[i]);
            if (delta > maxChange)
                maxChange = delta;
        }
        lastMaxGainChange_ = maxChange;
        EV << "  Max gain change from baseline: " << maxChange << " dB\n";
    }

    applyConfiguration(population[0], edfas);
    // Re-run one final propagation with the best configuration to get correct state
    GnpyFeatureToggles tempToggles = toggles;
    tempToggles.powerMode = false;
    tempToggles.nfOptimizedAgc = false;
    engine.evaluateLightpathQoT(state, tempToggles);

    return true;
}

#endif // GNPY_INTEGRATION
