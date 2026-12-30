//
// OMNeT Optical Network Simulator
//
// OTN signal types, bit rates and tributary slots (ITU-T G.709/Y.1331 06/2020).
// Shared by the transponder data plane and its control plane, and meant for a controller
// that allocates ODUs in the tributary slots of existing lightpaths.
//

#ifndef __OTN_TYPES_H
#define __OTN_TYPES_H

#include <string>
#include <vector>

/// OpenROADM odu-rate identities. ODU25/ODU50 only serve as high-order ODUs.
enum class OduRate { ODU0, ODU1, ODU2, ODU2E, ODU3, ODU4, ODU25, ODU50, ODUCN, ODUFLEX_GFP, ODUFLEX_CBR, ODUFLEX_IMP };

enum class OtuRate { OTU1, OTU2, OTU3, OTU4, OTU25, OTU50, OTUCN };

/// How the client Ethernet signal is adapted into the OPU (G.709 §17)
enum class ClientMapping {
    GFP_F, ///< GFP-F frame mapping (§17.4): MAC frames only, at the OPU payload rate
    CBR,   ///< transparent CBR mapping of the client PHY (§17.7, §17.13): timing transparent
    IMP    ///< idle mapping procedure of the 64B/66B stream (§17.11)
};

/// An ODU signal: its rate and the parameter some rates need
struct OduSpec {
    OduRate rate = OduRate::ODU4;
    /// ODUCn: n. ODUflex-gfp: number of 1.25G tributary slots (oduflex-gfp-num-ts).
    /// ODUflex-imp: s (oduflex-imp-s). ODUflex-cbr: client rate in Gbit/s (25, 50, 200, 400).
    int n = 0;

    bool operator==(const OduSpec &o) const { return rate == o.rate && n == o.n; }
    bool operator!=(const OduSpec &o) const { return !(*this == o); }
};

struct OtuSpec {
    OtuRate rate = OtuRate::OTU4;
    int n = 0; ///< OTUCn: n (otucn-n-rate)

    bool operator==(const OtuSpec &o) const { return rate == o.rate && n == o.n; }
    bool operator!=(const OtuSpec &o) const { return !(*this == o); }
};

/// Payload types (G.709 Table 15-9) of the high-order ODU multiplex structures
enum : int { PT_ODTUJK_AMP = 0x20, PT_ODTUK_TS = 0x21, PT_ODTUCN_TS = 0x22 };

std::string toString(OduRate rate);
std::string toString(const OduSpec &spec);
std::string toString(const OtuSpec &spec);
std::string toString(ClientMapping mapping);

/// Parse OpenROADM names ("ODU2e", "ODUflex-gfp", "OTUCn", "gfp-f", ...). Legacy "OPUk" names
/// are accepted for ODUk and OTUk. Throws on an unknown name.
OduRate parseOduRate(const std::string &s);
OtuRate parseOtuRate(const std::string &s);
ClientMapping parseClientMapping(const std::string &s);

/// ODU nominal bit rate [bit/s] (Table 7-2; ODUflex(GFP,n,k) from Table 7-8)
double oduBitrate(const OduSpec &spec);
/// OPU payload nominal bit rate [bit/s] (Table 7-3)
double opuPayloadBitrate(const OduSpec &spec);
/// The ODU an OTU carries (its high-order ODU)
OduSpec serverOdu(const OtuSpec &otu);

/// The OTU of a line rate [Gbit/s]: 100G is OTU4, n x 100G is OTUCn, 2.5/10/25/40/50G are
/// OTU1/2/25/3/50. exact is false when no OTU has that rate: the smallest one above it is returned.
OtuSpec otuForLineRate(double gbps, bool *exact = nullptr);

/// Number of tributary slots of a high-order ODU (1.25G slots, 5G for ODUCn); 0 if it has none
int numTributarySlots(const OduSpec &ho);
/// Payload type of a high-order ODU that multiplexes (Table 7-10)
int multiplexPayloadType(const OduSpec &ho);
/// Tributary slots a low-order ODU takes in a high-order one (Table 7-9, equations 19-1a/b and
/// 20-1a/b); -1 if it cannot be multiplexed into it
int tributarySlotsRequired(const OduSpec &lo, const OduSpec &ho);
/// True when lo is carried directly as the OTU's own ODU, without multiplexing (ODUk in OTUk)
bool isDirectlyMapped(const OduSpec &lo, const OduSpec &ho);

/// True if the ODU can carry an Ethernet client with that mapping
bool isValidMapping(const OduSpec &spec, ClientMapping mapping);
/// The mapping an ODU uses when none is configured
ClientMapping defaultMapping(const OduSpec &spec);
/// OPU payload type (Table 15-9)
int payloadType(const OduSpec &spec, ClientMapping mapping);
/// Ethernet client rate [bit/s] a CBR mapping carries (1GE, 10GE, 25GE, ...); 0 for other mappings
double cbrClientBitrate(const OduSpec &spec, ClientMapping mapping);

/**
 * Cost of one client Ethernet frame through the ODU. Frames carry client bits only, so the
 * mapping is charged as time: a frame of L bytes takes (L + overheadBytes) * 8 / bitrate.
 *  - GFP-F: 8 bytes of GFP core and payload headers (G.7041), at the OPU payload rate.
 *  - CBR: preamble, SFD and minimum IPG (20 bytes) at the client's MAC rate: the client
 *    PHY stream passes unchanged, so the ODU never limits a client at its nominal rate.
 *  - IMP: the 64B/66B stream with idles removed down to preamble and minimum IPG, at the
 *    OPUflex payload rate: (L + 20) * 66/64 bits.
 */
struct MappingCost {
    double bitrate = 0;    ///< [bit/s]
    int overheadBytes = 0;
    double lengthScale = 1;
};
MappingCost mappingCost(const OduSpec &spec, ClientMapping mapping);

/**
 * Tributary slots of a high-order ODU and the tributary port (TPN) that holds each.
 * Slots are numbered from 1. In an OPUCn, slot A.B (A = 1..n, B = 1..20) is (A-1)*20 + B.
 */
class TributarySlotMap
{
  public:
    void reset(int numSlots);
    int size() const { return (int)owner.size(); }
    int numFree() const;
    bool isFree(const std::vector<int> &slots) const;
    /// The lowest free slots, or empty if fewer than count are free
    std::vector<int> firstFit(int count) const;
    /// False (and nothing changes) if a slot is out of range or taken. TPN 0 marks a free slot.
    bool allocate(int tributaryPort, const std::vector<int> &slots);
    void release(int tributaryPort);
    std::vector<int> slotsOf(int tributaryPort) const;

  private:
    std::vector<int> owner; // TPN per slot, 0 = free
};

/// Canonical text of a slot list: "1-8,11" in an OPUk, "1.1-1.20,2.1-2.4" in an OPUCn
std::string formatTributarySlots(const std::vector<int> &slots, bool opucn);
/// Parses either form ("A.B" tokens are OPUCn slots); ranges with '-', separators ',' or ' '
std::vector<int> parseTributarySlots(const std::string &text);

#endif // __OTN_TYPES_H
