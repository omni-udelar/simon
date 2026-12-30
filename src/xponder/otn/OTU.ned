//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.queue.PacketQueue;
import inet.queueing.common.PacketMultiplexer;

module OTU
{
    parameters:
        @display("bgb=400,200;i=block/activeq");
        int numClientPorts = default(1);
    gates:
        output out;
        input serverIn @loose;
        inout oduPort[numClientPorts];
    submodules:
        oduCombiner: PacketMultiplexer {
            @display("p=75,100");
        }
        queue: PacketQueue {
            @display("p=175,100");
        }
        wrapper: OTUWrapper {
            @display("p=300,100");
        }
    connections:
        oduCombiner.out --> queue.in;
        queue.out --> wrapper.in;
        wrapper.out --> out;
        serverIn --> wrapper.serverIn;
        for i=0..(numClientPorts-1) {
            oduPort$i[i] --> oduCombiner.in++;
            wrapper.clientOut++ --> oduPort$o[i];
        }
}
