//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

//
// This module represents an optical demultiplexer for optical signals. Each output contain
// a single channel from the input channel acording to the configuration of the filters.
//
simple OpticalDemux
{
    parameters:
        @display("i=block/fork");
        int numOutputs = default(2); // Number of output ports (filters) per input port

        @signal[totalReceivedPower](type="double");
        @statistic[totalReceivedPower](title="Total Received Optical Power"; source=totalReceivedPower; record=histogram,mean,max,min);
        @signal[ochannel*-receivedPower](type="double");
        @statisticTemplate[channelReceivedPower](record=histogram,mean,max,min?);
        @signal[droppedWhenDown](type="long");
        @statistic[droppedWhenDown](title="Signals dropped while the node is down"; source=droppedWhenDown; record=count);
        @signal[opticalAlarm]; // OpticalAlarmEvent: OTS alarms of the degree ingress (OSC receiver)
        @signal[opticalPm];    // OpticalPmEvent: OSC input power of the degree ingress
    gates:
        input in;
        output out[numOutputs];
}
