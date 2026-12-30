//
// OMNeT Optical Network Simulator
//

#ifndef OPTICAL_STREAMING_TRANSMITTER_H_
#define OPTICAL_STREAMING_TRANSMITTER_H_

#include "oos_features.h"

#include <omnetpp.h>

#include "common.h"
#include "inet/common/packet/Packet.h"
#include "inet/protocolelement/transceiver/base/StreamingTransmitterBase.h"
#include "rsa/Modulation.h"

using namespace omnetpp;
using namespace inet;

#ifdef GNPY_INTEGRATION
class GnpyModule;  // Forward declaration
#endif

/// @brief Optical transmitter of for generating optical signals, sends
/// the signal start and end separately. Strongly based on the inet::StreamingTransmitterBase
/// implementation using the OpticalSignal message.
class OpticalStreamingTransmitter : public StreamingTransmitterBase
{
  protected:
    cPar *txPower;
    cPar *txCentralFrequency;  // THz

    cPar *baudRate;
    cPar *rollOff;
    cPar *modulationFormat; // TODO: Implement the modulation format usage

    simsignal_t transmittedPowerSignal;

    // Tracks whether the laser is currently emitting (i.e. a LaserStatus(on)
    // has been sent downstream and not yet revoked). Used by
    // setTxCentralFrequency to decide whether to re-emit LaserStatus when the
    // frequency changes after startup.
    bool laserOn_ = false;
    // The line port is provisioned (an OTSi interface exists): the laser is lit while the
    // transmitter is up. An unprovisioned port is dark and drops the frames it is given.
    bool provisioned_ = false;
    double defaultTxPowerDbm_ = 0;   // the port's own launch power, restored on deprovisioning

    // Per-demand tracking
    int demandId_ = -1;
    double configuredDatarate_ = 0;  // bps; 0 = derive from baud rate and modulation

#ifdef GNPY_INTEGRATION
    GnpyModule* gnpyModule_ = nullptr;  // Cached pointer to GNPy service module
    std::string elementUid_;              // This transmitter's GNPy element UID
#endif

    virtual void initialize(int stage) override;

    virtual void handleMessageWhenUp(cMessage *message) override;
    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;

    virtual Signal *encodePacket(Packet *packet) override;
    virtual void startTx(Packet *packet);
    virtual bps computeDerivedDatarate() const;
    virtual double computeBandwidthGHz() const;
    virtual void prepareSignal(Signal *signal) override; // Dont clear Packet Tags for OTN Tags (In opposite to PacketTransmitterBase)
    virtual void endTx();
    virtual void abortTx() override;
    /// Announces the laser downstream (on, or off at the current frequency)
    virtual void sendLaserStatus(bool on);

  public:
    virtual double getTxCentralFrequency() const { return txCentralFrequency->doubleValue(); }
    virtual double getTxBandwidth() const { return computeBandwidthGHz(); }
    virtual double getTxPower() const { return txPower->doubleValue(); }
    virtual void setTxCentralFrequency(double frequency);
    /// Sets the launch power (dBm): the QoT model follows and a lit laser is re-announced
    virtual void setTxPower(double power);
    /// Lights the laser of a provisioned port, or darkens it
    virtual void setLaserOn(bool on);
    virtual bool isLaserOn() const { return laserOn_; }
    /// The port is no longer provisioned: laser off, no demand, its own launch power again
    virtual void deprovision();
    /// The port's own launch power again (a provisioned one is removed)
    virtual void restoreDefaultTxPower() { setTxPower(defaultTxPowerDbm_); }
    virtual void setModulationFormat(const std::string &format) { modulationFormat->setStringValue(format.c_str()); }
    virtual void setBaudRate(double baud) { baudRate->setDoubleValue(baud); }
    virtual void setTxOsnr(double osnrDb) { par("txOsnr").setDoubleValue(osnrDb); }
    /// Rate the frames leave at, set by the transponder from what its framing carries
    virtual void setDatarate(double bitsPerSecond) { configuredDatarate_ = bitsPerSecond; }

    virtual void setDemandId(int id) { demandId_ = id; }
    virtual int getDemandId() const { return demandId_; }

    virtual bool supportsPacketStreaming(const cGate *gate) const override { return gate == outputGate; }
    /// Busy while transmitting. The line has no transmission channel (ROADM ports take none).
    virtual bool canPushSomePacket(const cGate *gate) const override { return !isTransmitting(); }
    virtual void pushPacket(Packet *packet, const cGate *gate) override;
};

#endif /* OPTICAL_STREAMING_TRANSMITTER_H_ */
