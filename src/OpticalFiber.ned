//
// OMNeT Optical Network Simulator
//

package optical_network;

//
// Channel representing an optical fiber where signals at
// different wavelengths can be transmitted simultaneously.
//
channel OpticalFiber extends ned.DatarateChannel
{
    parameters:
        @display("i=block/queue");
        @class(OpticalFiber);
        datarate = default(0 Mbps); // Not actually used but required for it to be a DatarateChannel

        // Basic channel parameters
        double length @unit(km) = default(1km);                // Physical length of the fiber
        double propagationSpeed @unit(km) = default(200000km); // Light speed in fiber
        
        // Derived parameters
        delay @unit(s) = default(this.length / this.propagationSpeed * 1s); // Propagation delay
        
        // Optical impairments
        double attenuationPerKm @unit(dB) @mutable = default(0.2dB); // Signal attenuation (changeable at runtime)
        // Planning value of the span loss (OpenROADM engineered-spanloss); nan: nominal loss + 3 dB
        double engineeredSpanloss @unit(dB) = default(nan dB);

        // Runtime changes (e.g. via INET ScenarioManager <set-channel-param>):
        //  - attenuationPerKm: degrades/restores the fiber; propagated to the GNPy channel model
        //  - disabled (inherited): true = fiber cut, false = repair. On a cut the fiber
        //    delivers LaserStatus(isOn=false) for every lit channel to the receiving module.
        @signal[fiberStateChanged](type="double"); // span loss [dB], or -1 when cut
        @statistic[fiberStateChanged](title="Fiber span loss (-1 = cut) [dB]"; source=fiberStateChanged; record=vector);

        // GNPy integration
        bool gnpyEnabled = default(false);
        string gnpyModule = default("");  // Path to GnpyModule (set via **.gnpyModule = absPath("gnpyModule"))
}