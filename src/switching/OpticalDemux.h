//
// OMNeT Optical Network Simulator
//

#ifndef __OPTICAL_DEMUX_H
#define __OPTICAL_DEMUX_H

#include <omnetpp.h>
#include <map>
#include <vector>

#include "common/LaserStatusMaintainer.h"
#include "common/OtsPortMonitor.h"
#include "messages/OpticalSignal_m.h"

#include "inet/common/SimpleModule.h"
#include "inet/common/lifecycle/ModuleOperations.h"
#include "inet/common/lifecycle/OperationalMixin.h"

using namespace omnetpp;
using namespace inet;

extern template class inet::OperationalMixin<inet::SimpleModule>;

/*
 * @class OpticalDemux
 * @brief This class implements an optical demultiplexer for optical signals,
 *  it mantains a set of filters corresponding to each filters, which allows
 *  the selection of a subset of channels from the input signal.
 */
class OpticalDemux : public OperationalMixin<inet::SimpleModule>
{
  public:
    virtual ~OpticalDemux();

  protected:
    unsigned numOutputs; // Number of output ports per input port

    std::pair<double, double> *filters = nullptr;  // (centerFreq THz, bandwidth THz)
    LaserStatusMaintainer inputLaserStatus;
    // Track output transmissionId per output gate for streaming finishTx
    std::map<unsigned, txid_t> activeTxIds_;

    simsignal_t totalReceivedPowerSignal;
    simsignal_t droppedWhenDownSignal;
    simsignal_t opticalAlarmSignal;
    simsignal_t opticalPmSignal;

    // OSC receiver of the span ending at this degree (OTS port)
    OtsPortMonitor oscMonitor;

    /** @brief Terminate an OSC status and report the OTS alarm transitions */
    void handleOsc(const LaserStatus *osc);
    // Channels (centerFreq THz, bandwidth GHz) lit at the input when the node went down
    std::vector<std::pair<double, double>> litWhenStopped_;

    /** @brief Send a copy of a laser status to every output whose filter contains it */
    void forwardLaserStatusToFilters(const LaserStatus *laserStatus);
    void rememberLitChannels();
    std::vector<simsignal_t> channelReceivedPowerSignals;

    virtual void initialize(int stage) override;

    virtual void handleMessageWhenUp(cMessage *msg) override;
    virtual void handleMessageWhenDown(cMessage *msg) override;

    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;

    virtual bool isInitializeStage(int stage) const override { return stage == INITSTAGE_LOCAL; }
    virtual bool isModuleStartStage(int stage) const override { return stage == ModuleStartOperation::STAGE_LOCAL; }
    virtual bool isModuleStopStage(int stage) const override { return stage == ModuleStopOperation::STAGE_LOCAL; };

    virtual void finish() override;

  public:
    /**
     * @brief Configure an output of the demultiplexer to select a specific signal
     * @param centerFreqTHz Central frequency of the filter in THz
     * @param bandwidthTHz Bandwidth of the filter in THz
     * @return Index of the output port configured, or numOutputs if no free filter
     */
    virtual unsigned setFilter(double centerFreqTHz, double bandwidthTHz);

    /**
     * @brief Clear the filter of a specific output port
     * @param outputPort Index of the output port to clear the filter for
     */
    virtual void clearFilter(unsigned outputPort);

    /**
     * @brief Check if a filter is in use for a specific output port
     * @param outputPort Index of the output port to check
     * @return true if the filter is in use, false otherwise
     */
    virtual bool isFilterInUse(unsigned outputPort);
};

#endif // __OPTICAL_DEMUX_H
