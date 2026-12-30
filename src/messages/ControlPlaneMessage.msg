//
// OMNeT Optical Network Simulator
//

import inet.common.packet.chunk.Chunk;
import inet.common.packet.Packet;

class ControlPlaneMessage extends inet::Packet
{
    cXMLElement *xmlConfig;
    int id;
    bool isAck;
    string error;   // on an ACK: why the device refused the configuration (a NACK); empty: applied
}
