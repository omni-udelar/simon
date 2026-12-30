//
// OMNeT Optical Network Simulator
//

#ifndef __OPTICAL_GRID_H
#define __OPTICAL_GRID_H

#include <omnetpp.h>

using namespace omnetpp;

/**
 * @class OpticalGrid
 *
 * @brief Flexible grid spectrum representation for optical networks
 *
 * This module implements the ITU-T flexible grid specification for optical networks.
 * It provides methods to convert between:
 * - Central frequency index (n) and frequency (Hz)
 * - Slots count (m) and bandwidth (Hz)
 *
 * The grid is defined by:
 * - Center frequency (gridCenter) in THz from which the indexes are calculated
 * - Lowest and highest channel frequencies in THz
 * - Grid spacing (gridSpacing) in THz for the channel's center frequency
 * - Slot width (slotWidth) in GHz
 *
 * @see ITU-T G.694.1 "Spectral grids for WDM applications: DWDM frequency grid"
 */
class OpticalGrid : public cSimpleModule
{
  protected:
    double gridCenter;     // Center frequency of the grid (THz)
    double minEdgeFreq;  // Lowest frequency of the supported band (THz)
    double maxEdgeFreq; // Highest frequency of the supported band (THz)
    double centerFreqGranularity;    // Channel spacing granularity (THz)
    double slotWidthGranularity;      // Bandwidth slot granularity (GHz)

    virtual void initialize() override;

  public:
    /*
     * Returns the frequency in THz acording to the grid
     */
    double getFrequencyFromN(int n);

    /*
     * Returns the bandwidth in GHz acording to the grid
     */
    double getBandwidthFromM(int m);

    /*
     * Returns the central frequency (THz) for a channel block defined
     * by an absolute low-edge startSlot and total number of 12.5 GHz slots.
     * center = minEdgeFreq + (startSlot + slots / 2.0) * slotWidthGranularity
     */
    double getCentralFrequencyFromSlotBlock(int startSlot, int slots);

    /*
     * The slot block of a channel given by its centre (THz) and width (THz), as an OpenROADM
     * nmc-ctp gives it. Returns false if it is not a block of whole slots.
     */
    bool getSlotBlockFromFrequency(double centerTHz, double widthTHz, int &startSlot, int &slots);

    /*
     * A channel centre (THz) snapped to the centres slot blocks have: the frequency an
     * OpenROADM otsi gives, as getCentralFrequencyFromSlotBlock() computes it.
     */
    double snapCentralFrequency(double centerTHz);

    int getNfromFrequency(double frequency);
    int getMfromBandwidth(double bandwidth);

    double getGridCenter();
    double getGridSpacing();
    double getSlotWidth();
    double getLowestChannel();
    double getHighestChannel();
    int getTotalSlots();

    /*
     * Returns a possitive index for the central frequency, meaning that the
     * minimum frequency has index 0.
     */
    int getPossitiveIndex(int n);
};

#endif // __OPTICAL_GRID_H
