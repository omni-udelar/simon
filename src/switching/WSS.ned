//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

import optical_network.switching.OpticalDemux;
import optical_network.switching.OpticalMux;

module WSS
{
    parameters:
        @display("bgb=600,400");
        @display("i=block/classifier2");
        int numPorts = default(4); // Number of input/output ports
    gates:
        input lineIn @loose;
        output lineOut @loose;
        input muxIn[numPorts];
        output demuxOut[numPorts] @loose;
    submodules:
        demux: OpticalDemux {
            @display("p=165,230,c,75");
            numOutputs = default(parent.numPorts);
        }

        mux: OpticalMux {
            @display("p=480,69,c,75");
            numInputs = default(parent.numPorts);
        }
    connections:
        lineIn --> demux.in;
        mux.out --> lineOut;
        for i=0..(numPorts-1) {
            muxIn[i] --> mux.in[i];
            demux.out[i] --> demuxOut[i];
        }
}
