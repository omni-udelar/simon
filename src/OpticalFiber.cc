//
// OMNeT Optical Network Simulator
//

#include "OpticalFiber.h"

#include "common/PhysicalConstants.h"
#include "messages/OpticalSignal_m.h"

#include <algorithm>
#include <cstring>
#include <cstdio>

#ifdef GNPY_INTEGRATION
#include "gnpy/GnpyModule.h"
#include "common/elementAccess.h"
#endif

Define_Channel(OpticalFiber);

void OpticalFiber::initialize()
{
    cDatarateChannel::initialize();
    setMode(UNCHECKED);
    length = par("length").doubleValue();
    propagationSpeed = par("propagationSpeed").doubleValue();
    attenuationPerKm = par("attenuationPerKm").doubleValue();
    nominalAttenuationPerKm_ = attenuationPerKm;
    setDelay(length / propagationSpeed);
    cut_ = par("disabled").boolValue();
    fiberStateChangedSignal = registerSignal("fiberStateChanged");
    channelSignalsStatus.setOwnershipCallbacks(
        [this](LaserStatus *obj) { take(obj); },
        [this](LaserStatus *obj) { drop(obj); }
    );

#ifdef GNPY_INTEGRATION
    // The GNPy module is resolved whenever its path is set: physical changes
    // (attenuation, cut) are always reported to the channel model, while the
    // packet-time power/GSNR lookup is only done when gnpyEnabled is true.
    std::string gnpyPath = par("gnpyModule").stdstringValue();
    if (!gnpyPath.empty()) {
        cModule *srcMod = getSourceGate()->getOwnerModule();
        gnpyState_ = dynamic_cast<GnpyModule*>(srcMod->findModuleByPath(gnpyPath.c_str()));
    }
    if (gnpyState_) {
        cGate *srcGate = getSourceGate(), *dstGate = srcGate->getNextGate();
        cModule *srcOwner = srcGate->getOwnerModule(), *dstOwner = dstGate->getOwnerModule();
        // the same uid as GnpyModule's lightpath elements
        elementUid_ = makeFiberUid(srcOwner, srcGate->getFullName(), dstOwner, dstGate->getFullName());
        if (par("gnpyEnabled").boolValue())
            gnpyModule_ = gnpyState_;
        EV_INFO << "OpticalFiber [GNPy]: uid='" << elementUid_ << "'" << endl;
    }
#endif
}

void OpticalFiber::handleParameterChange(const char *parname)
{
    cDatarateChannel::handleParameterChange(parname);

    // Only react to runtime changes (e.g. from the ScenarioManager), not to
    // parameter assignments done while the network is being set up.
    if (!parname || !initialized())
        return;

    if (strcmp(parname, "attenuationPerKm") == 0) {
        double newAttenuation = par("attenuationPerKm").doubleValue();
        if (newAttenuation == attenuationPerKm)
            return;
        EV_INFO << "OpticalFiber " << getFullPath() << ": attenuation changed "
                << attenuationPerKm << " -> " << newAttenuation << " dB/km" << endl;
        attenuationPerKm = newAttenuation;
        // The light keeps flowing: the receiving side sees every lit channel
        // (and the OSC) with the new power.
        if (!cut_)
            notifyReceiverLaserStatus(true);
        emit(fiberStateChangedSignal, getReportedLoss());
#ifdef GNPY_INTEGRATION
        if (gnpyState_)
            gnpyState_->updateFiberAttenuation(elementUid_, attenuationPerKm, nominalAttenuationPerKm_);
#endif
    }
    else if (strcmp(parname, "disabled") == 0) {
        bool newCut = par("disabled").boolValue();
        if (newCut == cut_)
            return;
        cut_ = newCut;
        EV_INFO << "OpticalFiber " << getFullPath() << ": fiber "
                << (cut_ ? "CUT" : "REPAIRED") << ", notifying receiver about "
                << channelSignalsStatus.getStatusVector().size() << " channel(s)" << endl;
        // On a cut the receiving side loses the light of every lit channel;
        // on repair the channels still lit upstream reappear.
        notifyReceiverLaserStatus(!cut_);
        emit(fiberStateChangedSignal, getReportedLoss());
#ifdef GNPY_INTEGRATION
        if (gnpyState_)
            gnpyState_->setElementState(elementUid_, !cut_);
#endif
    }
}

void OpticalFiber::notifyReceiverLaserStatus(bool isOn)
{
    cGate *srcGate = getSourceGate();
    cGate *dstGate = srcGate ? srcGate->getNextGate() : nullptr;
    if (!dstGate)
        return;

    // A channel cannot send() on its own: deliver the status directly to the
    // gate after this channel, the same way cGate::deliver() does for regular
    // traffic once the channel has processed it. The disabled channel itself
    // is bypassed, otherwise the notification would be discarded.
    //
    // The send is reported to the user interface exactly as cSimpleModule::send()
    // and cGate::deliver() do (beginSend, hop over this channel, endSend):
    // Qtenv's log buffer and message animator require every delivery to be
    // enclosed in beginSend()/endSend(), and crash otherwise (only visible
    // with animation/logging on, i.e. not in Express mode or Cmdenv).
    // The tracked statuses hold the power at the fiber input: the delivered
    // copies carry the power after this span, as regular traffic does.
    cChannel::Result hop;
    hop.delay = getDelay();
    double attenuation = calculateAttenuation();
    for (const LaserStatus *status : channelSignalsStatus.getStatusVector()) {
        LaserStatus *msg = status->dup();
        msg->setIsOn(isOn);
        msg->setPower(status->getPower() - attenuation);
        msg->setSentFrom(srcGate->getOwnerModule(), srcGate->getId(), simTime());
        EVCB.beginSend(msg, SendOptions::DEFAULT);
        EVCB.messageSendHop(msg, srcGate, hop);
        if (!dstGate->deliver(msg, SendOptions::DEFAULT, simTime() + hop.delay))
            delete msg;
        else
            EVCB.endSend(msg);
    }
}

double OpticalFiber::getReportedLoss() const
{
    return cut_ ? -1.0 : calculateAttenuation();
}

cChannel::Result OpticalFiber::processMessage(cMessage *msg, const SendOptions &options, simtime_t t)
{
    cChannel::Result result = cDatarateChannel::processMessage(msg, options, t);

    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        // Keep tracking what is lit upstream even while cut, so the receiver
        // can be told which channels reappear when the fiber is repaired.
        channelSignalsStatus.updateLaserStatus(laserStatus);
    }

    if (cut_) {
        // Fiber cut: no light reaches the receiving side
        result.discard = true;
        return result;
    }

    OpticalSignal *opticalSignal = check_and_cast<OpticalSignal *>(msg);

    EV << "OpticalFiber:: Channel processing result - Delay: " << result.delay
       << "s, Duration: " << result.duration
       << "s, Remaining Duration: " << result.remainingDuration << endl;

#ifdef GNPY_INTEGRATION
    // Use GNPy per-element metrics for accurate power and GSNR (skip for LaserStatus control messages)
    if (gnpyModule_ && !dynamic_cast<LaserStatus *>(msg)) {
        int demandId = opticalSignal->getDemandId();
        if (demandId >= 0) {
            auto fiberResult = gnpyModule_->queryFiberResult(demandId, elementUid_);
            if (fiberResult.valid) {
                opticalSignal->setPower(fiberResult.power_dBm);
                opticalSignal->setGsnr_db(fiberResult.gsnr_dB);
                opticalSignal->setQotValid(true);
                EV_INFO << "OpticalFiber [GNPy]: demand=" << demandId
                        << " power=" << fiberResult.power_dBm << " dBm"
                        << " GSNR=" << fiberResult.gsnr_dB << " dB" << endl;
                return result;
            }
        }
    }
#endif

    // Simple attenuation (fallback when GNPy not available or no metrics found)
    double attenuation = calculateAttenuation();

    double power = opticalSignal->getPower();
    opticalSignal->setPower(power - attenuation);

    EV << "OpticalFiber:: Packet transmission on wavelength " << SPEED_OF_LIGHT / opticalSignal->getCentralFrequency() << "Hz with updated power " << opticalSignal->getPower() << "dBm" << endl;
    return result;
}

double OpticalFiber::calculateAttenuation() const
{
    // Basic attenuation calculation
    return attenuationPerKm * length;
}

void OpticalFiber::finish() {
    // Memory cleanup is handled by the destructor
}

void OpticalFiber::refreshDisplay() const
{
    if (cut_) {
        getDisplayString().setTagArg("ls", 0, "red");
        getDisplayString().setTagArg("ls", 2, "da");
        getDisplayString().setTagArg("t", 0, "CUT");
        return;
    }
    if (getDisplayString().containsTag("ls") && strcmp(getDisplayString().getTagArg("ls", 0), "red") == 0)
        getDisplayString().removeTag("ls");

    // Label the payload channels only (the OSC is always lit on line fibers)
    auto statuses = channelSignalsStatus.getStatusVector();
    statuses.erase(std::remove_if(statuses.begin(), statuses.end(),
                                  [](const LaserStatus *s) { return s->isOsc(); }),
                   statuses.end());
    if (statuses.empty()) {
        getDisplayString().setTagArg("t", 0, "");
        return;
    }

    std::sort(statuses.begin(), statuses.end(),
              [](const LaserStatus *a, const LaserStatus *b) {
                  return a->getCentralFrequency() < b->getCentralFrequency();
              });

    const size_t maxShown = 6;
    std::string label;
    char buf[64];

    for (size_t i = 0; i < std::min(statuses.size(), maxShown); ++i) {
        if (i > 0)
            label += ", ";
        double thz = statuses[i]->getCentralFrequency();
        std::snprintf(buf, sizeof(buf), "%.3f", thz);
        label += buf;
    }

    if (statuses.size() > maxShown) {
        std::snprintf(buf, sizeof(buf), " … (+%zu more)", statuses.size() - maxShown);
        label += buf;
    }

    label += " THz";
    getDisplayString().setTagArg("t", 0, label.c_str());
}
