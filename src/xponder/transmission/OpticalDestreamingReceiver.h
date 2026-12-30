//
// OMNeT Optical Network Simulator
//

#ifndef OPTICAL_DESTREAMING_RECEIVER_H_
#define OPTICAL_DESTREAMING_RECEIVER_H_

#include "oos_features.h"

#include <omnetpp.h>

#include <set>

#include "inet/common/packet/Packet.h"
#include "inet/protocolelement/transceiver/base/StreamingReceiverBase.h"

#include "common/LaserStatusMaintainer.h"

using namespace omnetpp;
using namespace inet;

#ifdef GNPY_INTEGRATION
class GnpyModule;  // Forward declaration
#endif

class OpticalSignal;

class OpticalDestreamingReceiver : public StreamingReceiverBase
{
  public:
    // Why a received signal could not be decoded. Emitted on the rxRejected signal.
    enum RejectReason {
        RX_OK = 0,
        RX_POWER_LOW = 1,   // below rxSensitivity
        RX_OVERLOAD = 2,    // above maxInputPower
        RX_FREQUENCY = 4,   // signal band outside the receiver window
        RX_MODULATION = 5,  // modulation order / baud rate differ from the Rx config
        RX_CD = 6,          // accumulated chromatic dispersion beyond the operational mode's spec
        RX_PMD = 7,         // accumulated PMD beyond the operational mode's spec
        RX_BUSY = 8,        // a second signal started while one is being received
        RX_LOS = 9          // loss of signal (laser off) while a frame was being received
    };

    /// The signal reached the receiver but cannot be decoded: its QoT is out of the receiver's spec
    static bool isQoTFailure(RejectReason reason)
    {
        return reason == RX_POWER_LOW || reason == RX_OVERLOAD || reason == RX_CD || reason == RX_PMD;
    }

    virtual ~OpticalDestreamingReceiver() { inputLaserStatus_.clear(); }

  protected:
    cPar *modulationFormat;
    cPar *rxSensitivity;
    cPar *rxCentralFrequency;  // THz
    cPar *baudRate;
    cPar *rollOff;
    cPar *maxInputPower;        // dBm, overload limit
    double frequencyTolerance_; // THz, allowed laser/LO offset at each window edge

#ifdef GNPY_INTEGRATION
    GnpyModule* gnpyModule_ = nullptr;
    std::string elementUid_;
#endif

    bool isReceivingSignal = false;
    long rxTransmissionId_ = -1;           // transmission currently decoded into rxSignal
    bool rxQotFromGnpy_ = false;           // the frame being received started with GNPy metrics
    std::set<long> rejectedTransmissions_; // starts rejected, awaiting their end

    simsignal_t receivedPowerSignal;
    simsignal_t receivedGsnrSignal;
    simsignal_t receivedOsnrSignal;
    simsignal_t osnrMarginSignal;
    simsignal_t rxRejectedSignal;
    simsignal_t fecFailureSignal;
    simsignal_t deliveredBitrateSignal;
    simsignal_t opticalAlarmSignal;
    simsignal_t opticalStateSignal;
    simsignal_t opticalTcaSignal;
    simsignal_t preFecBerSignal;
    cPar *preFecBerLimit;
    cPar *preFecBerTcaHigh;
    cPar *preFecBerTcaLow;
    bool berTcaRaised_ = false;

    // Operational state of the OTSi interface on the line port: out of service while
    // the received frames cannot be decoded (OSNR, CD, PMD or power out of spec)
    bool interfaceInService_ = true;

    // Loss of light on the line port (portLossOfLight). The port is armed once
    // light is seen inside the receiver window; an armed port that goes dark
    // raises the alarm. Retuning the receiver disarms it (new service).
    LaserStatusMaintainer inputLaserStatus_;  // payload lasers lit at the input
    bool lightArmed_ = false;
    bool lossOfLightRaised_ = false;
    bool lossOfLightAlarm_ = true;            // false on a port that carries several channels (sliceable)

    virtual bool hasLightInWindow() const;
    virtual void updateLossOfLight();
    virtual void emitLossOfLight(bool raise);
    virtual void updateInterfaceState(bool inService);
    /// Raise or clear the pre-FEC BER TCA for a measured value
    virtual void updateBerTca(double ber);
    virtual std::string interfaceName() const;

    virtual void initialize(int stage) override;
    virtual void handleMessageWhenUp(cMessage *message) override;

    virtual void sendToUpperLayer(Packet *packet);

    virtual void receivePacketStart(cPacket *packet, cGate *gate, bps datarate);
    virtual void receivePacketEnd(cPacket *packet, cGate *gate, bps datarate, bool corrupted);
    virtual void receivePacketProgress(cPacket *packet, cGate *gate, bps datarate, b position, simtime_t timePosition, b extraProcessableLength, simtime_t extraProcessableDuration);

    /// False when GNPy has no metrics for the signal's demand (its lightpath is gone).
    virtual bool applyGnpyMetrics(OpticalSignal *signal);
    virtual RejectReason checkAcceptance(const OpticalSignal *signal) const;
    virtual bool isInRxWindow(double centerTHz, double bandwidthTHz) const;
    /// Line monitoring: received OSNR, margin and the pre-FEC BER PM (and its TCA). NaN without mode QoT
    virtual double monitorQoT(const OpticalSignal *signal);
    /// true if the frame's OSNR is below the mode's required OSNR (only with mode QoT)
    virtual bool isUncorrectable(const OpticalSignal *signal);

    virtual double computeBandwidthGHz() const;

  public:
    virtual double getRxCentralFrequency() const { return rxCentralFrequency->doubleValue(); }
    virtual double getRxBandwidth() const { return computeBandwidthGHz(); }
    virtual double getRxSensitivity() const { return rxSensitivity->doubleValue(); }
    virtual void setRxCentralFrequency(double frequency);
    /// The line port is no longer provisioned: its alarms and TCA clear and loss of light is
    /// not reported until it is provisioned again
    virtual void deprovision();
    virtual void setRxSensitivity(double sensitivity) { rxSensitivity->setDoubleValue(sensitivity); }
    virtual void setMaxInputPower(double power) { maxInputPower->setDoubleValue(power); }
    virtual void setPreFecBerLimit(double ber) { preFecBerLimit->setDoubleValue(ber); }
    virtual void setPreFecBerTca(double high, double low);
    virtual void setModulationFormat(const std::string &format);
    virtual void setBaudRate(double baud) { baudRate->setDoubleValue(baud); }

    virtual bool supportsPacketStreaming(const cGate *gate) const override { return gate == inputGate; }
};

#endif /* OPTICAL_DESTREAMING_RECEIVER_H_ */
