//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.queue.PacketQueue;

module ODU
{
    parameters:
        @display("bgb=300,200;i=block/activeq");
    gates:
        inout clientPort;
        inout otuPort;
    submodules:
        queue: PacketQueue {
            @display("p=75,100");
        }
        wrapper: ODUWrapper {
            @display("p=200,100");
        }
    connections:
        clientPort$i --> queue.in;
        queue.out --> wrapper.in;
        wrapper.out --> otuPort$o;
        otuPort$i --> wrapper.serverIn;
        wrapper.clientOut --> clientPort$o;
}
