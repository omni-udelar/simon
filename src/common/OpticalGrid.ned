//
// OMNeT Optical Network Simulator
//

package optical_network.common;

//
// This module represents the optical spectrum grid configuration to be used by
// other modules acording to ITU-T G.694.1. Used for representing both fix and
// flexible grid configuration. It is similar to the OpenROADM mc-capability-profile
// defined in the device YANG model.
//
simple OpticalGrid
{
    parameters:
        // @display();
        double gridCenter @unit(THz) = default(193.1 THz);           // Center frequency of the grid
        double minEdgeFreq @unit(THz) = default(191.6 THz);          // Lowest frequency of the supported band
        double maxEdgeFreq @unit(THz) = default(195.9 THz);         // Highest frequency of the supported band
        double centerFreqGranularity @unit(THz) = default(6.25 GHz); // Channel spacing granularity
        double slotWidthGranularity @unit(THz) = default(12.5 GHz);  // Bandwidth slot granularity
}
