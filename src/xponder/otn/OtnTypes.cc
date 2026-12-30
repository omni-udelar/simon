//
// OMNeT Optical Network Simulator
//
// Values from ITU-T G.709/Y.1331 (06/2020); docs/specification-sources.md lists each one.
//

#include "OtnTypes.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace {

constexpr double KBPS = 1e3;

// Table 7-8: ODUk.ts nominal rates for ODUflex(GFP,n,k)
constexpr double ODU2_TS = 1249177.230 * KBPS;
constexpr double ODU3_TS = 1254470.354 * KBPS;
constexpr double ODU4_TS = 1301467.133 * KBPS;

// Table 7-7: ODTU payload bandwidth of one tributary slot (nominal)
constexpr double ODTU2_TS = 1249409.620 * KBPS;
constexpr double ODTU3_TS = 1254703.729 * KBPS;
constexpr double ODTU4_TS = 1301709.251 * KBPS;
constexpr double ODTU25_50_TS = 1314960.507 * KBPS;
constexpr double ODTUCN_TS = 5240886.372 * KBPS;

// Bit-rate tolerances (Tables 7-2, 7-7) and the 60 ppm of equations 19-1a and 20-1a
constexpr double ODTU_TOLERANCE = 20e-6;
constexpr double ODUFLEX_TOLERANCE = 100e-6;
constexpr double GMP_MARGIN = 60e-6;

// §17.13: 64B/66B client stream rates mapped into ODUflex(CBR)
double flexCbrClientStream(int gbps)
{
    switch (gbps) {
        case 25:  return 25781250.0 * KBPS;   // §17.13.1
        case 50:  return 51562500.0 * KBPS;   // §17.13.3
        case 200: return 206250000.0 * KBPS;  // §17.13.2, Table 17-18 X
        case 400: return 412500000.0 * KBPS;  // §17.13.2, Table 17-18 X
        default:  break;
    }
    throw std::invalid_argument("ODUflex-cbr: no 25G, 50G, 200G or 400G service: " + std::to_string(gbps));
}

// Table 7-8: the ODUk.ts an ODUflex(GFP) of n slots is based on
double flexGfpTsRate(int n)
{
    return n <= 8 ? ODU2_TS : n <= 32 ? ODU3_TS : ODU4_TS;
}

int flexGfpServerOrder(int n)
{
    return n <= 8 ? 2 : n <= 32 ? 3 : 4;
}

// Table 7-9, fixed-rate ODUj. Columns: OPU1, OPU2, OPU3, OPU4, OPU25, OPU50 (1.25G), OPUCn (5G)
int fixedSlots(OduRate lo, OduRate ho)
{
    int col;
    switch (ho) {
        case OduRate::ODU1:  col = 0; break;
        case OduRate::ODU2:  col = 1; break;
        case OduRate::ODU3:  col = 2; break;
        case OduRate::ODU4:  col = 3; break;
        case OduRate::ODU25: col = 4; break;
        case OduRate::ODU50: col = 5; break;
        case OduRate::ODUCN: col = 6; break;
        default: return -1;
    }
    static const int table[6][7] = {
        // OPU1 OPU2 OPU3 OPU4 OPU25 OPU50 OPUCn
        {1, 1, 1, 1, 1, 1, 1},          // ODU0
        {-1, 2, 2, 2, 2, 2, 1},         // ODU1
        {-1, -1, 8, 8, 8, 8, 2},        // ODU2
        {-1, -1, 9, 8, 8, 8, 2},        // ODU2e
        {-1, -1, -1, 31, -1, 31, 8},    // ODU3
        {-1, -1, -1, -1, -1, -1, 20},   // ODU4
    };
    int row;
    switch (lo) {
        case OduRate::ODU0:  row = 0; break;
        case OduRate::ODU1:  row = 1; break;
        case OduRate::ODU2:  row = 2; break;
        case OduRate::ODU2E: row = 3; break;
        case OduRate::ODU3:  row = 4; break;
        case OduRate::ODU4:  row = 5; break;
        default: return -1;
    }
    return table[row][col];
}

double odtuSlotRate(OduRate ho)
{
    switch (ho) {
        case OduRate::ODU2:  return ODTU2_TS;
        case OduRate::ODU3:  return ODTU3_TS;
        case OduRate::ODU4:  return ODTU4_TS;
        case OduRate::ODU25:
        case OduRate::ODU50: return ODTU25_50_TS;
        case OduRate::ODUCN: return ODTUCN_TS;
        default: return 0;
    }
}

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

} // namespace

std::string toString(OduRate rate)
{
    switch (rate) {
        case OduRate::ODU0:        return "ODU0";
        case OduRate::ODU1:        return "ODU1";
        case OduRate::ODU2:        return "ODU2";
        case OduRate::ODU2E:       return "ODU2e";
        case OduRate::ODU3:        return "ODU3";
        case OduRate::ODU4:        return "ODU4";
        case OduRate::ODU25:       return "ODU25";
        case OduRate::ODU50:       return "ODU50";
        case OduRate::ODUCN:       return "ODUCn";
        case OduRate::ODUFLEX_GFP: return "ODUflex-gfp";
        case OduRate::ODUFLEX_CBR: return "ODUflex-cbr";
        case OduRate::ODUFLEX_IMP: return "ODUflex-imp";
    }
    return "";
}

std::string toString(const OduSpec &spec)
{
    switch (spec.rate) {
        case OduRate::ODUCN:       return "ODUC" + std::to_string(spec.n);
        case OduRate::ODUFLEX_GFP: return "ODUflex(GFP," + std::to_string(spec.n) + ")";
        case OduRate::ODUFLEX_CBR: return "ODUflex(" + std::to_string(spec.n) + "GE)";
        case OduRate::ODUFLEX_IMP: return "ODUflex(IMP," + std::to_string(spec.n) + ")";
        default:                   return toString(spec.rate);
    }
}

std::string toString(const OtuSpec &spec)
{
    switch (spec.rate) {
        case OtuRate::OTU1:  return "OTU1";
        case OtuRate::OTU2:  return "OTU2";
        case OtuRate::OTU3:  return "OTU3";
        case OtuRate::OTU4:  return "OTU4";
        case OtuRate::OTU25: return "OTU25";
        case OtuRate::OTU50: return "OTU50";
        case OtuRate::OTUCN: return "OTUC" + std::to_string(spec.n);
    }
    return "";
}

std::string toString(ClientMapping mapping)
{
    switch (mapping) {
        case ClientMapping::GFP_F: return "gfp-f";
        case ClientMapping::CBR:   return "cbr";
        case ClientMapping::IMP:   return "imp";
    }
    return "";
}

OduRate parseOduRate(const std::string &text)
{
    std::string s = lower(text);
    if (s == "odu0" || s == "opu0") return OduRate::ODU0;
    if (s == "odu1" || s == "opu1") return OduRate::ODU1;
    if (s == "odu2" || s == "opu2") return OduRate::ODU2;
    if (s == "odu2e") return OduRate::ODU2E;
    if (s == "odu3" || s == "opu3") return OduRate::ODU3;
    if (s == "odu4" || s == "opu4") return OduRate::ODU4;
    if (s == "oducn") return OduRate::ODUCN;
    if (s == "oduflex-gfp") return OduRate::ODUFLEX_GFP;
    if (s == "oduflex-cbr") return OduRate::ODUFLEX_CBR;
    if (s == "oduflex-imp") return OduRate::ODUFLEX_IMP;
    throw std::invalid_argument("unknown ODU rate '" + text + "'");
}

OtuRate parseOtuRate(const std::string &text)
{
    std::string s = lower(text);
    if (s == "otu1" || s == "opu1") return OtuRate::OTU1;
    if (s == "otu2" || s == "opu2") return OtuRate::OTU2;
    if (s == "otu3" || s == "opu3") return OtuRate::OTU3;
    if (s == "otu4" || s == "opu4") return OtuRate::OTU4;
    if (s == "otu25") return OtuRate::OTU25;
    if (s == "otu50") return OtuRate::OTU50;
    if (s == "otucn") return OtuRate::OTUCN;
    throw std::invalid_argument("unknown OTU rate '" + text + "'");
}

ClientMapping parseClientMapping(const std::string &text)
{
    std::string s = lower(text);
    if (s == "gfp-f" || s == "gfp") return ClientMapping::GFP_F;
    if (s == "cbr") return ClientMapping::CBR;
    if (s == "imp") return ClientMapping::IMP;
    throw std::invalid_argument("unknown client mapping '" + text + "'");
}

double oduBitrate(const OduSpec &spec)
{
    switch (spec.rate) {
        case OduRate::ODU0:        return 1244160.0 * KBPS;
        case OduRate::ODU1:        return 239.0 / 238 * 2488320.0 * KBPS;
        case OduRate::ODU2:        return 239.0 / 237 * 9953280.0 * KBPS;
        case OduRate::ODU2E:       return 239.0 / 237 * 10312500.0 * KBPS;
        case OduRate::ODU3:        return 239.0 / 236 * 39813120.0 * KBPS;
        case OduRate::ODU4:        return 239.0 / 227 * 99532800.0 * KBPS;
        case OduRate::ODU25:       return 61677.0 / 58112 * 24883200.0 * KBPS;
        case OduRate::ODU50:       return 61677.0 / 58112 * 49766400.0 * KBPS;
        case OduRate::ODUCN:       return spec.n * 239.0 / 226 * 99532800.0 * KBPS;
        case OduRate::ODUFLEX_GFP: return spec.n * flexGfpTsRate(spec.n);
        case OduRate::ODUFLEX_CBR: return 239.0 / 238 * flexCbrClientStream(spec.n);
        case OduRate::ODUFLEX_IMP: return spec.n * 239.0 / 238 * 5156250.0 * KBPS;
    }
    return 0;
}

double opuPayloadBitrate(const OduSpec &spec)
{
    switch (spec.rate) {
        case OduRate::ODU0:        return 238.0 / 239 * 1244160.0 * KBPS;
        case OduRate::ODU1:        return 2488320.0 * KBPS;
        case OduRate::ODU2:        return 238.0 / 237 * 9953280.0 * KBPS;
        case OduRate::ODU2E:       return 238.0 / 237 * 10312500.0 * KBPS;
        case OduRate::ODU3:        return 238.0 / 236 * 39813120.0 * KBPS;
        case OduRate::ODU4:        return 238.0 / 227 * 99532800.0 * KBPS;
        case OduRate::ODU25:       return 7339563.0 / 6944384 * 24883200.0 * KBPS;
        case OduRate::ODU50:       return 7339563.0 / 6944384 * 49766400.0 * KBPS;
        case OduRate::ODUCN:       return spec.n * 238.0 / 226 * 99532800.0 * KBPS;
        case OduRate::ODUFLEX_GFP: return 238.0 / 239 * oduBitrate(spec);
        case OduRate::ODUFLEX_CBR: return flexCbrClientStream(spec.n);
        case OduRate::ODUFLEX_IMP: return spec.n * 5156250.0 * KBPS;
    }
    return 0;
}

OduSpec serverOdu(const OtuSpec &otu)
{
    switch (otu.rate) {
        case OtuRate::OTU1:  return {OduRate::ODU1, 0};
        case OtuRate::OTU2:  return {OduRate::ODU2, 0};
        case OtuRate::OTU3:  return {OduRate::ODU3, 0};
        case OtuRate::OTU4:  return {OduRate::ODU4, 0};
        case OtuRate::OTU25: return {OduRate::ODU25, 0};
        case OtuRate::OTU50: return {OduRate::ODU50, 0};
        case OtuRate::OTUCN: return {OduRate::ODUCN, otu.n};
    }
    return {};
}

OtuSpec otuForLineRate(double gbps, bool *exact)
{
    // OTUk with the OPU payload rate that carries each nominal line rate, in ascending order
    static const std::pair<double, OtuRate> fixed[] = {
        {2.5, OtuRate::OTU1}, {10, OtuRate::OTU2}, {25, OtuRate::OTU25},
        {40, OtuRate::OTU3}, {50, OtuRate::OTU50}, {100, OtuRate::OTU4}};
    for (const auto &[rate, otu] : fixed) {
        if (std::abs(gbps - rate) < 1e-6) {
            if (exact) *exact = true;
            return {otu, 0};
        }
    }
    int n = (int)std::ceil(gbps / 100 - 1e-9);
    if (n >= 2) {
        if (exact) *exact = std::abs(gbps - 100.0 * n) < 1e-6;
        return {OtuRate::OTUCN, n};
    }
    if (exact) *exact = false;
    for (const auto &[rate, otu] : fixed)
        if (rate > gbps)
            return {otu, 0};
    return {OtuRate::OTU4, 0};
}

int numTributarySlots(const OduSpec &ho)
{
    switch (ho.rate) {
        case OduRate::ODU1:  return 2;
        case OduRate::ODU2:  return 8;
        case OduRate::ODU3:  return 32;
        case OduRate::ODU4:  return 80;
        case OduRate::ODU25: return 20;
        case OduRate::ODU50: return 40;
        case OduRate::ODUCN: return 20 * ho.n;
        default:             return 0;
    }
}

int multiplexPayloadType(const OduSpec &ho)
{
    switch (ho.rate) {
        case OduRate::ODU1:  return PT_ODTUJK_AMP;
        case OduRate::ODUCN: return PT_ODTUCN_TS;
        default:             return PT_ODTUK_TS;
    }
}

bool isDirectlyMapped(const OduSpec &lo, const OduSpec &ho)
{
    return lo == ho && ho.rate != OduRate::ODUCN;
}

int tributarySlotsRequired(const OduSpec &lo, const OduSpec &ho)
{
    int total = numTributarySlots(ho);
    if (total == 0)
        return -1;
    if (isDirectlyMapped(lo, ho))
        return total;
    int m = -1;
    switch (lo.rate) {
        case OduRate::ODUFLEX_GFP:
            if (lo.n < 1 || lo.n > 80 || ho.rate == OduRate::ODU1)
                return -1;
            if (ho.rate == OduRate::ODUCN)
                m = (lo.n + 3) / 4;                     // equation 20-1b
            else {
                int k = ho.rate == OduRate::ODU2 ? 2 : ho.rate == OduRate::ODU3 ? 3 : 4;
                if (flexGfpServerOrder(lo.n) > k)
                    return -1;
                m = lo.n;                               // equation 19-1b
            }
            break;
        case OduRate::ODUFLEX_CBR:
        case OduRate::ODUFLEX_IMP: {
            double slot = odtuSlotRate(ho.rate);
            if (slot == 0)
                return -1;
            // Equations 19-1a and 20-1a
            m = (int)std::ceil(oduBitrate(lo) * (1 + ODUFLEX_TOLERANCE + GMP_MARGIN) / (slot * (1 - ODTU_TOLERANCE)));
            break;
        }
        default:
            m = fixedSlots(lo.rate, ho.rate);
    }
    return m > 0 && m <= total ? m : -1;
}

bool isValidMapping(const OduSpec &spec, ClientMapping mapping)
{
    switch (mapping) {
        case ClientMapping::GFP_F:
            return spec.rate == OduRate::ODU0 || spec.rate == OduRate::ODU1 || spec.rate == OduRate::ODU2 ||
                   spec.rate == OduRate::ODU3 || spec.rate == OduRate::ODU4 || spec.rate == OduRate::ODUFLEX_GFP;
        case ClientMapping::CBR:
            return spec.rate == OduRate::ODU0 || spec.rate == OduRate::ODU2E || spec.rate == OduRate::ODU4 ||
                   spec.rate == OduRate::ODUFLEX_CBR;
        case ClientMapping::IMP:
            return spec.rate == OduRate::ODUFLEX_IMP;
    }
    return false;
}

ClientMapping defaultMapping(const OduSpec &spec)
{
    switch (spec.rate) {
        case OduRate::ODU2E:
        case OduRate::ODUFLEX_CBR: return ClientMapping::CBR;
        case OduRate::ODUFLEX_IMP: return ClientMapping::IMP;
        default:                   return ClientMapping::GFP_F;
    }
}

int payloadType(const OduSpec &spec, ClientMapping mapping)
{
    switch (mapping) {
        case ClientMapping::GFP_F: return 0x05;
        case ClientMapping::IMP:   return 0x1D;
        case ClientMapping::CBR:
            switch (spec.rate) {
                case OduRate::ODU2E: return 0x03;       // 10GBASE-R, bit-synchronous (§17.2.4)
                case OduRate::ODUFLEX_CBR:
                    switch (spec.n) {
                        case 25:  return 0x30;
                        case 200: return 0x31;
                        case 400: return 0x32;
                        case 50:  return 0x33;
                        default:  return 0;
                    }
                default: return 0x07;                   // 1000BASE-X into OPU0, 100GBASE-R into OPU4
            }
    }
    return 0;
}

double cbrClientBitrate(const OduSpec &spec, ClientMapping mapping)
{
    if (mapping != ClientMapping::CBR)
        return 0;
    switch (spec.rate) {
        case OduRate::ODU0:        return 1e9;
        case OduRate::ODU2E:       return 10e9;
        case OduRate::ODU4:        return 100e9;
        case OduRate::ODUFLEX_CBR: return spec.n * 1e9;
        default:                   return 0;
    }
}

MappingCost mappingCost(const OduSpec &spec, ClientMapping mapping)
{
    // Ethernet preamble, SFD and minimum IPG (IEEE 802.3)
    constexpr int ETHERNET_PHY_OVERHEAD = 20;
    // GFP-F core header and type header, no payload FCS (G.7041)
    constexpr int GFP_HEADER = 8;
    MappingCost cost;
    switch (mapping) {
        case ClientMapping::GFP_F:
            cost.bitrate = opuPayloadBitrate(spec);
            cost.overheadBytes = GFP_HEADER;
            break;
        case ClientMapping::CBR:
            cost.bitrate = cbrClientBitrate(spec, mapping);
            cost.overheadBytes = ETHERNET_PHY_OVERHEAD;
            break;
        case ClientMapping::IMP:
            cost.bitrate = opuPayloadBitrate(spec);
            cost.overheadBytes = ETHERNET_PHY_OVERHEAD;
            cost.lengthScale = 66.0 / 64;
            break;
    }
    return cost;
}

void TributarySlotMap::reset(int numSlots)
{
    owner.assign(numSlots, 0);
}

int TributarySlotMap::numFree() const
{
    return (int)std::count(owner.begin(), owner.end(), 0);
}

bool TributarySlotMap::isFree(const std::vector<int> &slots) const
{
    for (int s : slots)
        if (s < 1 || s > size() || owner[s - 1] != 0)
            return false;
    return true;
}

std::vector<int> TributarySlotMap::firstFit(int count) const
{
    std::vector<int> slots;
    for (int i = 0; i < size() && (int)slots.size() < count; i++)
        if (owner[i] == 0)
            slots.push_back(i + 1);
    if ((int)slots.size() < count)
        slots.clear();
    return slots;
}

bool TributarySlotMap::allocate(int tributaryPort, const std::vector<int> &slots)
{
    if (tributaryPort == 0 || !isFree(slots))
        return false;
    for (int s : slots)
        owner[s - 1] = tributaryPort;
    return true;
}

void TributarySlotMap::release(int tributaryPort)
{
    std::replace(owner.begin(), owner.end(), tributaryPort, 0);
}

std::vector<int> TributarySlotMap::slotsOf(int tributaryPort) const
{
    std::vector<int> slots;
    for (int i = 0; i < size(); i++)
        if (owner[i] == tributaryPort)
            slots.push_back(i + 1);
    return slots;
}

std::string formatTributarySlots(const std::vector<int> &slots, bool opucn)
{
    auto name = [opucn](int s) {
        return opucn ? std::to_string((s - 1) / 20 + 1) + "." + std::to_string((s - 1) % 20 + 1) : std::to_string(s);
    };
    std::vector<int> sorted = slots;
    std::sort(sorted.begin(), sorted.end());
    std::string out;
    for (size_t i = 0; i < sorted.size();) {
        size_t j = i;
        // A range in an OPUCn stays inside one OPU instance
        while (j + 1 < sorted.size() && sorted[j + 1] == sorted[j] + 1 && (!opucn || (sorted[j + 1] - 1) / 20 == (sorted[i] - 1) / 20))
            j++;
        if (!out.empty())
            out += ",";
        out += name(sorted[i]);
        if (j > i)
            out += "-" + name(sorted[j]);
        i = j + 1;
    }
    return out;
}

std::vector<int> parseTributarySlots(const std::string &text)
{
    auto slot = [](const std::string &token) {
        auto dot = token.find('.');
        if (dot == std::string::npos)
            return std::stoi(token);
        return (std::stoi(token.substr(0, dot)) - 1) * 20 + std::stoi(token.substr(dot + 1));
    };
    std::vector<int> slots;
    std::string normalized = text;
    std::replace(normalized.begin(), normalized.end(), ',', ' ');
    std::istringstream in(normalized);
    std::string token;
    while (in >> token) {
        auto dash = token.find('-');
        if (dash == std::string::npos)
            slots.push_back(slot(token));
        else
            for (int s = slot(token.substr(0, dash)), e = slot(token.substr(dash + 1)); s <= e; s++)
                slots.push_back(s);
    }
    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    return slots;
}
