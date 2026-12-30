//
// OMNeT Optical Network Simulator
//

#ifndef __COMMON_PERFORMANCEMONITOR_H
#define __COMMON_PERFORMANCEMONITOR_H

#include <omnetpp.h>

#include <chrono>
#include <cstdint>
#include <fstream>

using namespace omnetpp;

class BaseController;

/**
 * Logs the resource usage of the simulation and its load to a CSV, and the latency of each QoT
 * check to another (see the NED file for the columns). It only observes: no other module knows it is there.
 */
class PerformanceMonitor : public cSimpleModule, public cListener
{
  public:
    virtual ~PerformanceMonitor();

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;
    virtual void preDelete(cComponent *root) override;

    /// transmissionStarted, from every transmitter: the optical ones are counted
    virtual void receiveSignal(cComponent *source, simsignal_t signal, cObject *obj, cObject *details) override;
    /// deliveredBitrate, from the optical receivers: one per error-free frame.
    /// qotDecisionTime, from the controller: one per QoT check
    virtual void receiveSignal(cComponent *source, simsignal_t signal, double value, cObject *details) override;

  private:
    using Clock = std::chrono::steady_clock;

    BaseController *controller_ = nullptr;
    cMessage *sampleTimer_ = nullptr;
    simtime_t sampleInterval_;
    std::ofstream csv_;
    std::ofstream qotDecisionsCsv_;
    simsignal_t qotDecisionTimeSignal_;

    Clock::time_point wallStart_;
    double cpuStart_ = 0.0;
    int64_t txFrames_ = 0;
    int64_t txBits_ = 0;
    int64_t rxFrames_ = 0;

    std::ofstream openCsv(const char *parameter, const char *header);
    void sample();
    int activeLightpaths() const;
};

#endif
