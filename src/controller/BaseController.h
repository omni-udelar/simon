//
// OMNeT Optical Network Simulator
//

#ifndef __CONTROLLER_BASECONTROLLER_H
#define __CONTROLLER_BASECONTROLLER_H

#include "common/BuildTopology.h"
#include "common/NetworkState.h"
#include "controller/QoTEvaluator.h"
#include "rsa/ExplicitLightpath.h"
#include "rsa/LightpathAllocator.h"
#include "rsa/OperationalMode.h"
#include "rsa/RSATypes.h"
#include "southbound/AlarmTypes.h"
#include "southbound/SouthboundAPI.h"

#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace omnetpp;

/**
 * What every controller does: builds its view of the topology, talks to the devices
 * through the SouthboundAPI, keeps link and node state up to date from their alarms and
 * notifications, and keeps the service database: the demands, the lightpath of each one
 * and its configuration on the devices. Choosing a new demand's lightpath is left to the
 * subclass (routeDemand()).
 */
class BaseController : public cSimpleModule, public ISouthboundListener
{
  public:
    virtual ~BaseController();

    /// A demand as requested, and its lightpath
    struct DemandSpec {
        std::string src;
        std::string dst;
        double rateGbps = 0.0;
        double targetWidthGHz = 0.0;
        int startSlot = -1;                      // channel the controller picked for a retune, -1 = first fit
        simtime_t maxDelay = SIMTIME_ZERO;      // propagation delay bound, 0 = none
        std::vector<std::string> pinnedRoute;    // route chosen by an operator, empty = the controller's choice
        bool up = false;                         // currently has a lightpath
        simtime_t delay = SIMTIME_ZERO;          // propagation delay of its lightpath (if up)
        double lengthKm = 0.0;                   // length of its lightpath (if up)
        std::vector<std::string> route;          // nodes of its lightpath (if up): transponders and OXCs
        std::string lastResult;                  // outcome of the last (re)routing: routed, rejected, noPath, ...
        simtime_t bestAvailableDelay = -1;       // last failed routing: shortest delay available, -1 = no path at all

        // Explicit lightpath (a state of the network to reproduce): any of path, n/m and mode
        // makes the demand explicit. It is deployed as given, checked against the hardware only.
        bool hasExplicitPath = false;
        std::vector<NodePortSpec> explicitHops;  // switching nodes between the transponders ("node.N": out[N])
        bool hasExplicitSpectrum = false;
        int explicitN = 0;                       // G.694.1 centre: anchor + n·6.25 GHz
        int explicitM = 0;                       // G.694.1 width: m·12.5 GHz
        std::string explicitMode;                // operational mode, empty = the controller's choice
        bool rateGiven = false;                  // rateGbps was in the request
        /// Launch power both transmitters get (dBm). NaN: the ports' own. TX_POWER_DEFAULT: back
        /// to the ports' own on the next provisioning (a reroute drops a provisioned one).
        double txPowerDbm = NAN;
        /// ODUs of both line ports (<ODU> children, OpenROADM odu names; id: the ODU in its
        /// line port, 0 .. numODUPerOTU - 1). They replace the ports' ODUs while the demand is up
        /// and follow it on a reroute. Empty: the transponders' own layout.
        std::vector<ODUServiceConfig> odus;
        bool isExplicit() const { return hasExplicitPath || hasExplicitSpectrum || !explicitMode.empty(); }
    };
    const std::map<int, DemandSpec> &getDemands() const { return demands_; }

    // Read-only views for external observers (e.g. a live control/telemetry gateway)
    const NetworkState &getNetworkState() const { return networkState; }
    const TopologyData &getTopology() const { return builder.getTopology(); }

  protected:
    using Option = RSASelector::ViableOption;

    BuildTopology builder;
    /// Connections installed in the network, by connection id; written by the allocator
    NetworkState networkState;
    SouthboundAPI *southbound_ = nullptr;

    // --- Service database ---
    std::map<int, DemandSpec> demands_;
    /// The lightpaths of the demands: their spectrum on the links and their device steps
    LightpathAllocator allocator_;
    /// The QoT model of the data plane (GNPy), and QoT admission for the subclasses that use it
    QoTEvaluator qot_;

    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    /// The requests of a time configuration, in document order
    virtual void handleTimeConfig(cXMLElement *timeConfig);
    /// One request of a time configuration: <demand>, <offDemand>, <qot-lightpath>.
    /// false: not a request this controller handles (an error)
    virtual bool handleRequest(cXMLElement *request);
    /// A new demand: records it in the service database, then routeDemand()
    virtual void handleDemand(cXMLElement *request);
    /// A demand ends: its lightpath is torn down and it leaves the service database
    virtual void handleOffDemand(cXMLElement *request);
    /// Chooses and sets up the lightpath of a new demand, accepting or rejecting it
    virtual void routeDemand(int demandId, DemandSpec &spec) = 0;

    /// Deploys an explicit demand as given: the parts it leaves open are completed (a path from
    /// candidatePaths(), a mode both ends support, the first free spectrum), then the lightpath
    /// is checked against the hardware only (no reach, latency or QoT check, no policy) and
    /// set up. A broken path (link or node down) is set up too: the service starts out of service.
    virtual void provisionExplicit(int demandId, DemandSpec &spec);
    /// The paths an explicit demand with no path given may take, best first; none here (a
    /// controller with path computation offers its own)
    virtual std::vector<CandidatePath> candidatePaths(const DemandSpec &spec) { return {}; }

    /// Books the option for the demand and configures the devices (not the QoT model)
    virtual void activate(int demandId, const Option &option, const std::vector<PathStep> &steps);
    /// Books the option, configures the devices and registers the lightpath in the QoT model
    virtual void establish(int demandId, const Option &option, const char *trigger = "reroute");
    /// Device settings the controller adds to a new lightpath's steps before they are dispatched
    virtual void provisionSteps(std::vector<PathStep> &steps) {}
    /// Releases the demand's lightpath and removes it from the devices and the QoT model
    /// (the network is not re-evaluated). keepTransponders: only the cross-connects are deleted,
    /// the transponder ports stay provisioned and lit for the lightpath that replaces it (a
    /// reroute); releaseKeptPorts() then deletes the ones the new lightpath does not use.
    virtual void teardown(int demandId, bool keepTransponders = false);
    /// Deletes the transponder ports a teardown(keepTransponders) kept and the demand's
    /// current lightpath does not use
    void releaseKeptPorts(int demandId);
    /// The degradation policy (tear-down-weakest) took the demand's lightpath out of the QoT
    /// model when `trigger` was admitted: it is torn down on the devices and the demand is down
    virtual void tearDownForDegradation(int demandId, int trigger);

    /// The demand is accepted with this lightpath (statistics and decisions log)
    void recordAccepted(int demandId, const DemandSpec &spec, int optionsTried, const std::string &detail = "");
    /// The demand is rejected: reason is RMSA, QOT_*, PROVISIONING_FAILED, ... (statistics and
    /// decisions log); detail says what failed, in words
    void recordRejected(int demandId, DemandSpec &spec, const std::string &reason, int optionsTried,
                        const std::string &detail = "");

    simtime_t pathDelay(double lengthKm) const { return fiberDelayPerKm_ * lengthKm; }
    /// true if every OXC degree the path (and its paired backward path) crosses has a free channel
    bool oxcChannelsFree(const CandidatePath &path) const;
    /// Operational modes a demand endpoint's transponder supports ("tp" or "tp.N")
    std::set<std::string> supportedModes(const std::string &endpoint) const;
    /// A device refused a configuration (NACK): its state is as before the configuration. A
    /// refused lightpath is undone as a whole (released and deleted on every device) and its
    /// demand is down, rejected with PROVISIONING_FAILED.
    virtual void onConfigurationRefused(const PendingTransaction &tx, const std::string &reason);
    /// A link or node changed state: the connections crossing it (up: it is back in service)
    virtual void onConnectionsAffected(const std::vector<int> &connectionIds, bool up) {}

    // ISouthboundListener: notifications from the devices
    virtual void onAlarm(const AlarmNotification &alarm) override;
    virtual void onChangeNotification(const std::string &nodeId, const ChangeNotification &change) override;
    /// An interface of a device changed operational state (e.g. a transponder's OTSi on a QoT failure)
    virtual void onInterfaceStateChange(const std::string &nodeId, const std::string &interfaceName, OperationalState state);
    /// A device's PM crossed a threshold the controller provisioned
    virtual void onTca(const TcaNotification &tca) override;
    /// A device reported a PM value (OSC powers: the controller derives the span losses)
    virtual void onPm(const PmNotification &pm) override;

  public:
    /// Span loss of one fiber span (span i of a link ends at its i-th inline element, the last one at
    /// its destination), derived from the OSC power PMs at both ends (OpenROADM spanloss-current)
    struct SpanLoss {
        double outputDbm = NAN;      // OSC launch power at the span's start
        double inputDbm = NAN;       // OSC power received at its end
        double currentDb = NAN;      // outputDbm - inputDbm
        double baseDb = NAN;         // first measurement (commissioning)
        double engineeredDb = NAN;   // planning value (engineered-spanloss)
    };
    /// nullptr if not measured yet
    const SpanLoss *spanLoss(const Link *link, int span) const;
    /// The modules at the ends of a span, sorted, as "a-b"
    static std::string spanFiberName(const Link *link, int span);

  protected:
    /// A span's measured loss changed
    virtual void onSpanLossChange(Link *link, int span, const SpanLoss &loss) {}

    /// Connections installed on a link (or touching a node when link is null)
    std::vector<int> connectionsUsing(const Link *link, const std::string &node = "") const;
    /// true if a connection crosses a link (other than `except`) out of service or a node down
    bool connectionHasOtherFault(int connectionId, const Link *except) const;
    void logTopologyEvent(const std::string &node, const std::string &resource, const std::string &cause,
                          const std::string &severity, const Link *link, int span, const std::string &state,
                          const std::vector<int> &connections, const std::string &classification);
    static std::string linkName(const Link *link);

  private:
    simtime_t fiberDelayPerKm_;
    explicitlightpath::Grid grid_;                     // the network's spectral grid

    /// An explicit demand on one path and mode: the option, or the reason it is refused
    std::string explicitOption(const DemandSpec &spec, const CandidatePath &path, const OperationalMode &mode,
                               Option &option, std::string &reason) const;
    std::map<int, std::vector<PathStep>> keptPorts_;   // transponder steps a reroute kept, by demand

    /// Creates or deletes a demand's ODUs on the transponder line ports of its steps
    void dispatchOdus(int demandId, const std::vector<ODUServiceConfig> &odus, const std::vector<PathStep> &steps,
                      ConnectionOp op);
    /// The ODUs of a demand do not fit its endpoints' OTUs: the reason, or ""
    std::string oduError(const DemandSpec &spec) const;

    // Statistics of the demands
    int successfulDemands = 0;
    int rejectedDemands = 0;
    int tornDownDemands_ = 0;                              // taken down by the degradation policy
    std::map<std::string, int> rejectedByCause_;           // RMSA, QoT, Provisioning, ...
    double offeredTrafficGbps = 0.0;
    double acceptedTrafficGbps = 0.0;
    double rejectedTrafficGbps = 0.0;
    std::map<std::string, double> rejectedTrafficByCause_;

    struct DemandRecord {
        int id = 0;
        double simTime = 0.0;
        std::string src;
        std::string dst;
        double rateGbps = 0.0;
        bool accepted = false;
        std::string rejectionReason = "NONE"; // NONE, RMSA, QOT_GNPY, QOT_ML, PROVISIONING_FAILED, ...
        int optionsTried = 0;
        std::string detail;                   // what failed, in words
    };
    std::vector<DemandRecord> demandHistory_;
    void recordDemand(int id, const DemandSpec &spec, bool accepted, const std::string &reason, int optionsTried,
                      const std::string &detail);
    /// The statistic a rejection reason counts in: RMSA, QoT, Provisioning, ...
    static std::string rejectionCause(const std::string &reason);

    std::map<std::pair<const Link *, int>, SpanLoss> spanLosses_;

    // Alarms that currently keep a link out of service, by alarm id
    struct LinkAlarm {
        Link *link = nullptr;
        int span = -1;   // span of the link where the fault is (-1 = unknown)
    };
    std::map<std::string, LinkAlarm> linkAlarms_;
    std::map<std::string, AlarmNotification> activeAlarms_;
    int alarmsRaised_ = 0;
    int alarmsCleared_ = 0;
    int consequentialAlarms_ = 0;
    simsignal_t linkStateChangedSignal_;
    simsignal_t affectedDemandsSignal_;
    std::string topologyEventsPath_;
    std::ofstream topologyEventsCsv_;

    /// Recompute the operational state of a link from its active alarms
    void updateLinkState(Link *link);
};

#endif
