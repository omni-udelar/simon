//
// OMNeT Optical Network Simulator
//

#ifndef __OPTICAL_MUX_H
#define __OPTICAL_MUX_H

#include <omnetpp.h>
#include <map>
#include <vector>

#include "common/LaserStatusMaintainer.h"
#include "messages/OpticalSignal_m.h"

#include "inet/common/lifecycle/ModuleOperations.h"
#include "inet/common/SimpleModule.h"
#include "inet/common/lifecycle/OperationalMixin.h"

using namespace omnetpp;
using namespace inet;

extern template class inet::OperationalMixin<inet::SimpleModule>;

/**
 * @class OpticalMux
 * @brief This class implements an optical multiplexer for optical signals,
 *  it outputs all the optical signals received from any of the inputs to a
 *  single output.
 *
 * The mux is the egress point of a WSS degree: when the node goes down it
 * aborts the transmissions in progress and announces the loss of light
 * (LaserStatus off) for every channel lit at its inputs.
 */
class OpticalMux : public OperationalMixin<inet::SimpleModule>
{
  public:
    virtual ~OpticalMux();

  protected:
    // A transmission currently being forwarded to the output
    struct ActiveTx {
        txid_t id;
        simtime_t startTime;
        OpticalSignal *signal; // copy of the forwarded start, used to abort it
    };

    unsigned numInputs;
    std::vector<bool> inputsInUse;
    // Output transmission per input gate for streaming finishTx
    std::map<int, ActiveTx> activeTxs_;
    // Lasers lit at each input
    LaserStatusMaintainer *inputLaserStatus = nullptr;

    simsignal_t droppedWhenDownSignal;
    simsignal_t opticalPmSignal;

    // Optical Supervisory Channel launched on the output (span start)
    double oscFrequency;      // THz
    double oscLaunchPower;    // dBm
    cMessage *oscLaunchTimer = nullptr;

    /** @brief Turn the OSC of the output span on or off */
    void sendOsc(bool isOn);

    virtual void initialize(int stage) override;
    virtual void handleMessageWhenUp(cMessage *msg) override;
    virtual void handleMessageWhenDown(cMessage *msg) override;
    virtual void finish() override;

    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;

    virtual bool isInitializeStage(int stage) const override { return stage == INITSTAGE_LOCAL; }
    virtual bool isModuleStartStage(int stage) const override { return stage == ModuleStartOperation::STAGE_LOCAL; }
    virtual bool isModuleStopStage(int stage) const override { return stage == ModuleStopOperation::STAGE_LOCAL; }

    /** @brief Abort the forwarded transmissions and turn off all output lasers */
    void shutdownOutput();
    void clearActiveTx(int gateIdx);

  public:
    /**
     * @brief Use a free input port for sending a signal
     * @return The index of the free input port used, or numInputs if no free input is available
     */
    virtual unsigned useFreeInput();

    /**
     * @brief Free a previously used input port
     * @param index The index of the input port to free
     */
    virtual void freeInput(unsigned index);
};

#endif // __OPTICAL_MUX_H
