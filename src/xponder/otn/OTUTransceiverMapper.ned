//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.base.PacketProcessorBase;

//
// Routes packets between OTU and Transceiver electrical interfaces using
// identity mapping (otuIn[i] <-> trxOut[i]).
//
// Forward direction (OTU -> TRX): otuIn[i] -> trxOut[i].
//
// Reverse direction (TRX -> OTU): trxIn[i] -> otuOut[i].
//
// Parameters:
//  - numOtuPorts: number of OTU-facing port pairs
//  - numTransceiverPorts: number of transceiver-facing port pairs
//
simple OTUTransceiverMapper extends PacketProcessorBase
{
    parameters:
        @class(OTUTransceiverMapper);
        @display("i=block/routing");
        int numOtuPorts;
        int numTransceiverPorts;
    gates:
        input otuIn[numOtuPorts];
        output otuOut[numOtuPorts];
        input trxIn[numTransceiverPorts];
        output trxOut[numTransceiverPorts];
}
