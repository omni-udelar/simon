//
// OMNeT Optical Network Simulator
//

#include "common/PerformanceMonitor.h"

#include "controller/BaseController.h"
#include "inet/common/Simsignals.h"
#include "messages/OpticalSignal_m.h"

#include <cmath>
#include <ctime>
#include <filesystem>
#include <string>

Define_Module(PerformanceMonitor);

namespace {

const char *const DELIVERED_BITRATE = "deliveredBitrate";   // OpticalDestreamingReceiver

double cpuSeconds()
{
    return (double)std::clock() / CLOCKS_PER_SEC;
}

/// Resident memory of the process, in MB: now (VmRSS) and its high-water mark (VmHWM).
/// Not getrusage(): its ru_maxrss survives exec, so it can report the launcher's peak.
void readMemory(double &rssMb, double &peakMb)
{
    rssMb = peakMb = NAN;
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("VmRSS:", 0) == 0)
            rssMb = std::stod(line.substr(6)) / 1024;   // kB
        else if (line.rfind("VmHWM:", 0) == 0)
            peakMb = std::stod(line.substr(6)) / 1024;
    }
}

} // namespace

PerformanceMonitor::~PerformanceMonitor()
{
    cancelAndDelete(sampleTimer_);
}

void PerformanceMonitor::initialize()
{
    wallStart_ = Clock::now();
    cpuStart_ = cpuSeconds();

    controller_ = check_and_cast<BaseController *>(getModuleByPath(par("controllerModule")));
    sampleInterval_ = par("sampleInterval");
    if (sampleInterval_ <= SIMTIME_ZERO)
        throw cRuntimeError("sampleInterval must be positive");

    csv_ = openCsv("csvFile", "sim_time_s,wall_s,cpu_s,events,rss_mb,peak_rss_mb,active_lightpaths,tx_frames,tx_bits,rx_frames");
    qotDecisionsCsv_ = openCsv("qotDecisionsCsvFile", "sim_time_s,active_lightpaths,rss_mb,decision_us");

    getSystemModule()->subscribe(inet::transmissionStartedSignal, this);
    getSystemModule()->subscribe(DELIVERED_BITRATE, this);
    qotDecisionTimeSignal_ = registerSignal("qotDecisionTime");   // RmsaController
    getSystemModule()->subscribe(qotDecisionTimeSignal_, this);

    sampleTimer_ = new cMessage("sample");
    scheduleAt(simTime(), sampleTimer_);
}

std::ofstream PerformanceMonitor::openCsv(const char *parameter, const char *header)
{
    std::filesystem::path path(par(parameter).stdstringValue());
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream csv(path, std::ios::out | std::ios::trunc);
    if (!csv.is_open())
        throw cRuntimeError("Could not open '%s'", path.c_str());
    csv.precision(12);
    csv << header << "\n";
    return csv;
}

void PerformanceMonitor::handleMessage(cMessage *msg)
{
    sample();
    scheduleAfter(sampleInterval_, sampleTimer_);
}

void PerformanceMonitor::finish()
{
    sample();
    csv_.close();
    qotDecisionsCsv_.close();
}

void PerformanceMonitor::preDelete(cComponent *root)
{
    unsubscribeAll();
}

void PerformanceMonitor::receiveSignal(cComponent *source, simsignal_t signal, cObject *obj, cObject *details)
{
    if (auto frame = dynamic_cast<OpticalSignal *>(obj)) {
        txFrames_++;
        txBits_ += frame->getBitLength();
    }
}

void PerformanceMonitor::receiveSignal(cComponent *source, simsignal_t signal, double value, cObject *details)
{
    if (signal != qotDecisionTimeSignal_) {
        rxFrames_++;
        return;
    }
    double rssMb, peakMb;
    readMemory(rssMb, peakMb);
    qotDecisionsCsv_ << simTime() << "," << activeLightpaths() << "," << rssMb << "," << value << "\n";
    qotDecisionsCsv_.flush();
}

int PerformanceMonitor::activeLightpaths() const
{
    int active = 0;
    for (const auto &[id, demand] : controller_->getDemands())
        if (demand.up)
            active++;
    return active;
}

void PerformanceMonitor::sample()
{
    double wall = std::chrono::duration<double>(Clock::now() - wallStart_).count();
    double rssMb, peakMb;
    readMemory(rssMb, peakMb);
    csv_ << simTime() << "," << wall << "," << cpuSeconds() - cpuStart_ << "," << getSimulation()->getEventNumber() << ","
         << rssMb << "," << peakMb << "," << activeLightpaths() << "," << txFrames_ << "," << txBits_ << "," << rxFrames_ << "\n";
    csv_.flush();   // a run that is stopped keeps its rows
}
