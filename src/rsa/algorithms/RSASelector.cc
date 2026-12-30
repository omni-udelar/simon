#include "rsa/algorithms/RSASelector.h"
#include "rsa/algorithms/RSAFilters.h"
#include <algorithm>

RSASelector::ViableOption RSASelector::selectBest(const std::vector<ViableOption>& options)
{
    if (options.empty()) return {};

    auto comp = [](const ViableOption& a, const ViableOption& b) {
        if (a.slotsUsed != b.slotsUsed)
            return a.slotsUsed < b.slotsUsed;
        if (a.path.hops != b.path.hops)
            return a.path.hops < b.path.hops;
        return a.path.totalLengthKm < b.path.totalLengthKm;
    };

    // Return the best element according to policy
    return *std::min_element(options.begin(), options.end(), comp);
}

void RSASelector::sortOptions(std::vector<ViableOption>& options)
{
    if (options.empty()) return;

    auto comp = [](const ViableOption& a, const ViableOption& b) {
        if (a.slotsUsed != b.slotsUsed)
            return a.slotsUsed < b.slotsUsed;
        if (a.path.hops != b.path.hops)
            return a.path.hops < b.path.hops;
        return a.path.totalLengthKm < b.path.totalLengthKm;
    };

    std::sort(options.begin(), options.end(), comp);
}
