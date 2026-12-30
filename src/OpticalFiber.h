//
// OMNeT Optical Network Simulator
//

#ifndef __OPTICALFIBER_H
#define __OPTICALFIBER_H

#include <omnetpp.h>

#include "common/LaserStatusMaintainer.h"
#include "oos_features.h"

using namespace omnetpp;

#ifdef GNPY_INTEGRATION
class GnpyModule;
#endif

/**
 * OpticalFiber implements a basic optical fiber channel that supports
 * multiple wavelengths without collision checking. Extends a datarate
 * channel for it to be compatible with the streaming INET modules.
 */
class OpticalFiber : public cDatarateChannel
{
  public:
    virtual ~OpticalFiber() { channelSignalsStatus.clear(); }

    bool isCut() const { return cut_; }

  private:
    double length;
    double propagationSpeed;
    double attenuationPerKm;
    double nominalAttenuationPerKm_ = 0; // at network setup (GNPy: extra loss of a span)
    bool cut_ = false; // true while the channel is disabled (fiber cut)

    // Lasers currently lit at the fiber input (tracked even while cut, so the
    // light can be restored downstream when the fiber is repaired)
    LaserStatusMaintainer channelSignalsStatus;

    simsignal_t fiberStateChangedSignal;

#ifdef GNPY_INTEGRATION
    GnpyModule *gnpyModule_ = nullptr; // packet-time QoT lookup (only if gnpyEnabled)
    GnpyModule *gnpyState_ = nullptr;  // physical-state notifications (whenever gnpyModule is set)
    std::string elementUid_;
#endif

  protected:
    virtual void initialize() override;

    virtual void handleParameterChange(const char *parname) override;

    virtual cChannel::Result processMessage(cMessage *msg, const SendOptions &options, simtime_t t) override;

    /**
     * @brief Deliver a LaserStatus for every lit channel (payload and OSC)
     *  directly to the receiving side of the fiber, bypassing the channel
     *  (it may be disabled). Used on cut/repair and when the attenuation
     *  changes; the delivered power includes the current span loss.
     * @param isOn Laser state reported to the receiver
     */
    virtual void notifyReceiverLaserStatus(bool isOn);

    /** @brief Current span loss in dB, or -1 when the fiber is cut */
    virtual double getReportedLoss() const;

    virtual double calculateAttenuation() const;

    virtual void finish() override;

    virtual void refreshDisplay() const override;
};

#endif
