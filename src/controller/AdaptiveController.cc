//
// OMNeT Optical Network Simulator
//

#include "controller/AdaptiveController.h"
#include "rsa/OperationalMode.h"
#include "rsa/algorithms/PathFinder.h"
#include "rsa/algorithms/RSAFilters.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

Define_Module(AdaptiveController);

AdaptiveController::~AdaptiveController()
{
    cancelAndDelete(restorationTimer_);
    for (auto &[timer, id] : retuneTimers_)
        cancelAndDelete(timer);
}

void AdaptiveController::initialize()
{
    RmsaController::initialize();
    demandRestoredSignal_ = registerSignal("demandRestored");
    restorationFailedSignal_ = registerSignal("restorationFailed");
    restorationEnabled_ = par("restorationEnabled").boolValue();
    restorationDelay_ = par("restorationDelay");
    restorationTimer_ = new cMessage("restoration");
    serviceStateChangeSignal_ = registerSignal("serviceStateChange");
    attenuationWarningThresholdDb_ = par("thresholdObservedVsDesignAttenuation").doubleValue();
    attenuationWarningSignal_ = registerSignal("attenuationWarning");
    cStringTokenizer entries(par("minimumOsnrMargins").stringValue());
    while (entries.hasMoreTokens()) {
        std::string entry = entries.nextToken();
        size_t eq = entry.find('=');
        if (eq == std::string::npos || !findOperationalMode(entry.substr(0, eq)))
            throw cRuntimeError("AdaptiveController: minimumOsnrMargins entry '%s' is not <operational mode>=<dB>", entry.c_str());
        minimumOsnrMargins_[entry.substr(0, eq)] = std::stod(entry.substr(eq + 1));
    }
    std::string reaction = par("qotReaction").stdstringValue();
    if (reaction != "none" && reaction != "retune")
        throw cRuntimeError("AdaptiveController: unknown qotReaction '%s'", reaction.c_str());
    retuneEnabled_ = reaction == "retune";
    qotReactionDelay_ = par("qotReactionDelay");
    reconfigurationDelay_ = par("reconfigurationDelay");
    qotTurnUpTime_ = par("qotTurnUpTime");
    retuneStartedSignal_ = registerSignal("retuneStarted");
    retuneCompletedSignal_ = registerSignal("retuneCompleted");
    qot_.setEvaluationListener([this]() { updateServiceStates(); });
}

void AdaptiveController::handleMessage(cMessage *msg)
{
    if (msg == restorationTimer_) {
        std::set<int> demandIds;
        demandIds.swap(pendingRestoration_);
        for (int id : demandIds)
            reroute(id, "restoration");
        updateServiceStates();
        return;
    }
    auto retune = retuneTimers_.find(msg);
    if (retune != retuneTimers_.end()) {
        int demandId = retune->second;
        retuneTimers_.erase(retune);
        bool start = strcmp(msg->getName(), "retuneStart") == 0;
        delete msg;
        if (start)
            startRetune(demandId);
        else
            completeRetune(demandId);
        updateServiceStates();
        return;
    }
    RmsaController::handleMessage(msg);
}

void AdaptiveController::handleTimeConfig(cXMLElement *timeConfig)
{
    RmsaController::handleTimeConfig(timeConfig);
    updateServiceStates();
}

bool AdaptiveController::handleRequest(cXMLElement *request)
{
    std::string tag = request->getTagName();
    if (tag == "demand" || tag == "offDemand") {
        int id = atoi(request->getAttribute("id"));
        services_.erase(id);
        if (tag == "offDemand")
            pendingRestoration_.erase(id);
        else
            establishedAt_[id] = simTime();
    }
    return RmsaController::handleRequest(request);
}

// ---------------------------------------------------------------------------
// Restoration: route again the demands hit by a fault, within their latency bound
// ---------------------------------------------------------------------------

void AdaptiveController::onConnectionsAffected(const std::vector<int> &connectionIds, bool up)
{
    // a link or node down: restore the demands crossing it; back in service: retry the demands that are down
    scheduleRestoration(up ? downDemands() : connectionIds);
    updateServiceStates();
}

void AdaptiveController::onInterfaceStateChange(const std::string &nodeId, const std::string &interfaceName, OperationalState state)
{
    RmsaController::onInterfaceStateChange(nodeId, interfaceName, state);
    int demandId = demandReceivingAt(nodeId, interfaceName);
    if (demandId < 0)
        return;
    // A receiver that cannot decode its lightpath: the lightpath stays in place (no restoration;
    // the route is in service) and the receiver reports when it recovers
    std::set<std::string> &failed = services_[demandId].failedReceivers;
    std::string receiver = nodeId + " " + interfaceName;
    if (state == OperationalState::OutOfService)
        failed.insert(receiver);
    else
        failed.erase(receiver);
    updateServiceStates();
    // a failure at turn-up is a provisioning failure (the lightpath never worked): not retuned
    if (retuneEnabled_ && state == OperationalState::OutOfService && simTime() - establishedAt_[demandId] >= qotTurnUpTime_)
        scheduleRetune(demandId);
}

// ---------------------------------------------------------------------------
// QoT reaction: retune a service whose receiver cannot decode it
// ---------------------------------------------------------------------------

void AdaptiveController::scheduleRetune(int demandId)
{
    if (retuning_.count(demandId))
        return;
    retuning_.insert(demandId);
    cMessage *timer = new cMessage("retuneStart");
    retuneTimers_[timer] = demandId;
    scheduleAfter(qotReactionDelay_, timer);
}

void AdaptiveController::startRetune(int demandId)
{
    auto it = demands_.find(demandId);
    // released, or the receiver recovered during the hold-off
    if (it == demands_.end() || !it->second.up || services_[demandId].failedReceivers.empty()) {
        retuning_.erase(demandId);
        return;
    }
    DemandSpec &spec = it->second;
    teardown(demandId);
    qot_.evaluate(demandId, "teardown");

    // the farthest free channel on the route the RSA chooses (first fit gives the path)
    spec.startSlot = -1;
    std::vector<Option> options = computeOptions(spec);
    int slot = options.empty() ? -1 : farthestFreeChannel(RSAFilters::getAvailableSlots(options.front().path), options.front().slotsUsed);
    spec.startSlot = slot;

    // the receivers' reports belong to the old channel
    services_[demandId].failedReceivers.clear();
    services_[demandId].berTcaReceivers.clear();

    EV_WARN << "[AdaptiveController] Demand " << demandId << ": QoT failure, retuning to slot " << slot << " in "
            << reconfigurationDelay_ << "\n";
    logTopologyEvent("controller", "demand " + std::to_string(demandId), "qot-reaction", "", nullptr, -1,
                     "retune to slot " + std::to_string(slot), {demandId}, "service");
    emit(retuneStartedSignal_, (long)demandId);
    cMessage *timer = new cMessage("retuneComplete");
    retuneTimers_[timer] = demandId;
    scheduleAfter(reconfigurationDelay_, timer);
}

void AdaptiveController::completeRetune(int demandId)
{
    retuning_.erase(demandId);
    auto it = demands_.find(demandId);
    if (it == demands_.end())
        return;
    DemandSpec &spec = it->second;
    std::vector<Option> options = computeOptions(spec);
    if (options.empty()) {   // the channel was taken meanwhile: first fit
        spec.startSlot = -1;
        options = computeOptions(spec);
    }
    spec.startSlot = -1;     // a later reroute chooses again
    if (options.empty()) {
        spec.lastResult = "noPath";
        EV_WARN << "[AdaptiveController] Demand " << demandId << ": retune found no channel -> DOWN\n";
        return;
    }
    establish(demandId, options.front(), "retune");
    EV_WARN << "[AdaptiveController] Demand " << demandId << " retuned to slot " << options.front().startSlot << "\n";
    emit(retuneCompletedSignal_, (long)demandId);
}

void AdaptiveController::establish(int demandId, const Option &option, const char *trigger)
{
    RmsaController::establish(demandId, option, trigger);
    establishedAt_[demandId] = simTime();
}

int AdaptiveController::farthestFreeChannel(const std::bitset<NUM_SPECTRAL_SLOTS> &avail, int n)
{
    int best = -1, bestDistance = -1;
    for (int start = 0; start + n <= NUM_SPECTRAL_SLOTS; start++) {
        if (!RSAFilters::slotsFree(avail, start, n))
            continue;
        int distance = NUM_SPECTRAL_SLOTS;   // to the nearest occupied slot
        for (int s = 0; s < NUM_SPECTRAL_SLOTS; s++)
            if (!avail.test(s))
                distance = std::min(distance, s < start ? start - s : s - (start + n - 1));
        if (distance > bestDistance) {
            bestDistance = distance;
            best = start;
        }
    }
    return best;
}

int AdaptiveController::demandReceivingAt(const std::string &nodeId, const std::string &interfaceName) const
{
    std::string port = portFromOtsiInterfaceName(interfaceName);
    for (const auto &[demandId, steps] : networkState.demandPathSteps)
        for (const auto &step : steps)
            if (step.moduleName == nodeId && step.inputGate == port)
                return demandId;
    return -1;
}

void AdaptiveController::scheduleRestoration(const std::vector<int> &demandIds)
{
    if (!restorationEnabled_)
        return;
    for (int id : demandIds)
        if (demands_.count(id))
            pendingRestoration_.insert(id);
    if (!pendingRestoration_.empty() && !restorationTimer_->isScheduled())
        scheduleAfter(restorationDelay_, restorationTimer_);
}

std::vector<int> AdaptiveController::downDemands() const
{
    std::vector<int> result;
    for (const auto &[id, spec] : demands_)
        if (!spec.up)
            result.push_back(id);
    return result;
}

bool AdaptiveController::reroute(int demandId, const char *reason, bool keepIfNoneFits)
{
    auto it = demands_.find(demandId);
    if (it == demands_.end())
        return false;
    DemandSpec &spec = it->second;

    bool hasPath = networkState.demandPathSteps.count(demandId) > 0;
    bool faulty = hasPath && connectionHasOtherFault(demandId, nullptr);

    // a fault on an operator's pinned route releases the pin: restored on any route
    if (faulty && !spec.pinnedRoute.empty() && spec.route == spec.pinnedRoute) {
        EV_WARN << "[AdaptiveController] Demand " << demandId << " (" << reason << "): pinned route lost, pin released\n";
        spec.pinnedRoute.clear();
    }

    auto acceptable = [&](const Option &o) {
        return withinBound(spec, o) && (spec.pinnedRoute.empty() || o.path.nodes == spec.pinnedRoute);
    };

    bool inBound = spec.maxDelay == SIMTIME_ZERO || spec.delay <= spec.maxDelay;
    bool onPin = spec.pinnedRoute.empty() || spec.route == spec.pinnedRoute;
    if (hasPath && spec.up && !faulty && inBound && onPin) {
        EV_INFO << "[AdaptiveController] Demand " << demandId << " (" << reason << "): lightpath healthy, kept\n";
        return true;
    }

    // a healthy lightpath outside a new bound or off a new pin moves only if an acceptable
    // path exists (an orchestrator probing for a shorter path, an operator's unavailable route)
    if (keepIfNoneFits && hasPath && spec.up && !faulty) {
        std::vector<Option> probe = optionsIgnoringOwnResources(demandId, spec);
        if (std::none_of(probe.begin(), probe.end(), acceptable)) {
            spec.bestAvailableDelay = spec.delay;
            for (const auto &opt : probe)
                spec.bestAvailableDelay = std::min(spec.bestAvailableDelay, pathDelay(opt.path.totalLengthKm));
            spec.lastResult = spec.pinnedRoute.empty() ? "noPathWithinBound" : "pinnedRouteUnavailable";
            EV_WARN << "[AdaptiveController] Demand " << demandId << " (" << reason << "): no acceptable path within "
                    << spec.maxDelay << " (best " << spec.bestAvailableDelay << "), lightpath kept\n";
            return false;
        }
    }

    // break before make: the old lightpath is torn down first, so its slots are free
    // for the new one (the transponders at both ends are the same); the QoT model is
    // evaluated below, with the new lightpath (if any)
    // The transponders stay provisioned: only the ports the new lightpath does not use go dark
    if (hasPath)
        teardown(demandId, true);
    // A launch power provisioned with the service was set for its old path: the new one starts
    // from the ports' own
    if (!std::isnan(spec.txPowerDbm))
        spec.txPowerDbm = TX_POWER_DEFAULT;
    spec.up = false;
    spec.route.clear();

    std::vector<Option> options = computeOptions(spec);
    spec.bestAvailableDelay = -1;
    for (const auto &opt : options) {
        simtime_t d = pathDelay(opt.path.totalLengthKm);
        if (spec.bestAvailableDelay < SIMTIME_ZERO || d < spec.bestAvailableDelay)
            spec.bestAvailableDelay = d;
    }

    auto chosen = std::find_if(options.begin(), options.end(), acceptable);
    if (chosen == options.end()) {
        if (hasPath)
            qot_.evaluate(demandId, "teardown");   // the others, without this lightpath
        spec.lastResult = options.empty() ? "noPath" : !spec.pinnedRoute.empty() ? "pinnedRouteUnavailable" : "noPathWithinBound";
        EV_WARN << "[AdaptiveController] Demand " << demandId << " (" << reason << "): "
                << (options.empty() ? "no path available"
                    : !spec.pinnedRoute.empty() ? "pinned route not available"
                                                : "no path within the latency bound")
                << ", bound " << spec.maxDelay << ", best available " << spec.bestAvailableDelay << " -> DOWN\n";
        logTopologyEvent("controller", "demand " + std::to_string(demandId), reason, "", nullptr, -1, spec.lastResult, {demandId},
                         "restoration");
        emit(restorationFailedSignal_, (long)demandId);
        releaseKeptPorts(demandId);
        return false;
    }

    establish(demandId, *chosen);
    releaseKeptPorts(demandId);
    std::string route;
    for (const auto &n : chosen->path.nodes)
        route += (route.empty() ? "" : ">") + n;
    EV_WARN << "[AdaptiveController] Demand " << demandId << " (" << reason << ") routed on " << route
            << " (" << spec.lengthKm << " km, " << spec.delay << ", " << chosen->modulationName << ")\n";
    logTopologyEvent("controller", "demand " + std::to_string(demandId), reason, "", nullptr, -1, "routed " + route, {demandId}, "restoration");
    emit(demandRestoredSignal_, (long)demandId);
    return true;
}

std::vector<AdaptiveController::Option> AdaptiveController::optionsIgnoringOwnResources(int demandId, const DemandSpec &spec)
{
    // The demand's own lightpath holds its transponder ports, spectrum and OXC channels: a new
    // path for it must be computed as if they were free (it replaces the old one). Nothing is
    // dispatched: the lightpath is booked again exactly as it was.
    return allocator_.withReleased<std::vector<Option>>(demandId, [&]() { return computeOptions(spec); });
}

// ---------------------------------------------------------------------------
// Operator and orchestrator requests at runtime
// ---------------------------------------------------------------------------

bool AdaptiveController::setDemandMaxDelay(int demandId, simtime_t maxDelay)
{
    Enter_Method("setDemandMaxDelay(%d)", demandId);
    auto it = demands_.find(demandId);
    if (it == demands_.end())
        throw cRuntimeError("AdaptiveController::setDemandMaxDelay: unknown demand %d", demandId);
    DemandSpec &spec = it->second;
    simtime_t oldBound = spec.maxDelay;
    spec.maxDelay = maxDelay;
    bool ok = reroute(demandId, "newLatencyBound", true);
    // no path within the new bound and the current lightpath kept: so is the old bound
    if (!ok && spec.up)
        spec.maxDelay = oldBound;
    updateServiceStates();
    return ok;
}

bool AdaptiveController::setDemandRoute(int demandId, const std::vector<std::string> &route)
{
    Enter_Method("setDemandRoute(%d)", demandId);
    auto it = demands_.find(demandId);
    if (it == demands_.end())
        throw cRuntimeError("AdaptiveController::setDemandRoute: unknown demand %d", demandId);
    DemandSpec &spec = it->second;
    std::vector<std::string> oldPin = spec.pinnedRoute;
    spec.pinnedRoute = route;
    bool ok = reroute(demandId, route.empty() ? "routeReleased" : "routePinned", true);
    // the pinned route is not available and the current lightpath kept: so is the old pin
    if (!ok && spec.up)
        spec.pinnedRoute = oldPin;
    updateServiceStates();
    return ok;
}

std::vector<AdaptiveController::RouteOption> AdaptiveController::demandRoutes(int demandId)
{
    Enter_Method_Silent("demandRoutes(%d)", demandId);
    auto it = demands_.find(demandId);
    if (it == demands_.end())
        throw cRuntimeError("AdaptiveController::demandRoutes: unknown demand %d", demandId);
    const DemandSpec &spec = it->second;

    std::vector<Option> options = optionsIgnoringOwnResources(demandId, spec);

    // all routes, as if every link were in service (path search only: nothing is changed)
    TopologyData &topo = builder.getTopology();
    std::vector<Link *> down;
    for (auto &l : topo.allLinks)
        if (l->operState == LinkOperState::OUT_OF_SERVICE) {
            down.push_back(l.get());
            l->operState = LinkOperState::IN_SERVICE;
        }
    auto srcSpec = PathFinder::parseNodePortSpec(spec.src);
    auto dstSpec = PathFinder::parseNodePortSpec(spec.dst);
    std::vector<CandidatePath> paths =
        PathFinder::findKShortestPaths(srcSpec.nodeName, dstSpec.nodeName, 5, &topo, srcSpec.portIndex, dstSpec.portIndex);
    for (Link *l : down)
        l->operState = LinkOperState::OUT_OF_SERVICE;

    std::vector<RouteOption> result;
    for (const auto &p : paths) {
        if (std::any_of(result.begin(), result.end(), [&](const RouteOption &r) { return r.nodes == p.nodes; }))
            continue;
        RouteOption r;
        r.nodes = p.nodes;
        r.lengthKm = p.totalLengthKm;
        r.delay = pathDelay(p.totalLengthKm);
        r.available = std::any_of(options.begin(), options.end(), [&](const Option &o) { return o.path.nodes == p.nodes; });
        result.push_back(r);
    }
    std::sort(result.begin(), result.end(), [](const RouteOption &a, const RouteOption &b) { return a.lengthKm < b.lengthKm; });
    return result;
}

// ---------------------------------------------------------------------------
// Service state
// ---------------------------------------------------------------------------

const char *AdaptiveController::toString(ServiceState state)
{
    switch (state) {
        case ServiceState::InService: return "inService";
        case ServiceState::Degraded: return "degraded";
        default: return "outOfService";
    }
}

const char *AdaptiveController::toString(OutOfServiceCause cause)
{
    switch (cause) {
        case OutOfServiceCause::Link: return "link";
        case OutOfServiceCause::Qot: return "qot";
        case OutOfServiceCause::Policy: return "policy";
        default: return "";
    }
}

void AdaptiveController::provisionSteps(std::vector<PathStep> &steps)
{
    for (auto &step : steps) {
        const OperationalMode *mode = findOperationalMode(step.operationalMode);
        auto minimum = mode ? minimumOsnrMargins_.find(mode->name) : minimumOsnrMargins_.end();
        if (minimum == minimumOsnrMargins_.end())
            continue;
        // the BER at the minimum margin raises the TCA; the BER 1 dB above it clears it
        step.preFecBerTcaHigh = preFecBerAtMargin(mode->modulation, mode->preFecBerLimit, minimum->second);
        step.preFecBerTcaLow = preFecBerAtMargin(mode->modulation, mode->preFecBerLimit, minimum->second + 1.0);
    }
}

void AdaptiveController::onTca(const TcaNotification &tca)
{
    RmsaController::onTca(tca);
    int demandId = demandReceivingAt(tca.nodeId, tca.interfaceName);
    if (demandId < 0)
        return;
    ServiceStatus &s = services_[demandId];
    std::string receiver = tca.nodeId + " " + tca.interfaceName;
    if (tca.raised)
        s.berTcaReceivers.insert(receiver);
    else
        s.berTcaReceivers.erase(receiver);
    s.preFecBer = tca.value;
    updateServiceStates();
}

void AdaptiveController::updateServiceStates()
{
    for (const auto &[id, spec] : demands_) {
        ServiceStatus &s = services_[id];
        ServiceState state = ServiceState::InService;
        OutOfServiceCause cause = OutOfServiceCause::None;
        if (!spec.up && spec.lastResult == "tornDown") {
            state = ServiceState::OutOfService;
            cause = OutOfServiceCause::Policy;
        }
        else if (!spec.up || !networkState.demandPathSteps.count(id) || connectionHasOtherFault(id, nullptr)) {
            state = ServiceState::OutOfService;
            cause = OutOfServiceCause::Link;
        }
        else if (!s.failedReceivers.empty()) {
            state = ServiceState::OutOfService;
            cause = OutOfServiceCause::Qot;
        }
        else if (!s.berTcaReceivers.empty()) {
            state = ServiceState::Degraded;
        }
        // a service set up out of service (onto a cut fiber) reports it, as one set up in service does
        if (state == s.state && cause == s.cause && (s.reported || !spec.up))
            continue;
        s.reported = true;
        s.state = state;
        s.cause = cause;

        std::string text = toString(state);
        if (cause != OutOfServiceCause::None)
            text += std::string(" (") + toString(cause) + ")";
        if (cause == OutOfServiceCause::Qot)
            text += ", lightpath kept, no restoration";
        EV_WARN << "[AdaptiveController] Demand " << id << ": service " << text << "\n";
        const char *severity = state == ServiceState::OutOfService ? "critical" : state == ServiceState::Degraded ? "minor" : "cleared";
        logTopologyEvent("controller", "demand " + std::to_string(id), "operational-state", severity, nullptr, -1, text, {id},
                         "service");
        emit(serviceStateChangeSignal_, (long)id);
    }
}

void AdaptiveController::onSpanLossChange(Link *link, int span, const SpanLoss &loss)
{
    bool warn = loss.engineeredDb - loss.currentDb < attenuationWarningThresholdDb_;
    auto key = std::make_pair((const Link *)link, span);
    if (warn == (attenuationWarnings_.count(key) > 0))
        return;
    if (warn)
        attenuationWarnings_.insert(key);
    else
        attenuationWarnings_.erase(key);

    AttenuationWarningEvent event;
    event.fiber = spanFiberName(link, span);
    event.hop = link->srcModule + ">" + link->dstModule;
    event.raised = warn;
    event.currentDb = loss.currentDb;
    event.engineeredDb = loss.engineeredDb;
    EV_WARN << "[AdaptiveController] Span " << event.fiber << ": exceeded-attenuation-crossing-warning "
            << (warn ? "RAISED" : "CLEARED") << " (span loss " << loss.currentDb << " dB, engineered " << loss.engineeredDb
            << " dB)\n";
    logTopologyEvent("controller", "span " + event.fiber, "exceeded-attenuation-crossing-warning", warn ? "warning" : "cleared",
                     link, span, warn ? "raised" : "cleared", connectionsUsing(link), "span");
    emit(attenuationWarningSignal_, &event);
}

AdaptiveController::ServiceStatus AdaptiveController::serviceStatus(int demandId) const
{
    auto it = services_.find(demandId);
    ServiceStatus status = it == services_.end() ? ServiceStatus() : it->second;
    // the span of its lightpath whose measured loss grew most since commissioning
    auto allocated = networkState.demandAllocated.find(demandId);
    if (allocated == networkState.demandAllocated.end())
        return status;
    const TopologyData &topo = builder.getTopology();
    for (const Link &used : allocated->second) {
        const Link *link = topo.findLinkBySrc(used.srcModule, used.srcGate);
        if (!link)
            continue;
        for (int span = 0; span <= (int)link->intermediates.size(); span++) {
            const SpanLoss *loss = spanLoss(link, span);
            if (loss && loss->currentDb - loss->baseDb > status.worstExtraLossDb + 1e-9) {
                status.worstExtraLossDb = loss->currentDb - loss->baseDb;
                status.worstFiber = spanFiberName(link, span);
                status.worstHop = link->srcModule + ">" + link->dstModule;
            }
        }
    }
    return status;
}
