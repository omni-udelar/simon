#pragma once
#include <bitset>
#include "rsa/algorithms/PathFinder.h" // For CandidatePath

class RSAFilters {
public:
    static bool checkMaxHops(const CandidatePath& path, int maxHops);
    static bool checkMaxReach(const CandidatePath& path, double maxReachKm);

    /**
     * Checks if any link in the path has 0 free slots.
     */
    static bool isPathSpectrallyBlocked(const CandidatePath& path);

    /**
     * Calculates the bitmask of slots that are free along ALL links of the path.
     * Returns 1 for free, 0 for occupied.
     */
    static std::bitset<NUM_SPECTRAL_SLOTS> getAvailableSlots(const CandidatePath& path);

    /**
     * Finds the first contiguous block of 'slotsNeeded' free slots.
     * Returns start index, or -1 if none found.
     */
    static int findContiguousSlots(const std::bitset<NUM_SPECTRAL_SLOTS>& slots, int slotsNeeded);

    /** True when slots [start, start + count) exist and are all free. */
    static bool slotsFree(const std::bitset<NUM_SPECTRAL_SLOTS>& slots, int start, int count);
};
