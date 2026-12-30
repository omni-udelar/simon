#pragma once
#include <vector>
#include "rsa/algorithms/PathFinder.h"
#include "common/BuildTopology.h"

class RSASelector {
public:
    struct ViableOption {
        CandidatePath path;
        int startSlot;
        int slotsUsed;
        double rateGbps = 0.0;
        std::string modulationName;
        std::string operationalMode;   ///< OpenROADM operational-mode name
    };

    /**
     * Sorts the options based on policy:
     * 1. Min Slots Used
     * 2. Min Hops
     * 3. Min Distance
     */
    static void sortOptions(std::vector<ViableOption>& options);

    /**
     * Selects the best option based on policy:
     * 1. Min Slots Used
     * 2. Min Hops
     * 3. Min Distance
     */
    static ViableOption selectBest(const std::vector<ViableOption>& options);
};
