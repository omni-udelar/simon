//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

simple OpticalMux
{
    parameters:
        @display("i=block/join");
        int numInputs = default(2); // Number of input ports
        // Optical Supervisory Channel launched on the output span (out of band, 1510 nm)
        double oscFrequency @unit(THz) = default(198.5THz);
        double oscLaunchPower @unit(dBm) = default(0dBm);
        @signal[droppedWhenDown](type="long");
        @signal[opticalPm]; // OpticalPmEvent: OSC launch power of the degree egress
        @statistic[droppedWhenDown](title="Signals dropped while the node is down"; source=droppedWhenDown; record=count);
    gates:
        input in[numInputs];
        output out;
}
