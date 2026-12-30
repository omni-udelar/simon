#pragma once
#include <string>
#include <vector>

/**
 * Operational modes: the OpenROADM W-port modes (OpenROADM MSA 9.0 specification, sheets
 * "W 100-200G 31.6 Gbaud Opt Spec" and "W 200-400G 63.1 Gbaud Opt Spec"), built in, plus the
 * modes a scenario adds for devices that are not OpenROADM compliant (operational-mode catalogue).
 *
 * OSNR values are referenced to 0.1 nm at 193.6 THz (ITU-T G.698.2 §7.4.2).
 *
 * Simplifications: single-carrier modes only; roll-off is not part of the mode (a transmitter
 * parameter); PDL, colorless-drop and adjacent-channel crosstalk, SOP tracking and RX transients
 * are not modeled. Sources and simplifications: docs/specification-sources.md.
 */

/**
 * Penalty against one impairment, in the shape GNPy's Transceiver.calc_penalties()
 * takes: linear between the points, infinite outside them.
 */
struct PenaltyCurve {
    std::vector<double> upToBoundary;   ///< impairment values, ascending
    std::vector<double> penaltyDb;      ///< OSNR penalty at each boundary [dB]
};

struct OperationalMode {
    std::string name;            ///< operational-mode id, e.g. "OR-W-100G-oFEC-31.6Gbd"
    double rateGbps;             ///< client rate
    std::string modulation;      ///< RSA modulation name ("QPSK", "8QAM", "16QAM"), dual polarization
    double baudRate;             ///< symbol rate [Bd]
    double channelSpacingGHz;    ///< spectral occupancy: the RSA reserves it (penalties are specified at it)
    double minRxOsnrTolerance;   ///< back-to-back receiver OSNR tolerance [dB, 0.1 nm], at refRxPowerDbm
    double refRxPowerDbm;        ///< RX power the tolerance is specified at
    double txOsnr;               ///< transmitter in-band OSNR [dB, 0.1 nm]
    double preFecBerLimit;       ///< pre-FEC BER the FEC corrects to 1E-15 (oFEC: 2.0E-2)
    double minRxPowerDbm;        ///< receive input power range per channel
    double maxRxPowerDbm;
    PenaltyCurve chromaticDispersion;   ///< [ps/nm]
    PenaltyCurve pmd;                   ///< [ps]
    PenaltyCurve rxPower;               ///< [dBm]; GNPy has no equivalent, SimON applies it
    bool openRoadm = false;      ///< an OpenROADM MSA mode (built in)
};

/// All modes: the OpenROADM ones in the order the specification lists them, then the added ones
const std::vector<OperationalMode> &getOperationalModes();

/// Back to the OpenROADM modes only (a new run starts here)
void resetOperationalModes();

/// Adds a mode to the catalogue; its name MUST be new and its modulation QPSK, 8QAM or 16QAM
void addOperationalMode(const OperationalMode &mode);

/// The mode with this name, or nullptr
const OperationalMode *findOperationalMode(const std::string &name);

/// Penalty of a curve at a value: linear between its points, +infinity outside them
double penaltyAt(const PenaltyCurve &curve, double value);

/**
 * Pre-FEC BER of a receiver at an OSNR margin [dB] over its mode's required OSNR.
 * The AWGN curve of the modulation (dual polarization) is shifted so that a margin of
 * 0 dB gives exactly berLimit: the shift is the transceiver's implementation penalty.
 * Deterministic: no counting noise.
 */
double preFecBerAtMargin(const std::string &modulation, double berLimit, double marginDb);

/**
 * OSNR the receiver needs [dB, 0.1 nm]: the tolerance, the CD and PMD penalties
 * computed by GNPy, and the RX-power penalty. +infinity when any is out of range.
 */
double requiredOsnrDb(const OperationalMode &mode, double gnpyPenaltyDb, double rxPowerDbm);
