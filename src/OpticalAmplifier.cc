//
// OMNeT Optical Network Simulator
//
// OpticalAmplifier.cc — EDFA handleMessage implementation.
//
// In GNPy mode: queries GnpyModule for pre-computed gain and GSNR per demand.
// In simple mode: applies flat gainTarget_dB_ gain only.
//

#include "OpticalAmplifier.h"
#include "messages/OpticalSignal_m.h"
#include "common/OtsPortMonitor.h"
#include <cmath>

#ifdef GNPY_INTEGRATION
#include "gnpy/GnpyModule.h"
#endif

using namespace inet;

Define_Module(OpticalAmplifier);

void OpticalAmplifier::initialize()
{
    gainTarget_dB_  = par("gainTarget").doubleValue();
    noiseFigure_dB_ = par("noiseFigure").doubleValue();

    outputPowerSignal_ = registerSignal("outputPower");
    gsnrSignal_        = registerSignal("gsnr");
    opticalAlarmSignal_ = registerSignal(OPTICAL_ALARM_SIGNAL_NAME);
    opticalPmSignal_ = registerSignal(OPTICAL_PM_SIGNAL_NAME);

    // Each input terminates the OSC of the span before this amplifier, and
    // each output launches the OSC of the next span (once the fibers are
    // initialized, hence the timer).
    oscMonitors_.assign(gateSize("in"), OtsPortMonitor());
    inputLaserStatus_.resize(gateSize("in"));
    oscFrequency_ = par("oscFrequency").doubleValue();
    oscLaunchPower_ = par("oscLaunchPower").doubleValue();
    oscLaunchTimer_ = new cMessage("oscLaunch");
    scheduleAt(simTime(), oscLaunchTimer_);

    // INET streaming support
    setTxUpdateSupport(true);
    for (int i = 0; i < gateSize("in"); i++) {
        gate("in", i)->setDeliverImmediately(true);
    }

#ifdef GNPY_INTEGRATION
    // Resolve GnpyModule pointer for packet-time queries.
    cModule *gnpyMod = findModuleByPath(par("gnpyModule").stdstringValue().c_str());
    if (gnpyMod) {
        gnpyModule_ = dynamic_cast<GnpyModule *>(gnpyMod);
        if (gnpyModule_)
            elementUid_ = "edfa " + std::string(getParentModule()->getFullName());
    }
#endif
}

OpticalAmplifier::~OpticalAmplifier()
{
    for (auto &statuses : inputLaserStatus_)
        statuses.clear();
    cancelAndDelete(oscLaunchTimer_);
}

void OpticalAmplifier::launchOsc()
{
    for (int i = 0; i < gateSize("out"); i++) {
        if (!gate("out", i)->isPathOK())
            continue;
        auto *osc = new LaserStatus("osc-on");
        osc->setIsOsc(true);
        osc->setIsOn(true);
        osc->setCentralFrequency(oscFrequency_);
        osc->setBandwidth(0);
        osc->setPower(oscLaunchPower_);
        send(osc, "out", i);
        emitOscPower(this, opticalPmSignal_, "out[" + std::to_string(i) + "]", true, oscLaunchPower_);
    }
}

void OpticalAmplifier::handleMessage(cMessage *msg)
{
    if (msg == oscLaunchTimer_) {
        launchOsc();
        return;
    }

    if (auto laserStatus = dynamic_cast<LaserStatus *>(msg)) {
        int gateIndex = msg->getArrivalGate()->getIndex();
        if (laserStatus->isOsc()) {
            // The OSC of the previous span ends here (OTS termination). The
            // OSC of the next span is independent and stays lit.
            std::string port = "in[" + std::to_string(gateIndex) + "]";
            emitOtsTransitions(this, opticalAlarmSignal_, oscMonitors_[gateIndex].onOscStatus(laserStatus),
                               getFullName(), port);
            if (laserStatus->isOn())
                emitOscPower(this, opticalPmSignal_, port, false, laserStatus->getPower());
            delete msg;
            return;
        }
        // Payload laser status: instantaneous, amplified with the target gain
        inputLaserStatus_[gateIndex].updateLaserStatus(laserStatus);
        laserStatus->setPower(laserStatus->getPower() + gainTarget_dB_);
        send(msg, "out", gateIndex);
        return;
    }

    auto *signal = dynamic_cast<OpticalSignal *>(msg);
    if (!signal) {
        EV_WARN << "OpticalAmplifier: received non-OpticalSignal message, forwarding" << endl;
        int gateIndex = msg->getArrivalGate()->getIndex();
        send(msg, "out", gateIndex);
        return;
    }

    // --- Apply amplification ---
    double inputPower_dBm = signal->getPower();

#ifdef GNPY_INTEGRATION
    if (gnpyModule_) {
        int demandId = signal->getDemandId();
        auto result = gnpyModule_->queryEdfaResult(demandId, elementUid_);
        if (result.valid) {
            // Adopt GNPy's actual post-amplification power at this EDFA node.
            // The effective gain is implicit in the output power; the configured
            // gainTarget (NED param) is what was fed to GNPy as the target.
            signal->setPower(result.power_dBm);
            signal->setGsnr_db(result.gsnr_dB);
            signal->setQotValid(true);

            emit(outputPowerSignal_, result.power_dBm);
            emit(gsnrSignal_, result.gsnr_dB);

            EV_INFO << "OpticalAmplifier [GNPy]: demand=" << demandId << " "
                    << inputPower_dBm << " dBm → " << result.power_dBm << " dBm"
                    << " (effective gain=" << (result.power_dBm - inputPower_dBm) << " dB,"
                    << " GSNR=" << result.gsnr_dB << " dB)" << endl;
        }
    }
    else
#endif
    {
        // Simplified model: apply flat gain, no noise modeling
        double outputPower_dBm = inputPower_dBm + gainTarget_dB_;
        signal->setPower(outputPower_dBm);

        emit(outputPowerSignal_, outputPower_dBm);

        EV_INFO << "OpticalAmplifier [simple]: "
                << inputPower_dBm << " dBm -> " << outputPower_dBm << " dBm"
                << " (gain=" << gainTarget_dB_ << " dB)" << endl;
    }

    // --- Relay with streaming protocol ---
    int gateIndex = msg->getArrivalGate()->getIndex();
    auto txKey = std::make_pair(gateIndex, signal->getCentralFrequency());

    if (!signal->isUpdate()) {
        // This is the start of the transmission
        auto dup = signal->dup();
        txid_t outId = dup->getId();
        activeTxIds_[txKey] = outId;
        send(dup, SendOptions().duration(signal->getDuration()).transmissionId(outId), gate("out", gateIndex));
    } else {
        // This is the end of the transmission
        auto it = activeTxIds_.find(txKey);
        if (it != activeTxIds_.end()) {
            send(signal->dup(), SendOptions().duration(signal->getDuration()).finishTx(it->second), gate("out", gateIndex));
            activeTxIds_.erase(it);
        }
    }
    delete msg;
}

void OpticalAmplifier::handleParameterChange(const char *parname)
{
    // A runtime change (ScenarioManager), not the assignment at set-up
    if (parname && strcmp(parname, "gainTarget") == 0 && initialized())
        setGain(par("gainTarget").doubleValue());
}

void OpticalAmplifier::setGain(double gain_dB)
{
    Enter_Method("setGain");
    if (gain_dB == gainTarget_dB_)
        return;
    gainTarget_dB_ = gain_dB;
    EV_INFO << "OpticalAmplifier: gain set to " << gain_dB << " dB" << endl;

#ifdef GNPY_INTEGRATION
    // The data plane's QoT follows: GNPy re-evaluates (at this time, before the statuses below arrive)
    if (gnpyModule_)
        gnpyModule_->updateEdfaGain(elementUid_, gain_dB);
#endif
    // The channels keep flowing with the new power: the receivers measure them again
    for (int i = 0; i < (int)inputLaserStatus_.size(); i++)
        for (const LaserStatus *status : inputLaserStatus_[i].getStatusVector()) {
            LaserStatus *out = status->dup();
            out->setPower(status->getPower() + gainTarget_dB_);
            send(out, "out", i);
        }
}
