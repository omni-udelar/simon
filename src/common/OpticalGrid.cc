//
// OMNeT Optical Network Simulator
//

#include "common/OpticalGrid.h"

#include <cmath>

Define_Module(OpticalGrid);

void OpticalGrid::initialize()
{
    gridCenter = par("gridCenter").doubleValue();
    centerFreqGranularity = par("centerFreqGranularity").doubleValue();
    slotWidthGranularity = par("slotWidthGranularity").doubleValue();

    maxEdgeFreq = par("maxEdgeFreq").doubleValue();
    minEdgeFreq = par("minEdgeFreq").doubleValue();

    EV << "OpticalGrid::initialize" << endl;
    EV << "  gridCenter: " << gridCenter << " THz" << endl;
    EV << "  centerFreqGranularity: " << centerFreqGranularity << " THz" << endl;
    EV << "  slotWidthGranularity: " << slotWidthGranularity << " THz" << endl;
    EV << "  minEdgeFreq: " << minEdgeFreq << " THz" << endl;
    EV << "  maxEdgeFreq: " << maxEdgeFreq << " THz" << endl;
}

double OpticalGrid::getFrequencyFromN(int n)
{
    return gridCenter + (n * centerFreqGranularity);
}

double OpticalGrid::getBandwidthFromM(int m)
{
    return m * slotWidthGranularity;
}

int OpticalGrid::getNfromFrequency(double frequency)
{
    return (frequency - gridCenter) / centerFreqGranularity;
}

int OpticalGrid::getMfromBandwidth(double bandwidth)
{
    return bandwidth / (slotWidthGranularity);
}

double OpticalGrid::getGridCenter()
{
    return gridCenter;
}

double OpticalGrid::getGridSpacing()
{
    return centerFreqGranularity;
}

double OpticalGrid::getSlotWidth()
{
    return slotWidthGranularity;
}

double OpticalGrid::getLowestChannel()
{
    return minEdgeFreq;
}

double OpticalGrid::getHighestChannel()
{
    return maxEdgeFreq;
}

int OpticalGrid::getTotalSlots()
{
    return (maxEdgeFreq - minEdgeFreq) / (slotWidthGranularity);
}

int OpticalGrid::getPossitiveIndex(int n)
{
    return (n + (gridCenter - minEdgeFreq) / (centerFreqGranularity));
}

double OpticalGrid::getCentralFrequencyFromSlotBlock(int startSlot, int slots)
{
    return minEdgeFreq + (startSlot + slots / 2.0) * slotWidthGranularity;
}

bool OpticalGrid::getSlotBlockFromFrequency(double centerTHz, double widthTHz, int &startSlot, int &slots)
{
    slots = (int)std::lround(widthTHz / slotWidthGranularity);
    startSlot = (int)std::lround((centerTHz - minEdgeFreq) / slotWidthGranularity - slots / 2.0);
    return slots > 0 && std::fabs(slots * slotWidthGranularity - widthTHz) < 1e-9 &&
           std::fabs(getCentralFrequencyFromSlotBlock(startSlot, slots) - centerTHz) < 1e-9;
}

double OpticalGrid::snapCentralFrequency(double centerTHz)
{
    // A block's centre lies on a half slot: startSlot + slots / 2 == halfSlots / 2
    int halfSlots = (int)std::lround(2 * (centerTHz - minEdgeFreq) / slotWidthGranularity);
    return getCentralFrequencyFromSlotBlock(0, halfSlots);
}
