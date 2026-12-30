//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.server.PacketServer;

simple OTNWrapperBase extends PacketServer
{
    parameters:
        @class(OTNWrapperBase);
        processingTime = default(0s);
        // 0: the rate the provisioned ODU and client mapping give (an OTU adds none).
        // Any other value replaces it, and the mapping overhead is not charged.
        processingBitrate = default(0bps);
    gates:
        input serverIn @loose;
}

simple ODUWrapper extends OTNWrapperBase {
    parameters:
        @class(ODUWrapper);
    gates:
        output clientOut @loose;
}

simple OTUWrapper extends OTNWrapperBase {
    parameters:
        @class(OTUWrapper);
    gates:
        output clientOut[] @loose;
}
