#pragma once
#include <string>
#include <vector>

// ---------------------------------------------------------------------
// Modulation Format
// ---------------------------------------------------------------------
/**
 * Represents an optical modulation format with its spectral efficiency,
 * maximum transmission reach, and hop constraints.
 */
struct Modulation {
    std::string name;        ///< Modulation scheme (e.g., "16QAM", "QPSK")
    double spectralEff;      ///< Spectral efficiency in bits/s/Hz
    double maxReachKm;       ///< Maximum reach in km without regeneration
    int maxHops;             ///< Maximum number of intermediate hops allowed
};

/**
 * Modulation format identifiers for optical transceivers.
 * Used internally by transmitter/receiver modules to configure
 * the physical layer modulation scheme.
 */
enum ModulationFormat {
    BPSK,      ///< Binary Phase Shift Keying
    QPSK,      ///< Quadrature Phase Shift Keying
    QAM16,     ///< 16-QAM (Quadrature Amplitude Modulation)
    QAM32,     ///< 32-QAM
    QAM64,     ///< 64-QAM
    QAM128,    ///< 128-QAM
    QAM256     ///< 256-QAM
};

// ---------------------------------------------------------------------
// Modulation Table and Slot Calculation
// ---------------------------------------------------------------------
/**
 * Returns the table of supported modulation formats, ordered by
 * decreasing spectral efficiency (most efficient first).
 */
std::vector<Modulation> getModulationTable();

/**
 * Returns the bandwidth of a single flexi-grid frequency slot in GHz.
 */
double getSlotBandwidthGHz();


/// Returns the modulation order in bits per symbol for the named format,
/// sourced from the modulation table's spectral efficiency column.
/// Returns -1.0 if the name is not found.
double getModulationOrder(const std::string& name);
