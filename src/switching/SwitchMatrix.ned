//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

//
// This module represents a switch matrix that interconnects input ports
// and output ports acording to the configured routes.
//
simple SwitchMatrix
{
    parameters:
         @display("i=block/switch");
        string gnpyModule = default("");  // Path to GnpyModule (set via **.gnpyModule = absPath("gnpyModule"))
        int numInPorts;
        int numOutPorts;

        @signal[forwardedSignalPower](type="double");
        @signal[forwardedSignalGsnr](type="double");
        @statistic[forwardedSignalPower](title="Forwarded signal power [dBm]"; source=forwardedSignalPower; record=histogram,mean,max,min);
        @statistic[forwardedSignalGsnr](title="Forwarded signal GSNR [dB]"; source=forwardedSignalGsnr; record=histogram,mean,max,min);
        @signal[droppedWhenDown](type="long");
        @statistic[droppedWhenDown](title="Signals dropped while the node is down"; source=droppedWhenDown; record=count);
        @signal[nodeStateChanged](type="long"); // 1 = up, 0 = down (lifecycle via ScenarioManager)
        @statistic[nodeStateChanged](title="Node state (1 up, 0 down)"; source=nodeStateChanged; record=vector);
    gates:
        input in[numInPorts];
        output out[numOutPorts];
}
