#include "rsa/algorithms/RSAFilters.h"

bool RSAFilters::checkMaxHops(const CandidatePath &path, int maxHops) {
  if (maxHops <= 0)
    return true; // unlimited
  return path.hops <= maxHops;
}

bool RSAFilters::checkMaxReach(const CandidatePath &path, double maxReachKm) {
  return path.totalLengthKm <= maxReachKm;
}

bool RSAFilters::isPathSpectrallyBlocked(const CandidatePath &path) {
  for (auto *l : path.links) {
    if (l->slots.all())
      return true; // All slots occupied
  }
  return false;
}

std::bitset<NUM_SPECTRAL_SLOTS>
RSAFilters::getAvailableSlots(const CandidatePath &path) {
  if (path.links.empty())
    return std::bitset<NUM_SPECTRAL_SLOTS>();

  // Start with all 1s (all available)
  std::bitset<NUM_SPECTRAL_SLOTS> avail;
  avail.set();

  for (auto *l : path.links) {
    // l->slots: 1 means occupied, 0 means free
    // We want (NOT occupied)
    avail &= (~l->slots);
  }
  return avail;
}

bool RSAFilters::slotsFree(const std::bitset<NUM_SPECTRAL_SLOTS> &slots, int start, int count) {
  if (start < 0 || count <= 0 || start + count > NUM_SPECTRAL_SLOTS)
    return false;
  for (int j = 0; j < count; j++)
    if (!slots.test(start + j))
      return false;
  return true;
}

int RSAFilters::findContiguousSlots(
    const std::bitset<NUM_SPECTRAL_SLOTS> &slots, int slotsNeeded) {
  if (slotsNeeded <= 0)
    return -1;
  for (size_t i = 0; i + slotsNeeded <= NUM_SPECTRAL_SLOTS; i++) {
    bool ok = true;
    for (int j = 0; j < slotsNeeded; j++) {
      if (!slots.test(i + j)) {
        ok = false;
        break;
      }
    }
    if (ok)
      return i;
  }
  return -1;
}
