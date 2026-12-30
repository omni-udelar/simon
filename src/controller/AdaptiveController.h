//
// OMNeT Optical Network Simulator
//

#ifndef __CONTROLLER_ADAPTIVECONTROLLER_H
#define __CONTROLLER_ADAPTIVECONTROLLER_H

#include "controller/RmsaController.h"

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace omnetpp;

/**
 * An RmsaController that reacts to the state of the network: restores the
 * demands hit by a fault (restorationEnabled) and keeps each demand's OpenROADM
 * service state (inService, degraded, outOfService).
 */
class AdaptiveController : public RmsaController
{
  public:
    virtual ~AdaptiveController();

    /// OpenROADM service operational state
    enum class ServiceState { InService, Degraded, OutOfService };
    /// Why a service is out of service
    enum class OutOfServiceCause { None, Link, Qot, Policy };   // Link: no lightpath, or a fault on it; Qot: a receiver;
                                                                // Policy: torn down by the degradation policy
    static const char *toString(ServiceState state);
    static const char *toString(OutOfServiceCause cause);

    /// A demand's service state, from what its receivers report (no QoT model is read)
    struct ServiceStatus {
        ServiceState state = ServiceState::OutOfService;
        OutOfServiceCause cause = OutOfServiceCause::Link;
        bool reported = false;                   // its state has been logged since it was set up
        double preFecBer = NAN;                  // last pre-FEC BER a receiver reported in a TCA (NaN: none)
        std::set<std::string> berTcaReceivers;   // "<node> <interface>" with the pre-FEC BER TCA raised
        std::set<std::string> failedReceivers;   // "<node> <interface>" reporting outOfService
        std::string worstFiber;                  // span of its lightpath with the largest measured extra loss ("a-b")
        std::string worstHop;                    // the route hop holding it ("oxcDu>oxcCu")
        double worstExtraLossDb = 0;             // its loss above the span's first measurement
    };
    ServiceStatus serviceStatus(int demandId) const;

    /// Payload of the attenuationWarning signal
    class AttenuationWarningEvent : public cObject
    {
      public:
        std::string fiber;            // "a-b"
        std::string hop;              // the link holding it ("a>b")
        bool raised = true;
        double currentDb = NAN;
        double engineeredDb = NAN;
    };

    /**
     * Sets the latency bound of a demand (0 = none) and routes it again when its
     * lightpath does not fit the new bound, or when it is down. Returns true if the
     * demand is up within the new bound afterwards. A healthy lightpath is never torn
     * down for a bound no path meets: it is kept, with its old bound, and false is
     * returned (so the bound can be used to probe for a shorter path).
     */
    bool setDemandMaxDelay(int demandId, simtime_t maxDelay);

    /**
     * Pins a demand to a route (its nodes, transponders and OXCs, as in DemandSpec::route),
     * or releases it (empty: the controller chooses again, shortest first). The lightpath
     * moves to the pinned route if it is available; if not, the current lightpath and pin
     * are kept and false is returned. A fault on the pinned route releases the pin: the
     * demand is restored as usual (when restorationEnabled).
     */
    bool setDemandRoute(int demandId, const std::vector<std::string> &route);

    /// A route between a demand's endpoints, for an operator to choose from
    struct RouteOption {
        std::vector<std::string> nodes;
        double lengthKm = 0.0;
        simtime_t delay;
        bool available = false;   // in service, with spectrum, channels and transponder ports for the demand
    };
    /// Up to K routes of a demand, links out of service included (available = false), shortest first
    std::vector<RouteOption> demandRoutes(int demandId);

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void handleTimeConfig(cXMLElement *timeConfig) override;
    virtual bool handleRequest(cXMLElement *request) override;
    virtual void onConnectionsAffected(const std::vector<int> &connectionIds, bool up) override;
    virtual void onInterfaceStateChange(const std::string &nodeId, const std::string &interfaceName, OperationalState state) override;
    virtual void onTca(const TcaNotification &tca) override;
    /// Provisions the receivers' pre-FEC BER TCA from the mode's minimum OSNR margin
    virtual void provisionSteps(std::vector<PathStep> &steps) override;
    virtual void onSpanLossChange(Link *link, int span, const SpanLoss &loss) override;
    virtual void establish(int demandId, const Option &option, const char *trigger = "reroute") override;

    // --- Restoration ---
    /// Schedule the restoration of these demands (after restorationDelay)
    void scheduleRestoration(const std::vector<int> &demandIds);
    /// Demands without a lightpath, to retry when the topology improves
    std::vector<int> downDemands() const;
    /// Tear down the demand's lightpath (if any) and route it again within its bound, on its
    /// pinned route if any. keepIfNoneFits: a healthy lightpath is left in place when no path fits
    virtual bool reroute(int demandId, const char *reason, bool keepIfNoneFits = false);

    // --- QoT reaction ---
    /// Schedules the retune of a demand whose receiver reported a QoT failure (qotReaction = "retune")
    void scheduleRetune(int demandId);
    /// Tears the demand down and picks its new channel; set-up follows after reconfigurationDelay
    void startRetune(int demandId);
    /// Sets the demand up on the channel startRetune picked
    void completeRetune(int demandId);
    /// First slot of the free channel of n slots on the path farthest from any occupied slot, or -1
    static int farthestFreeChannel(const std::bitset<NUM_SPECTRAL_SLOTS> &avail, int n);

    // --- Service state ---
    /// Recompute every demand's service state; emit and log the ones that changed
    void updateServiceStates();
    /// The demand whose lightpath ends at this receiver interface, or -1
    int demandReceivingAt(const std::string &nodeId, const std::string &interfaceName) const;

  private:
    std::set<int> pendingRestoration_;
    cMessage *restorationTimer_ = nullptr;
    bool restorationEnabled_ = false;
    simtime_t restorationDelay_;
    simsignal_t demandRestoredSignal_;
    simsignal_t restorationFailedSignal_;

    bool retuneEnabled_ = false;
    simtime_t qotReactionDelay_;
    simtime_t reconfigurationDelay_;
    simtime_t qotTurnUpTime_;
    std::map<int, simtime_t> establishedAt_;   // set-up time of each demand's current lightpath
    std::map<cMessage *, int> retuneTimers_;   // pending retune step -> demand id
    std::set<int> retuning_;
    simsignal_t retuneStartedSignal_;
    simsignal_t retuneCompletedSignal_;

    std::map<int, ServiceStatus> services_;
    std::map<std::string, double> minimumOsnrMargins_;   // by operational mode
    simsignal_t serviceStateChangeSignal_;
    double attenuationWarningThresholdDb_ = 1;
    std::set<std::pair<const Link *, int>> attenuationWarnings_;   // spans with the warning raised
    simsignal_t attenuationWarningSignal_;

    /// The demand's options as if its own lightpath's resources were free (nothing is changed)
    std::vector<Option> optionsIgnoringOwnResources(int demandId, const DemandSpec &spec);
};

#endif
