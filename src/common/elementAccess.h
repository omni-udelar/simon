//
// OMNeT Optical Network Simulator
//

#include "omnetpp.h"

using namespace omnetpp;

// Resolve the per-line-port launch power from
// <transponderName>.transceiver[portIdx].tx.txPower (dBm).
// `context` is any cModule used to resolve the path (typically the controller).
// Returns 0.0 dBm if the lookup fails.
double getTransceiverTxPowerDbm(const std::string &transponderName, int portIdx, cModule *context);

// Extract port index from outputGate (e.g., "lineOut[0]" -> "0")
std::string extractIndex(const std::string &gate);

// A GNPy Transceiver element models ONE line port, not a whole transponder.
// For a multi-line-port transponder multiples UID are generated, one for
// each line port
//
//   transceiverUidKey("tx_core", 1)  ->  "tx_core:1"
//   makeTransceiverUid("tx_core", 1) ->  "trx tx_core:1"
std::string transceiverUidKey(const std::string &transponderName, int portIdx);
std::string makeTransceiverUid(const std::string &transponderName, int portIdx);

// Inverse of transceiverUidKey(): drop the ":<port>" suffix to recover the
// transponder's module path. Returns the input unchanged if there is no suffix.
std::string transceiverKeyToModulePath(const std::string &key);

// GNPy fiber uid of the fiber from src's gate srcGate to dst's gate dstGate:
// "fiber (<src> → <dst>)". When src has more than one fiber to dst (several
// transponder line ports to one OXC, two OXC degrees cabled to each other, ...)
// both ends also carry their gate index, so each fiber is its own element in
// the QoT model; otherwise they would share one uid (one ROADM degree), mixing
// their channels in one spectrum.
//
//   makeFiberUid(oxcA, "out[2]", oxcB, "in[1]")  ->  "fiber (oxcA → oxcB)"        (single fiber)
//   makeFiberUid(tp, "lineOut[1]", oxc, "in[5]") ->  "fiber (tp:1 → oxc:5)"      (parallel fibers)
//
// The gates only matter for parallel fibers; pass "" when unknown (e.g. an amplifier end).
std::string makeFiberUid(cModule *src, const std::string &srcGate, cModule *dst, const std::string &dstGate);
