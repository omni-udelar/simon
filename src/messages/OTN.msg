//
// OMNeT Optical Network Simulator
//
// OTN overhead carried with each client frame. The OTN layer is not a continuous frame stream:
// each client frame carries the overhead fields its ODU and OTU stamp on it.
//

import inet.common.INETDefs;
import inet.common.packet.chunk.Chunk;
import inet.common.TagBase;

class ODUOHTag extends inet::TagBase
{
    int rate;           // OduRate
    int rateParameter;  // OduSpec::n
    int payloadType;    // OPU PSI payload type (G.709 Table 15-9)
    int tributaryPort;  // TPN in the high-order ODU; 0 when mapped directly into the OTU
    string tributarySlots; // the slots the TPN occupies, as the MSI announces them
    string txSAPI;
    string txDAPI;
}

class OTUOHTag extends inet::TagBase
{
    int rate;           // OtuRate
    int rateParameter;  // OtuSpec::n
    string txSAPI;
    string txDAPI;
}
