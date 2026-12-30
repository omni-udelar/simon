#pragma once
#include "common/BuildTopology.h"
#include "common/NetworkState.h"
#include "rsa/Modulation.h"
#include "rsa/RSATypes.h"
#include <map>
#include <set>
#include <string>
#include <vector>

#include "rsa/algorithms/PathFinder.h"
#include "rsa/algorithms/RSAFilters.h"
#include "rsa/algorithms/RSASelector.h"

class RSA_Dijkstra
{
  public:
    /// @param targetWidthGHz  Minimum optical width each channel must occupy, in GHz.
    ///                        0 sizes channels from the operational mode's spacing alone.
    /// @param modes           Operational modes the lightpath may use (both ends support them)
    /// @param startSlot       First slot the channel must start at; -1 for first fit.
    std::vector<RSASelector::ViableOption> calculateOptions(const std::string &src,
                                                            const std::string &dst,
                                                            double rateGbps,
                                                            double targetWidthGHz,
                                                            const std::set<std::string> &modes,
                                                            int startSlot = -1);

    void setTopology(TopologyData *t) { topo = t; }

  private:
    TopologyData *topo = nullptr;
};
