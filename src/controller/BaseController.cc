//
// OMNeT Optical Network Simulator
//

#include "controller/BaseController.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include "common/OpticalRole.h"
#include "common/controlplane/XMLMessages.h"
#include "messages/ControlPlaneMessage_m.h"
#include "messages/OpticalCtrlMsg_m.h"
#include "rsa/OperationalMode.h"
#include "rsa/OperationalModeCatalog.h"
#include "rsa/Modulation.h"
#include "rsa/algorithms/PathFinder.h"
#include "rsa/algorithms/RSAFilters.h"

#include <cmath>

BaseController::~BaseController()
{
    delete southbound_;
    southbound_ = nullptr;
}

void BaseController::initialize()
{
    builder.build(this);
    southbound_ = new SouthboundAPI(this, &builder.getTopology(), &grid_);
    linkStateChangedSignal_ = registerSignal("linkStateChanged");
    affectedDemandsSignal_ = registerSignal("affectedDemands");
    topologyEventsPath_ = par("topologyEventsCsv").stdstringValue();
    WATCH(alarmsRaised_);
    WATCH(alarmsCleared_);

    allocator_.setTopology(&builder.getTopology());
    allocator_.setNetworkState(&networkState);
    qot_.initialize(this, &builder);
    fiberDelayPerKm_ = par("fiberDelayPerKm");
    loadOperationalModeCatalogue(par("modeCatalog").stdstringValue());
    // Explicit spectrum (G.694.1 n, m) is placed on the network's grid
    if (cModule *grid = getParentModule()->getSubmodule("grid")) {
        grid_.anchorTHz = grid->par("gridCenter").doubleValue();
        grid_.minEdgeTHz = grid->par("minEdgeFreq").doubleValue();
        grid_.centerGranularityGHz = grid->par("centerFreqGranularity").doubleValue() * 1e3;
        grid_.slotWidthGHz = grid->par("slotWidthGranularity").doubleValue() * 1e3;
    }
    WATCH(successfulDemands);
    WATCH(rejectedDemands);
}

void BaseController::handleMessage(cMessage *msg)
{
    if (msg->arrivedOn("trafficIn")) {
        cXMLElement *timeConfig =
            static_cast<cXMLElement *>(
                msg->getContextPointer()
            );

        if (timeConfig == nullptr) {
            delete msg;

            throw cRuntimeError(
                "Controller received a traffic configuration "
                "with a null XML pointer"
            );
        }

        EV_INFO << "[Controller] Received timeConfig "
                << "from TrafficGenerator at simulation time "
                << simTime()
                << "\n";

        EV_INFO << "[Controller] Received configuration has "
                << timeConfig->getChildrenByTagName("demand").size()
                << " demand element(s)\n";

        handleTimeConfig(timeConfig);

        delete msg;
        return;
    }

    if (auto *optMsg = dynamic_cast<OpticalCtrlMsg *>(msg)) {
        // The payload (cXMLElement is a cOwnedObject) is still owned by the
        // agent that built it and the message does not own it: take it so it
        // can be deleted here (by handleNotification or below).
        if (auto *payload = const_cast<cXMLElement *>(optMsg->getPayload()))
            take(payload);

        // Fault reporting: alarm-notification / change-notification
        if (southbound_->handleNotification(optMsg, this)) {
            delete msg;
            return;
        }

        // The device's rpc-reply to a configuration: <ok/>, or an <rpc-error> when it refused
        // it and left its state as it was
        if (optMsg->isAck() || optMsg->isNack()) {
            auto *payload = const_cast<cXMLElement *>(optMsg->getPayload());
            std::string error = payload ? parseRpcReply(payload) : "";
            delete payload;
            optMsg->setPayload(nullptr);
            PendingTransaction tx;
            if (error.empty())
                southbound_->handleAck(optMsg->getTransactionId());
            else if (southbound_->handleNack(optMsg->getTransactionId(), tx))
                onConfigurationRefused(tx, error);
        }

        delete msg;
        return;
    }

    EV_WARN << "[Controller] Mensaje desconocido recibido: "
            << msg->getClassName()
            << " — descartando\n";

    delete msg;
}

void BaseController::onConfigurationRefused(const PendingTransaction &tx, const std::string &reason)
{
    EV_ERROR << "[Controller] " << tx.nodeName << " refused configuration " << tx.txId << " (demand " << tx.demandId
             << "): " << reason << "\n";
    logTopologyEvent(tx.nodeName, "demand " + std::to_string(tx.demandId), "configuration-refused", "major", nullptr, -1, reason,
                     {tx.demandId}, "provisioning");

    // A refused deletion leaves nothing to undo; a refused creation undoes its lightpath once
    auto it = demands_.find(tx.demandId);
    if (tx.op != ConnectionOp::Create || it == demands_.end() || !it->second.up)
        return;
    DemandSpec &spec = it->second;
    EV_ERROR << "[Controller] Demand " << tx.demandId << ": lightpath rolled back\n";
    teardown(tx.demandId);
    qot_.evaluate(tx.demandId, "rollback");
    successfulDemands--;
    acceptedTrafficGbps -= spec.rateGbps;
    recordRejected(tx.demandId, spec, "PROVISIONING_FAILED", 0, tx.nodeName + ": " + reason);
    spec.lastResult = "provisioningFailed";
}

void BaseController::handleTimeConfig(cXMLElement *timeConfig)
{
    EV << "Processing timeConfig at time " << simTime() << endl;

    // <qot-lightpath> elements: explicit QoT evaluation, independent of the service database
    qot_.evaluateXmlLightpaths(timeConfig);

    for (cXMLElement *request : timeConfig->getChildren())
        if (!handleRequest(request))
            throw cRuntimeError("%s: unknown request <%s> at %s", getClassName(), request->getTagName(),
                                request->getSourceLocation());
}

void BaseController::onAlarm(const AlarmNotification &alarm)
{
    TopologyData &topo = builder.getTopology();
    bool raise = !alarm.isClear();
    std::string port = alarm.resourcePort();
    std::string resource = alarm.resourceType == ResourceType::Port ? alarm.portName : alarm.interfaceName;

    if (raise) {
        alarmsRaised_++;
        activeAlarms_[alarm.id] = alarm;
    }
    else {
        alarmsCleared_++;
        activeAlarms_.erase(alarm.id);
    }

    // Link the alarm refers to: the port of a ROADM degree or transponder is
    // the end of a link; an inline amplifier input is the end of one of its spans.
    int span = -1;
    Link *link = topo.findLinkByDst(alarm.nodeId, port);
    if (link)
        span = (int)link->intermediates.size();
    else
        link = topo.findLinkByIntermediate(alarm.nodeId, span);

    if (!link) {
        EV_WARN << "[Controller] Alarm " << alarm.id << " does not map to any link of the topology\n";
        logTopologyEvent(alarm.nodeId, resource, toString(alarm.cause), toString(alarm.severity),
                         nullptr, -1, "", {}, "unmapped");
        return;
    }

    std::string classification;
    switch (alarm.cause) {
        case ProbableCause::LossOfSignal:
            // No light at all on the span: the link is down
            if (raise)
                linkAlarms_[alarm.id] = LinkAlarm{link, span};
            else
                linkAlarms_.erase(alarm.id);
            classification = "root";
            break;

        case ProbableCause::LossOfSignalOSC:
            // Raised together with lossOfSignal in this model; on its own it
            // would only mean a supervisory channel failure
            classification = "osc";
            break;

        case ProbableCause::PortLossOfLight: {
            if (!raise) {
                classification = linkAlarms_.erase(alarm.id) ? "root" : "consequential";
                break;
            }
            // Only a fault of the access fiber itself takes the access link down:
            // a dark port without a service, or one explained by an upstream
            // fault already reported, is consequential.
            std::vector<int> connections = connectionsUsing(link);
            bool explained = connections.empty();
            for (int d : connections)
                explained = explained || connectionHasOtherFault(d, link);
            if (explained) {
                consequentialAlarms_++;
                classification = connections.empty() ? "no-service" : "consequential";
            }
            else {
                linkAlarms_[alarm.id] = LinkAlarm{link, span};
                classification = "root";
            }
            break;
        }
    }

    LinkOperState before = link->operState;
    updateLinkState(link);
    std::string state = link->operState == LinkOperState::OUT_OF_SERVICE ? "outOfService" : "inService";
    std::vector<int> affected = connectionsUsing(link);
    logTopologyEvent(alarm.nodeId, resource, toString(alarm.cause), toString(alarm.severity),
                     link, span, state, affected, classification);

    if (link->operState != before) {
        emit(linkStateChangedSignal_, link->operState == LinkOperState::IN_SERVICE ? 1L : 0L);
        emit(affectedDemandsSignal_, (long)affected.size());
        onConnectionsAffected(affected, link->operState == LinkOperState::IN_SERVICE);
        EV_WARN << "[Controller] Link " << linkName(link) << " -> " << state
                << " (" << alarm.id << ", span " << span << "), affected demands:";
        for (int d : affected)
            EV_WARN << " " << d;
        EV_WARN << "\n";
    }
}

void BaseController::onChangeNotification(const std::string &nodeId, const ChangeNotification &change)
{
    std::string interfaceName = change.interfaceName();
    if (!interfaceName.empty()) {
        onInterfaceStateChange(nodeId, interfaceName, change.operationalState);
        return;
    }

    TopologyData &topo = builder.getTopology();
    bool up = change.operationalState == OperationalState::InService;
    bool wasUp = topo.isNodeUp(nodeId);
    topo.nodes[nodeId] = up;

    std::vector<int> affected = connectionsUsing(nullptr, nodeId);
    logTopologyEvent(nodeId, "device", "operational-state", toString(change.operationalState),
                     nullptr, -1, toString(change.operationalState), affected, "node");

    if (up != wasUp) {
        emit(affectedDemandsSignal_, (long)affected.size());
        onConnectionsAffected(affected, up);
        EV_WARN << "[Controller] Node " << nodeId << " -> " << toString(change.operationalState)
                << ", affected demands:";
        for (int d : affected)
            EV_WARN << " " << d;
        EV_WARN << "\n";
    }
}

void BaseController::onInterfaceStateChange(const std::string &nodeId, const std::string &interfaceName, OperationalState state)
{
    EV_WARN << "[Controller] " << nodeId << " " << interfaceName << " -> " << toString(state) << "\n";
    logTopologyEvent(nodeId, interfaceName, "operational-state", toString(state), nullptr, -1, toString(state), {},
                     "interface");
}

void BaseController::onTca(const TcaNotification &tca)
{
    EV_WARN << "[Controller] " << tca.nodeId << " " << tca.interfaceName << " TCA " << tca.pmType << " "
            << (tca.raised ? "raised" : "cleared") << " (" << tca.value << ", threshold " << tca.threshold << ")\n";
    logTopologyEvent(tca.nodeId, tca.interfaceName, "TCA " + tca.pmType, tca.raised ? "warning" : "cleared", nullptr, -1,
                     tca.raised ? "raised" : "cleared", {}, "interface");
}

static int portIndex(const std::string &port)
{
    size_t open = port.find('[');
    return open == std::string::npos ? 0 : std::atoi(port.c_str() + open + 1);
}

void BaseController::onPm(const PmNotification &pm)
{
    TopologyData &topo = builder.getTopology();
    bool output = pm.pmType == "opticalPowerOutputOSC";
    if (!output && pm.pmType != "opticalPowerInputOSC")
        return;
    // The span the port starts (output) or ends (input): at a ROADM degree, the link's first or
    // last span; at an inline amplifier, the span after or before it
    int span = -1;
    Link *link = output ? topo.findLinkBySrc(pm.nodeId, pm.port) : topo.findLinkByDst(pm.nodeId, pm.port);
    if (link)
        span = output ? 0 : (int)link->intermediates.size();
    else if ((link = topo.findLinkByIntermediateGate(pm.nodeId, portIndex(pm.port), span)) != nullptr && output)
        span++;
    if (!link)
        return;

    SpanLoss &loss = spanLosses_[{link, span}];
    (output ? loss.outputDbm : loss.inputDbm) = pm.value;
    loss.engineeredDb = span < (int)link->intermediates.size() ? link->intermediates[span].engineeredSpanlossBefore
                                                               : link->lastSegmentEngineeredSpanloss;
    if (std::isnan(loss.outputDbm) || std::isnan(loss.inputDbm))
        return;
    loss.currentDb = loss.outputDbm - loss.inputDbm;
    if (std::isnan(loss.baseDb))
        loss.baseDb = loss.currentDb;
    EV_INFO << "[Controller] span loss " << spanFiberName(link, span) << ": " << loss.currentDb << " dB (base "
            << loss.baseDb << ", engineered " << loss.engineeredDb << ")\n";
    onSpanLossChange(link, span, loss);
}

const BaseController::SpanLoss *BaseController::spanLoss(const Link *link, int span) const
{
    auto it = spanLosses_.find({link, span});
    return it == spanLosses_.end() || std::isnan(it->second.currentDb) ? nullptr : &it->second;
}

std::string BaseController::spanFiberName(const Link *link, int span)
{
    std::string a = span == 0 ? link->srcModule : link->intermediates[span - 1].moduleName;
    std::string b = span < (int)link->intermediates.size() ? link->intermediates[span].moduleName : link->dstModule;
    return a < b ? a + "-" + b : b + "-" + a;
}

void BaseController::updateLinkState(Link *link)
{
    bool down = false;
    for (const auto &[id, la] : linkAlarms_)
        down = down || la.link == link;
    link->operState = down ? LinkOperState::OUT_OF_SERVICE : LinkOperState::IN_SERVICE;
}

std::vector<int> BaseController::connectionsUsing(const Link *link, const std::string &node) const
{
    std::vector<int> result;
    for (const auto &[demandId, links] : networkState.demandAllocated) {
        for (const Link &l : links) {
            bool match = link ? (l.srcModule == link->srcModule && l.srcGate == link->srcGate)
                              : (l.srcModule == node || l.dstModule == node);
            if (match) {
                result.push_back(demandId);
                break;
            }
        }
    }
    return result;
}

bool BaseController::connectionHasOtherFault(int connectionId, const Link *except) const
{
    const TopologyData &topo = builder.getTopology();
    auto it = networkState.demandAllocated.find(connectionId);
    if (it == networkState.demandAllocated.end())
        return false;
    for (const Link &snapshot : it->second) {
        if (!topo.isNodeUp(snapshot.srcModule) || !topo.isNodeUp(snapshot.dstModule))
            return true;
        Link *l = topo.findLinkByDst(snapshot.dstModule, snapshot.dstGate);
        if (l && l != except && l->operState == LinkOperState::OUT_OF_SERVICE)
            return true;
    }
    return false;
}

std::string BaseController::linkName(const Link *link)
{
    if (!link)
        return "";
    return link->srcModule + "." + link->srcGate + "->" + link->dstModule + "." + link->dstGate;
}

// A CSV field (RFC 4180): quoted, with quotes doubled, when it holds a comma, quote or newline.
// Event states are free text ("outOfService (qot), lightpath kept, no restoration").
static std::string csvField(const std::string &s)
{
    if (s.find_first_of(",\"\n") == std::string::npos)
        return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"')
            out += '"';
        out += c;
    }
    return out + "\"";
}

void BaseController::logTopologyEvent(const std::string &node, const std::string &resource, const std::string &cause,
                                       const std::string &severity, const Link *link, int span, const std::string &state,
                                       const std::vector<int> &connections, const std::string &classification)
{
    if (topologyEventsPath_.empty())
        return;
    if (!topologyEventsCsv_.is_open()) {
        std::filesystem::path p(topologyEventsPath_);
        if (p.has_parent_path())
            std::filesystem::create_directories(p.parent_path());
        topologyEventsCsv_.open(topologyEventsPath_, std::ios::out | std::ios::trunc);
        if (!topologyEventsCsv_.is_open()) {
            EV_ERROR << "[Controller] Could not open " << topologyEventsPath_ << "\n";
            topologyEventsPath_.clear();
            return;
        }
        topologyEventsCsv_ << "time,node,resource,cause,severity,link,span,state,affected_demands,classification\n";
    }

    std::string demandList;
    for (int d : connections)
        demandList += (demandList.empty() ? "" : " ") + std::to_string(d);

    topologyEventsCsv_ << simTime() << "," << csvField(node) << "," << csvField(resource) << "," << csvField(cause) << ","
                       << csvField(severity) << "," << csvField(linkName(link)) << ","
                       << (span >= 0 ? std::to_string(span) : "") << "," << csvField(state) << ","
                       << demandList << "," << csvField(classification) << "\n";
    topologyEventsCsv_.flush();
}

void BaseController::finish()
{
    recordScalar("alarmsRaised", alarmsRaised_);
    recordScalar("alarmsCleared", alarmsCleared_);
    recordScalar("consequentialAlarms", consequentialAlarms_);
    if (topologyEventsCsv_.is_open())
        topologyEventsCsv_.close();

    qot_.finish();

    recordScalar("successfulDemands", successfulDemands);
    recordScalar("rejectedDemands", rejectedDemands);
    for (const char *cause : {"RMSA", "QoT", "Provisioning", "Explicit"})
        recordScalar((std::string("rejectedDemands_") + cause).c_str(), rejectedByCause_[cause]);
    int totalDemands = successfulDemands + rejectedDemands;
    recordScalar("totalDemands", totalDemands);
    recordScalar("tornDownDemands", tornDownDemands_);
    double pb = (totalDemands > 0) ? (double)rejectedDemands / (double)totalDemands : 0.0;
    recordScalar("blockingProbability", pb);

    recordScalar("offeredTrafficGbps", offeredTrafficGbps);
    recordScalar("acceptedTrafficGbps", acceptedTrafficGbps);
    recordScalar("rejectedTrafficGbps", rejectedTrafficGbps);
    for (const char *cause : {"RMSA", "QoT"})
        recordScalar((std::string("rejectedTrafficGbps_") + cause).c_str(), rejectedTrafficByCause_[cause]);
    double bbr = (offeredTrafficGbps > 0.0) ? (rejectedTrafficGbps / offeredTrafficGbps) : 0.0;
    recordScalar("bandwidthBlockingRatio", bbr);

    const char *envPath = std::getenv("DEMAND_DECISIONS_CSV");
    std::string csvPath = (envPath && envPath[0] != '\0') ? envPath : "results/demand_decisions_" + qot_.mode() + ".csv";
    std::ofstream df(csvPath);
    if (df.is_open()) {
        df << "demand_id,time,src,dst,rate_gbps,accepted,rejection_reason,options_tried,detail\n";
        for (const auto &d : demandHistory_) {
            std::string detail = d.detail;
            std::replace(detail.begin(), detail.end(), '"', '\'');
            df << d.id << "," << d.simTime << "," << d.src << "," << d.dst << "," << d.rateGbps << "," << (d.accepted ? 1 : 0)
               << "," << d.rejectionReason << "," << d.optionsTried << ",\"" << detail << "\"\n";
        }
        df.close();
        EV << "[Controller] Wrote " << demandHistory_.size() << " demand decisions to " << csvPath << "\n";
    }
}

// ---------------------------------------------------------------------------
// Service database
// ---------------------------------------------------------------------------

bool BaseController::handleRequest(cXMLElement *request)
{
    std::string tag = request->getTagName();
    if (tag == "demand")
        handleDemand(request);
    else if (tag == "offDemand")
        handleOffDemand(request);
    else
        return tag == "qot-lightpath";   // evaluated by handleTimeConfig()
    return true;
}

void BaseController::handleDemand(cXMLElement *request)
{
    int id = atoi(request->getAttribute("id"));
    DemandSpec &spec = demands_[id];
    spec = DemandSpec();
    spec.src = request->getAttribute("src");
    spec.dst = request->getAttribute("dst");
    spec.rateGiven = request->getAttribute("rateGbps") != nullptr;
    spec.rateGbps = spec.rateGiven ? atof(request->getAttribute("rateGbps")) : 100.0;
    spec.targetWidthGHz = request->getAttribute("targetWidthGHz") ? atof(request->getAttribute("targetWidthGHz")) : 0.0;
    if (request->getAttribute("maxDelayUs"))
        spec.maxDelay = SimTime(atof(request->getAttribute("maxDelayUs")), SIMTIME_US);
    if (const char *power = request->getAttribute("txPower"))
        spec.txPowerDbm = atof(power);
    std::string oduParseError;
    for (cXMLElement *odu = request->getFirstChildWithTag("ODU"); odu; odu = odu->getNextSiblingWithTag("ODU")) {
        try {
            spec.odus.push_back(parseODUElement(odu));
        }
        catch (const std::exception &e) {
            oduParseError = e.what();
        }
    }

    // An explicit lightpath: any of path, n/m and mode
    if (const char *path = request->getAttribute("path")) {
        spec.hasExplicitPath = true;
        spec.explicitHops = explicitlightpath::parsePath(path, PathFinder::parseNodePortSpec(spec.src).nodeName,
                                                         PathFinder::parseNodePortSpec(spec.dst).nodeName);
    }
    const char *n = request->getAttribute("n"), *m = request->getAttribute("m");
    if (n || m) {
        spec.hasExplicitSpectrum = true;
        spec.explicitN = n ? atoi(n) : 0;
        spec.explicitM = m ? atoi(m) : 0;
    }
    if (const char *mode = request->getAttribute("mode"))
        spec.explicitMode = mode;
    // The mode sets the rate
    const OperationalMode *mode = findOperationalMode(spec.explicitMode);
    if (mode && !spec.rateGiven)
        spec.rateGbps = mode->rateGbps;

    offeredTrafficGbps += spec.rateGbps;

    EV << endl << "=== [DEMAND " << id << "] ===" << endl;
    EV << "Demand from " << spec.src << " to " << spec.dst << " | Requested rate = " << spec.rateGbps << " Gbps";
    if (spec.targetWidthGHz > 0.0)
        EV << " | Target width = " << spec.targetWidthGHz << " GHz";
    if (spec.isExplicit())
        EV << " | explicit";
    EV << endl;

    if (spec.hasExplicitSpectrum && (!n || !m)) {
        recordRejected(id, spec, "EXPLICIT_SPECTRUM", 0, "n and m go together");
        return;
    }
    // The line rate sets the OTU, whatever the mode and path: ODUs that do not fit it never will
    std::string oduProblem = oduParseError.empty() ? oduError(spec) : oduParseError;
    if (!oduProblem.empty()) {
        recordRejected(id, spec, "EXPLICIT_ODU", 0, oduProblem);
        return;
    }
    if (spec.isExplicit())
        provisionExplicit(id, spec);
    else
        routeDemand(id, spec);
}

void BaseController::provisionExplicit(int id, DemandSpec &spec)
{
    auto srcSpec = PathFinder::parseNodePortSpec(spec.src), dstSpec = PathFinder::parseNodePortSpec(spec.dst);

    // The modes it may use: the given one, or those both ends support that carry its rate,
    // most spectrally efficient first
    std::set<std::string> common, dstModes = supportedModes(spec.dst);
    for (const std::string &name : supportedModes(spec.src))
        if (dstModes.count(name))
            common.insert(name);
    std::vector<const OperationalMode *> modes;
    if (!spec.explicitMode.empty()) {
        const OperationalMode *mode = findOperationalMode(spec.explicitMode);
        if (!mode)
            return recordRejected(id, spec, "EXPLICIT_MODE", 0, "unknown operational mode '" + spec.explicitMode + "'");
        if (!common.count(mode->name))
            return recordRejected(id, spec, "EXPLICIT_MODE", 0,
                                  "operational mode " + mode->name + " is not supported by both " + srcSpec.nodeName + " and " +
                                      dstSpec.nodeName);
        if (std::fabs(spec.rateGbps - mode->rateGbps) > 1e-6)
            return recordRejected(id, spec, "EXPLICIT_MODE", 0,
                                  "rateGbps=" + std::to_string((int)spec.rateGbps) + ", but operational mode " + mode->name +
                                      " carries " + std::to_string((int)mode->rateGbps) + " Gb/s");
        modes.push_back(mode);
    }
    else {
        for (const auto &modulation : getModulationTable())
            for (const OperationalMode &mode : getOperationalModes())
                if (mode.modulation == modulation.name && std::fabs(mode.rateGbps - spec.rateGbps) < 1e-6 && common.count(mode.name))
                    modes.push_back(&mode);
        if (modes.empty())
            return recordRejected(id, spec, "EXPLICIT_MODE", 0,
                                  "no operational mode both ends support carries " + std::to_string((int)spec.rateGbps) + " Gb/s");
    }

    // The paths it may take: the given one, or the controller's
    std::vector<CandidatePath> paths;
    if (spec.hasExplicitPath) {
        std::string error = explicitlightpath::resolvePaths(builder.getTopology(), srcSpec, dstSpec, spec.explicitHops, paths);
        if (!error.empty())
            return recordRejected(id, spec, "EXPLICIT_PATH", 0, error);
    }
    else {
        paths = candidatePaths(spec);
        if (paths.empty())
            return recordRejected(id, spec, "EXPLICIT_PATH", 0, "no path given, and none found between " + spec.src + " and " + spec.dst);
    }

    // The first path and mode the hardware can carry; otherwise the reason of the first
    Option option;
    std::string firstReason, firstDetail;
    bool found = false;
    for (const auto &path : paths) {
        for (const OperationalMode *mode : modes) {
            std::string reason;
            std::string detail = explicitOption(spec, path, *mode, option, reason);
            if (detail.empty()) {
                found = true;
                break;
            }
            if (firstReason.empty()) {
                firstReason = reason;
                firstDetail = detail;
            }
        }
        if (found)
            break;
    }
    if (!found)
        return recordRejected(id, spec, firstReason, 0, firstDetail);

    std::string route;
    for (const auto &node : option.path.nodes)
        route += (route.empty() ? "" : ">") + node;
    std::string what = "explicit " + route + " n=" + std::to_string(explicitlightpath::nOf(grid_, option.startSlot, option.slotsUsed)) +
                       " m=" + std::to_string(option.slotsUsed) + " " + option.operationalMode;
    EV_WARN << "[Controller] Demand " << id << ": " << what << " (no QoT check)\n";
    std::vector<PathStep> steps = allocator_.commit(id, option);
    recordAccepted(id, spec, 1, what);
    activate(id, option, steps);
    qot_.registerCommitted(id, allocator_, "explicit");
}

namespace {
std::string ghz(double value)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%g GHz", value);
    return buf;
}
} // namespace

std::string BaseController::explicitOption(const DemandSpec &spec, const CandidatePath &path, const OperationalMode &mode,
                                           Option &option, std::string &reason) const
{
    // The spectrum: the given one must hold the mode's channel, or the first free block
    // as wide as the mode's spacing (or the target width)
    int startSlot = -1, numSlots = 0;
    if (spec.hasExplicitSpectrum) {
        reason = "EXPLICIT_SPECTRUM";
        std::string error = explicitlightpath::slotsOf(grid_, spec.explicitN, spec.explicitM, startSlot, numSlots);
        if (!error.empty())
            return error;
        double widthGHz = numSlots * grid_.slotWidthGHz;
        // GNPy has no filtering penalty: a channel narrower than its mode's spacing would look healthy
        if (widthGHz + 1e-9 < mode.channelSpacingGHz)
            return "m=" + std::to_string(numSlots) + " (" + ghz(widthGHz) + ") is narrower than the " + ghz(mode.channelSpacingGHz) +
                   " channel spacing of " + mode.name;
        if (spec.targetWidthGHz > 0 && std::fabs(spec.targetWidthGHz - widthGHz) > 1e-6)
            return "targetWidthGHz=" + ghz(spec.targetWidthGHz) + " conflicts with m=" + std::to_string(numSlots) + " (" + ghz(widthGHz) + ")";
    }
    else
        numSlots = (int)std::ceil(std::max(mode.channelSpacingGHz, spec.targetWidthGHz) / grid_.slotWidthGHz - 1e-9);

    // Both directions: the forward links and their reverse links
    std::vector<const Link *> links(path.links.begin(), path.links.end());
    for (const Link *l : path.links)
        links.push_back(l->reverseLink);

    // A non-sliceable transponder line port carries one lightpath: its access links are full
    cModule *network = getSimulation()->getSystemModule();
    for (const Link *l : links) {
        for (const std::string &node : {l->srcModule, l->dstModule}) {
            cModule *module = network->findModuleByPath(("." + node).c_str());
            if (module && opticalRole(module) == OpticalRole::Transponder && !module->par("sliceable").boolValue() && l->slots.any()) {
                reason = "EXPLICIT_PORT_BUSY";
                return "line port " + node + "." + (node == l->srcModule ? l->srcGate : l->dstGate) + " carries another lightpath";
            }
        }
    }

    std::bitset<NUM_SPECTRAL_SLOTS> used;
    for (const Link *l : links)
        used |= l->slots;
    if (spec.hasExplicitSpectrum) {
        for (const Link *l : links)
            for (int k = startSlot; k < startSlot + numSlots; k++)
                if (l->slots.test(k)) {
                    reason = "EXPLICIT_SLOT_BUSY";
                    return "slot " + std::to_string(k) + " is in use on " + l->srcModule + "." + l->srcGate + " -> " + l->dstModule +
                           "." + l->dstGate;
                }
    }
    else {
        startSlot = RSAFilters::findContiguousSlots(~used, numSlots);
        if (startSlot < 0) {
            reason = "EXPLICIT_SLOT_BUSY";
            return "no " + std::to_string(numSlots) + " contiguous free slots on the path";
        }
    }

    if (!oxcChannelsFree(path)) {
        reason = "EXPLICIT_NO_CHANNEL";
        return "a node degree on the path has no free channel (numChannelsPerDegree)";
    }

    option = Option();
    option.path = path;
    option.startSlot = startSlot;
    option.slotsUsed = numSlots;
    option.rateGbps = mode.rateGbps;
    option.modulationName = mode.modulation;
    option.operationalMode = mode.name;
    reason.clear();
    return "";
}

void BaseController::handleOffDemand(cXMLElement *request)
{
    int demandId = atoi(request->getAttribute("id"));
    EV << "[Controller] Off-demand received: " << demandId << endl;
    std::vector<PathStep> steps = allocator_.release(demandId);
    auto spec = demands_.find(demandId);
    if (spec != demands_.end())
        dispatchOdus(demandId, spec->second.odus, steps, ConnectionOp::Delete);
    demands_.erase(demandId);
    keptPorts_.erase(demandId);
    qot_.removeOnTeardown(demandId);
    southbound_->dispatchPath(steps, demandId, ConnectionOp::Delete);
}

void BaseController::activate(int demandId, const Option &option, const std::vector<PathStep> &committedSteps)
{
    DemandSpec &spec = demands_.at(demandId);
    spec.up = true;
    spec.lengthKm = option.path.totalLengthKm;
    spec.delay = pathDelay(option.path.totalLengthKm);
    spec.route = option.path.nodes;
    spec.lastResult = "routed";
    std::vector<PathStep> steps = committedSteps;
    provisionSteps(steps);
    southbound_->dispatchPath(steps, demandId, ConnectionOp::Create, spec.txPowerDbm);
    // after the line ports: their operational mode sets the OTUs the ODUs go in
    dispatchOdus(demandId, spec.odus, steps, ConnectionOp::Create);
    // a launch power returned to the ports' own stays theirs
    if (std::isinf(spec.txPowerDbm))
        spec.txPowerDbm = NAN;
}

void BaseController::establish(int demandId, const Option &option, const char *trigger)
{
    activate(demandId, option, allocator_.commit(demandId, option));
    qot_.registerCommitted(demandId, allocator_, trigger);
}

void BaseController::teardown(int demandId, bool keepTransponders)
{
    std::vector<PathStep> steps = allocator_.release(demandId);
    if (keepTransponders) {
        std::vector<PathStep> crossConnects;
        for (const auto &step : steps) {
            cModule *node = getSimulation()->getSystemModule()->getModuleByPath(("." + step.moduleName).c_str());
            if (opticalRole(node) == OpticalRole::Transponder)
                keptPorts_[demandId].push_back(step);
            else
                crossConnects.push_back(step);
        }
        steps = crossConnects;
    }
    DemandSpec &spec = demands_.at(demandId);
    dispatchOdus(demandId, spec.odus, steps, ConnectionOp::Delete);
    southbound_->dispatchPath(steps, demandId, ConnectionOp::Delete);
    qot_.remove(demandId, false);
    spec.up = false;
    spec.route.clear();
}

void BaseController::releaseKeptPorts(int demandId)
{
    auto kept = keptPorts_.find(demandId);
    if (kept == keptPorts_.end())
        return;
    // a port is the transponder's line port of a step, in its direction
    auto port = [](const PathStep &step) { return step.moduleName + " " + (step.outputGate.empty() ? step.inputGate : step.outputGate); };
    std::set<std::string> inUse;
    auto current = networkState.demandPathSteps.find(demandId);
    if (current != networkState.demandPathSteps.end())
        for (const auto &step : current->second)
            inUse.insert(port(step));
    std::vector<PathStep> unused;
    for (const auto &step : kept->second)
        if (!inUse.count(port(step)))
            unused.push_back(step);
    keptPorts_.erase(kept);
    auto spec = demands_.find(demandId);
    if (spec != demands_.end())
        dispatchOdus(demandId, spec->second.odus, unused, ConnectionOp::Delete);
    southbound_->dispatchPath(unused, demandId, ConnectionOp::Delete);
}

void BaseController::tearDownForDegradation(int demandId, int trigger)
{
    auto it = demands_.find(demandId);
    if (it == demands_.end() || !it->second.up)
        return;
    EV_WARN << "[Controller] Demand " << demandId << " torn down by the degradation policy (demand " << trigger
            << " degraded it below its required OSNR)\n";
    teardown(demandId);
    it->second.lastResult = "tornDown";
    tornDownDemands_++;
    logTopologyEvent("controller", "demand " + std::to_string(demandId), "degradation-policy", "major", nullptr, -1,
                     "torn down (tear-down-weakest, demand " + std::to_string(trigger) + ")", {demandId, trigger}, "service");
}

void BaseController::dispatchOdus(int demandId, const std::vector<ODUServiceConfig> &odus, const std::vector<PathStep> &steps,
                                  ConnectionOp op)
{
    if (odus.empty())
        return;
    // the line ports of the transponder steps: each appears once per direction
    std::set<std::pair<std::string, int>> ports;
    for (const auto &step : steps) {
        cModule *node = getSimulation()->getSystemModule()->getModuleByPath(("." + step.moduleName).c_str());
        if (opticalRole(node) != OpticalRole::Transponder)
            continue;
        const std::string &gate = step.outputGate.empty() ? step.inputGate : step.outputGate;
        auto open = gate.find('[');
        if (open != std::string::npos)
            ports.insert({step.moduleName, atoi(gate.c_str() + open + 1)});
    }
    for (const auto &[name, port] : ports) {
        cModule *node = getSimulation()->getSystemModule()->getModuleByPath(("." + name).c_str());
        int numODUPerOTU = node->par("numODUPerOTU").intValue();
        std::vector<ODUServiceConfig> lineOdus;
        for (ODUServiceConfig odu : odus) {
            odu.id += port * numODUPerOTU;
            odu.parentOTU = port;
            lineOdus.push_back(odu);
        }
        southbound_->sendOdus(name, lineOdus, demandId, op);
    }
}

std::string BaseController::oduError(const DemandSpec &spec) const
{
    if (spec.odus.empty())
        return "";
    for (const std::string &endpoint : {spec.src, spec.dst}) {
        std::string name = PathFinder::parseNodePortSpec(endpoint).nodeName;
        cModule *node = getSimulation()->getSystemModule()->getModuleByPath(("." + name).c_str());
        if (!node || opticalRole(node) != OpticalRole::Transponder)
            return "";   // no transponder: the path check names it
        std::string error = explicitlightpath::oduLayoutError(spec.odus, spec.rateGbps, node->par("numODUPerOTU").intValue(),
                                                              node->par("numClientPorts").intValue());
        if (!error.empty())
            return name + ": " + error;
    }
    return "";
}

std::string BaseController::rejectionCause(const std::string &reason)
{
    if (reason.rfind("QOT", 0) == 0)
        return "QoT";
    if (reason == "PROVISIONING_FAILED")
        return "Provisioning";
    if (reason.rfind("EXPLICIT", 0) == 0)
        return "Explicit";
    return reason;
}

void BaseController::recordAccepted(int demandId, const DemandSpec &spec, int optionsTried, const std::string &detail)
{
    successfulDemands++;
    acceptedTrafficGbps += spec.rateGbps;
    recordDemand(demandId, spec, true, "NONE", optionsTried, detail);
}

void BaseController::recordRejected(int demandId, DemandSpec &spec, const std::string &reason, int optionsTried,
                                    const std::string &detail)
{
    std::string cause = rejectionCause(reason);
    rejectedDemands++;
    rejectedByCause_[cause]++;
    rejectedTrafficGbps += spec.rateGbps;
    rejectedTrafficByCause_[cause] += spec.rateGbps;
    spec.lastResult = "rejected";
    if (!detail.empty())
        EV_ERROR << "[Controller] Demand " << demandId << " rejected (" << reason << "): " << detail << "\n";
    recordDemand(demandId, spec, false, reason, optionsTried, detail);
}

void BaseController::recordDemand(int id, const DemandSpec &spec, bool accepted, const std::string &reason, int optionsTried,
                                  const std::string &detail)
{
    DemandRecord rec;
    rec.id = id;
    rec.simTime = simTime().dbl();
    rec.src = spec.src;
    rec.dst = spec.dst;
    rec.rateGbps = spec.rateGbps;
    rec.accepted = accepted;
    rec.rejectionReason = reason;
    rec.optionsTried = optionsTried;
    rec.detail = detail;
    demandHistory_.push_back(rec);
}

std::set<std::string> BaseController::supportedModes(const std::string &endpoint) const
{
    // The controller learns a transponder's supported operational modes as a real one reads
    // them from the device; here it reads the transponder's supportedModes
    auto spec = PathFinder::parseNodePortSpec(endpoint);
    cModule *transponder = getSimulation()->getSystemModule()->findModuleByPath(("." + spec.nodeName).c_str());
    if (transponder == nullptr)
        throw cRuntimeError("%s: no transponder '%s'", getClassName(), spec.nodeName.c_str());
    std::set<std::string> modes;
    cStringTokenizer names(transponder->par("supportedModes").stringValue());
    while (names.hasMoreTokens()) {
        std::string name = names.nextToken();
        if (name == "OpenROADM") {
            for (const auto &mode : getOperationalModes())
                if (mode.openRoadm)
                    modes.insert(mode.name);
            continue;
        }
        if (!findOperationalMode(name))
            throw cRuntimeError("%s: transponder '%s' supports unknown operational mode '%s'", getClassName(),
                                spec.nodeName.c_str(), name.c_str());
        modes.insert(name);
    }
    if (modes.empty())
        for (const auto &mode : getOperationalModes())
            if (mode.openRoadm)
                modes.insert(mode.name);
    return modes;
}

namespace {
// Index of a degree gate ("in[k]" or "out[k]"), or -1 for any other gate (add/drop, line ports)
int degreeIndex(const std::string &gate, const char *base)
{
    std::string prefix = std::string(base) + "[";
    return gate.rfind(prefix, 0) == 0 ? atoi(gate.c_str() + prefix.size()) : -1;
}
} // namespace

bool BaseController::oxcChannelsFree(const CandidatePath &path) const
{
    // A degree of an OXC or ROADM has numChannelsPerDegree channels in each direction:
    // demux filters on its input (express or drop) and mux inputs on its output (express
    // or add). Every lightpath step through the node takes one of each, at its input and
    // output degree. ROADM add/drop ports carry one channel each and need no count.
    std::map<std::pair<std::string, int>, int> demuxUsed, muxUsed;
    for (const auto &[demandId, steps] : networkState.demandPathSteps)
        for (const auto &step : steps) {
            demuxUsed[{step.moduleName, degreeIndex(step.inputGate, "in")}]++;
            muxUsed[{step.moduleName, degreeIndex(step.outputGate, "out")}]++;
        }
    cModule *network = getSimulation()->getSystemModule();
    for (size_t i = 0; i + 1 < path.links.size(); i++) {
        const Link *in = path.links[i], *out = path.links[i + 1];
        cModule *node = network->getSubmodule(in->dstModule.c_str());
        if (!isSwitchingNode(opticalRole(node)))
            continue;
        int channels = node->par("numChannelsPerDegree").intValue();
        // forward: in at inDegree, out at outDegree; backward (paired ports): the reverse
        for (int degree : {degreeIndex(in->dstGate, "in"), degreeIndex(out->srcGate, "out")}) {
            if (degree < 0)
                continue;
            auto key = std::make_pair(in->dstModule, degree);
            if (demuxUsed[key] >= channels || muxUsed[key] >= channels)
                return false;
        }
    }
    return true;
}
