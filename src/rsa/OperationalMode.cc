#include "rsa/OperationalMode.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();

// CD penalty: 0 up to 4000 ps/nm, linear to 0.5 dB at the maximum. The minimum is -1000 ps/nm.
PenaltyCurve cdCurve(double maxPsNm)
{
    return {{-1000.0, 4000.0, maxPsNm}, {0.0, 0.0, 0.5}};
}

// PMD penalty: 0 up to 10 ps, linear to 0.5 dB at the maximum mean PMD.
// The 31.6 GBd sheet gives only the 0.5 dB point; the 63.1 GBd sheet's linear rule is applied to both.
PenaltyCurve pmdCurve(double maxPs)
{
    return {{0.0, 10.0, maxPs}, {0.0, 0.0, 0.5}};
}

// oFEC pre-FEC BER threshold (OpenROADM MSA 5.0 W-Port Digital Specification, oFEC description)
constexpr double OFEC_BER_LIMIT = 2.0e-2;

// Receive input power range per channel, both sheets.
constexpr double MIN_RX_DBM = -20.0;
constexpr double MAX_RX_DBM = 1.0;

// Spec values. The RX-power curves end at the lowest power the sheet gives a penalty for;
// below it the receiver rejects the signal as too weak.
const std::vector<OperationalMode> OPENROADM_MODES = {
    // W 100-200G 31.6 Gbaud Opt Spec. Spacing: "Colorless drop adjacent channel crosstalk penalty", 50 GHz.
    {"OR-W-100G-oFEC-31.6Gbd", 100, "QPSK", 31.57e9, 50.0, 12.0, -18.0, 37.0, OFEC_BER_LIMIT, MIN_RX_DBM, MAX_RX_DBM,
     cdCurve(48000), pmdCurve(30), {{-20, -18, MAX_RX_DBM}, {1, 0, 0}}, true},
    {"OR-W-200G-oFEC-31.6Gbd", 200, "16QAM", 31.57e9, 50.0, 20.5, -16.0, 37.0, OFEC_BER_LIMIT, MIN_RX_DBM, MAX_RX_DBM,
     cdCurve(24000), pmdCurve(30), {{-20, -18, -16, MAX_RX_DBM}, {2, 1, 0, 0}}, true},
    // W 200-400G 63.1 Gbaud Opt Spec. Spacing: "Colorless drop adjacent channel crosstalk penalty", 87.5 GHz.
    {"OR-W-200G-oFEC-63.1Gbd", 200, "QPSK", 63.1e9, 87.5, 16.0, -18.0, 37.0, OFEC_BER_LIMIT, MIN_RX_DBM, MAX_RX_DBM,
     cdCurve(24000), pmdCurve(25), {{-20, -18, MAX_RX_DBM}, {1, 0, 0}}, true},
    {"OR-W-300G-oFEC-63.1Gbd", 300, "8QAM", 63.1e9, 87.5, 21.0, -16.0, 37.0, OFEC_BER_LIMIT, MIN_RX_DBM, MAX_RX_DBM,
     cdCurve(18000), pmdCurve(25), {{-20, -18, -16, MAX_RX_DBM}, {2, 1, 0, 0}}, true},
    {"OR-W-400G-oFEC-63.1Gbd", 400, "16QAM", 63.1e9, 87.5, 24.0, -14.0, 37.0, OFEC_BER_LIMIT, MIN_RX_DBM, MAX_RX_DBM,
     cdCurve(12000), pmdCurve(20), {{-18, -16, -14, MAX_RX_DBM}, {2, 1, 0, 0}}, true},
};

std::vector<OperationalMode> modes = OPENROADM_MODES;

}  // namespace

const std::vector<OperationalMode> &getOperationalModes()
{
    return modes;
}

void resetOperationalModes()
{
    modes = OPENROADM_MODES;
}

void addOperationalMode(const OperationalMode &mode)
{
    if (findOperationalMode(mode.name))
        throw std::invalid_argument("operational mode '" + mode.name + "' already exists");
    if (mode.modulation != "QPSK" && mode.modulation != "8QAM" && mode.modulation != "16QAM")
        throw std::invalid_argument("operational mode '" + mode.name + "': modulation '" + mode.modulation
                                    + "' is not QPSK, 8QAM or 16QAM");
    modes.push_back(mode);
}

const OperationalMode *findOperationalMode(const std::string &name)
{
    for (const auto &mode : modes)
        if (mode.name == name)
            return &mode;
    return nullptr;
}

// Same rule as numpy.interp(left=inf, right=inf) in GNPy's Transceiver._calc_penalty()
double penaltyAt(const PenaltyCurve &curve, double value)
{
    const auto &x = curve.upToBoundary;
    const auto &y = curve.penaltyDb;
    if (x.empty() || value < x.front() || value > x.back())
        return INF;
    for (size_t i = 1; i < x.size(); ++i)
        if (value <= x[i])
            return y[i - 1] + (y[i] - y[i - 1]) * (value - x[i - 1]) / (x[i] - x[i - 1]);
    return y.back();
}

// Gray-coded AWGN BER with snrLin = Es/N0 per polarization; the M-QAM expression is exact
// in the limit for square constellations and an approximation for 8QAM
static double awgnBer(const std::string &modulation, double snrLin)
{
    if (modulation == "QPSK")
        return 0.5 * std::erfc(std::sqrt(snrLin / 2.0));
    double bits = modulation == "8QAM" ? 3 : modulation == "16QAM" ? 4 : 0;
    if (bits == 0)
        return NAN;
    double m = std::pow(2.0, bits);
    return (2.0 / bits) * (1.0 - 1.0 / std::sqrt(m)) * std::erfc(std::sqrt(3.0 * snrLin / (2.0 * (m - 1.0))));
}

double preFecBerAtMargin(const std::string &modulation, double berLimit, double marginDb)
{
    // SNR [dB] at which the AWGN curve reaches the limit (bisection: the BER falls with the SNR)
    double lo = -10.0, hi = 40.0;
    for (int i = 0; i < 100; ++i) {
        double mid = 0.5 * (lo + hi);
        if (awgnBer(modulation, std::pow(10.0, mid / 10.0)) > berLimit)
            lo = mid;
        else
            hi = mid;
    }
    return awgnBer(modulation, std::pow(10.0, (0.5 * (lo + hi) + marginDb) / 10.0));
}

double requiredOsnrDb(const OperationalMode &mode, double gnpyPenaltyDb, double rxPowerDbm)
{
    return mode.minRxOsnrTolerance + gnpyPenaltyDb + penaltyAt(mode.rxPower, rxPowerDbm);
}
