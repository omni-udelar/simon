//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.otn;

import inet.queueing.base.PacketClassifierBase;
import inet.queueing.contract.IPacketClassifier;

simple ConfigurableClassifier extends PacketClassifierBase like IPacketClassifier
{
    parameters:
        object packetFilters = default(""); // array of packet filter expressions
        @class(ConfigurableClassifier);
}
