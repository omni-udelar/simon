//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.common.PacketMultiplexer;

module ClientToOTNMapper
{
    parameters:
        @display("bgb=300,200;i=block/routing");
        int numODUPorts;
    gates:
        input in;
        output out;
        inout oduPort[numODUPorts];
    submodules:
        classifier: ConfigurableClassifier {
            @display("p=75,100");
        }
        combiner: PacketMultiplexer {
            @display("p=200,100");
        }
    connections:
        in --> classifier.in;
        combiner.out --> out;
        for i=0..(numODUPorts-1) {
            classifier.out++ --> oduPort$o[i];
            oduPort$i[i] --> combiner.in++;
        }
}
