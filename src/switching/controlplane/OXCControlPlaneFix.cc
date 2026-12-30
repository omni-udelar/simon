//
// OMNeT Optical Network Simulator
//

#include "OXCControlPlaneFix.h"
#include "common.h"
#include "inet/common/ModuleAccess.h"
#include "switching/OpticalDemux.h"
#include "switching/SwitchMatrix.h"
#include <algorithm>

#include "common/controlplane/XMLMessages.h"
#include "common/elementAccess.h"

using namespace inet;

Define_Module(OXCControlPlaneFix);

void OXCControlPlaneFix::initialize(int stage)
{
    if (stage == INITSTAGE_LOCAL) {
        BaseControlPlane::initialize(stage);
        oxc_ = getParentModule()->getParentModule();
        numDegrees = oxc_->par("numDegrees");
        numChannelsPerDegree = oxc_->par("numChannelsPerDegree");

        // Get references to the grid modules conforming the OXC structure (demuxes, muxes, matrix)
        // and grid module for spectrum divison management
        grid_ = getModuleFromPar<OpticalGrid>(par("grid"), this);
        matrix_ = getModuleSomewhereUp<SwitchMatrix>("matrix", this);
        for (int i = 0; i < numDegrees; ++i) {
            OpticalDemux *demux = check_and_cast<OpticalDemux *>(oxc_->getSubmodule("wss", i)->getSubmodule("demux"));
            demuxes_.push_back(demux);

            OpticalMux *mux = check_and_cast<OpticalMux *>(oxc_->getSubmodule("wss", i)->getSubmodule("mux"));
            muxes_.push_back(mux);
        }

        // Create the occupation map for the wavelengths in each degree and direction
        degreeUsedWavelengths = new uint8_t **[numDegrees];
        int totalSlots = grid_->getTotalSlots();
        for (int i = 0; i < numDegrees; i++) {
            degreeUsedWavelengths[i] = new uint8_t *[2];
            for (int dir = 0; dir < 2; dir++) {
                degreeUsedWavelengths[i][dir] = new uint8_t[totalSlots];
                for (int j = 0; j < totalSlots; j++) {
                    degreeUsedWavelengths[i][dir][j] = 0;
                }
            }
        }

        spectrumUtilizationSignal = registerSignal("spectrumUtilization");
    }
}

double OXCControlPlaneFix::computeSpectrumUtilization() const
{
    int totalSlots = grid_->getTotalSlots();
    int total = numDegrees * 2 * totalSlots;
    if (total == 0)
        return 0.0;
    int used = 0;
    for (int i = 0; i < numDegrees; i++) {
        for (int dir = 0; dir < 2; dir++) {
            for (int j = 0; j < totalSlots; j++) {
                if (degreeUsedWavelengths[i][dir][j] != 0)
                    used++;
            }
        }
    }
    return static_cast<double>(used) / total;
}

void OXCControlPlaneFix::configureModule()
{
    applyConfig(parseDeviceConfig(configXml));
}

std::string OXCControlPlaneFix::createConnection(int n, int m, LinkType connectionType, int inPort, int outPort)
{
    // n = absolute low-edge startSlot (0-based over the full band)
    // m = total number of 12.5 GHz slots
    if (n < 0 || m <= 0 || n + m > grid_->getTotalSlots())
        return "slots " + std::to_string(n) + ".." + std::to_string(n + m - 1) + " are outside the band";
    // ADD enters through an add port and DROP leaves through a drop port: those are not degrees
    bool inIsDegree = connectionType != ADD;
    bool outIsDegree = connectionType != DROP;
    if ((inIsDegree && (inPort < 0 || inPort >= numDegrees)) || (!inIsDegree && (inPort < 0 || inPort >= (int)addFilters_.size())))
        return std::string("no ") + (inIsDegree ? "degree " : "add port ") + std::to_string(inPort);
    // A ROADM has as many drop ports as add ports; an OXC has none
    if ((outIsDegree && (outPort < 0 || outPort >= numDegrees)) || (!outIsDegree && (outPort < 0 || outPort >= (int)addFilters_.size())))
        return std::string("no ") + (outIsDegree ? "degree " : "drop port ") + std::to_string(outPort);

    double centerFreqTHz = grid_->getCentralFrequencyFromSlotBlock(n, m);
    double bandwidthTHz = grid_->getBandwidthFromM(m);

    EV << "  Configuring route: "
       << " (inPort=" << inPort
       << ", outPort=" << outPort
       << ", centralFrequency=" << centerFreqTHz
       << ", bandwidth=" << bandwidthTHz
       << ", type=" << linkTypeToString(connectionType) << ")" << endl;

    // The requested spectrum must be free on both degrees, in its direction. Occupancy is
    // tracked in 12.5 GHz slot units: [n, n+m-1].
    for (int i = 0; i < m; i++) {
        int slotIdx = n + i;
        if (inIsDegree && degreeUsedWavelengths[inPort][IN][slotIdx] != 0)
            return "slot " + std::to_string(slotIdx) + " is already in use on input degree " + std::to_string(inPort);
        if (outIsDegree && degreeUsedWavelengths[outPort][OUT][slotIdx] != 0)
            return "slot " + std::to_string(slotIdx) + " is already in use on output degree " + std::to_string(outPort);
    }

    // Each degree has numChannelsPerDegree demux filters and mux inputs: a connection takes one
    // of each it needs, or none (a refused connection changes nothing)
    OXCConnection rec;
    rec.n = n;
    rec.m = m;
    rec.type = connectionType;
    rec.inPort = inPort;
    rec.outPort = outPort;
    rec.demuxFilterIdx = -1;
    rec.muxInputIdx = -1;
    rec.matrixInPort = -1;

    std::string noChannel = "no free channel (numChannelsPerDegree=" + std::to_string(numChannelsPerDegree) + ") on degree ";
    int inFilter = -1, inMux = -1;
    if (inIsDegree) {
        inFilter = demuxes_[inPort]->setFilter(centerFreqTHz, bandwidthTHz);
        if (inFilter >= numChannelsPerDegree) {
            if (inFilter < demuxes_[inPort]->par("numOutputs").intValue())
                demuxes_[inPort]->clearFilter(inFilter);
            return noChannel + std::to_string(inPort);
        }
    }
    if (outIsDegree) {
        inMux = muxes_[outPort]->useFreeInput();
        if (inMux >= numChannelsPerDegree) {
            muxes_[outPort]->freeInput(inMux);
            if (inFilter >= 0)
                demuxes_[inPort]->clearFilter(inFilter);
            return noChannel + std::to_string(outPort);
        }
    }

    if (connectionType == EXPRESS) {
        int matrixIn = inPort * numChannelsPerDegree + inFilter;
        matrix_->addRoute(matrixIn, outPort * numChannelsPerDegree + inMux);
        rec.demuxFilterIdx = inFilter;
        rec.muxInputIdx = inMux;
        rec.matrixInPort = matrixIn;
        EV << "  Express route established." << endl;
    } else if (connectionType == ADD) {
        int matrixIn = numDegrees * numChannelsPerDegree + inPort;
        // An add port carries one channel: a second one on the same port gets no filter
        // (scenarios that put many demands on one line port, as GNPy replicas do)
        unsigned addFilter = addFilters_.at(inPort)->setFilter(centerFreqTHz, bandwidthTHz);
        if (addFilter == 0)
            rec.demuxFilterIdx = addFilter;
        else
            EV_WARN << "  Add port " << inPort << " already carries a channel: " << centerFreqTHz
                    << " THz is blocked" << endl;
        matrix_->addRoute(matrixIn, outPort * numChannelsPerDegree + inMux);
        rec.muxInputIdx = inMux;
        rec.matrixInPort = matrixIn;
        EV << "  Add route established." << endl;
    } else {
        int matrixIn = inPort * numChannelsPerDegree + inFilter;
        matrix_->addRoute(matrixIn, numDegrees * numChannelsPerDegree + outPort);
        rec.demuxFilterIdx = inFilter;
        rec.matrixInPort = matrixIn;
        EV << "  Drop route established." << endl;
    }

    for (int i = 0; i < m; i++) {
        int slotIdx = n + i;
        if (inIsDegree)
            degreeUsedWavelengths[inPort][IN][slotIdx] = lastUsedWavelengthId;
        if (outIsDegree)
            degreeUsedWavelengths[outPort][OUT][slotIdx] = lastUsedWavelengthId;
    }
    lastUsedWavelengthId++;

    configuredConnections.push_back(rec);
    emit(spectrumUtilizationSignal, computeSpectrumUtilization());
    return "";
}

std::string OXCControlPlaneFix::connectionPorts(const NmcCtp &src, const NmcCtp &dst, LinkType &type, int &inPort, int &outPort)
{
    // Ports are node gates: a degree is in[k] / out[k], an add or drop port add[i] / drop[i]
    auto kind = [](const std::string &port) { return port.substr(0, port.find('[')); };
    std::string from = kind(src.port), to = kind(dst.port);
    if ((from != "in" && from != "add") || (to != "out" && to != "drop"))
        return "no connection from " + src.port + " to " + dst.port;
    if (from == "add" && to == "drop")
        return "turn-back connections are not modelled";
    type = from == "add" ? ADD : to == "drop" ? DROP : EXPRESS;
    inPort = std::stoi(extractIndex(src.port));
    outPort = std::stoi(extractIndex(dst.port));
    return "";
}

void OXCControlPlaneFix::applyConfig(const DeviceConfig &cfg)
{
    // An edit-config is applied as a whole: when an object is refused, the connections it
    // created are removed again, its interfaces are restored and the reply is an rpc-error
    auto interfacesBefore = nmcCtps_;
    std::vector<std::string> created;
    auto refuseAll = [&](const std::string &reason) {
        for (auto it = created.rbegin(); it != created.rend(); ++it)
            removeConnection(*it);
        nmcCtps_ = interfacesBefore;
        refuse(reason);
    };

    // Simplification: an NMC-CTP sits directly on a node port (no OTS, OMS or MC-TTP below it) and
    // its width is the whole slot block, without OR-DEV eq. (6)'s dead bands
    for (auto &nmc : cfg.nmcCtps) {
        if (nmc.op != EditOp::Merge)
            continue;
        NmcCtp ctp{nmc.supportingPort, 0, 0};
        if (!grid_->getSlotBlockFromFrequency(nmc.frequencyTHz, nmc.widthGHz / 1e3, ctp.startSlot, ctp.numSlots))
            return refuseAll("interface " + nmc.name + ": " + std::to_string(nmc.widthGHz) + " GHz at " +
                             std::to_string(nmc.frequencyTHz) + " THz is not a block of grid slots");
        if (ctp.port.find('[') == std::string::npos)
            return refuseAll("interface " + nmc.name + ": no port '" + ctp.port + "'");
        nmcCtps_[nmc.name] = ctp;
    }

    for (auto &conn : cfg.roadmConnections) {
        if (conn.op == EditOp::Delete) {
            removeConnection(conn.name);
            continue;
        }
        // merging a connection the node has changes nothing
        if (std::any_of(configuredConnections.begin(), configuredConnections.end(), [&](const OXCConnection &c) { return c.name == conn.name; }))
            continue;
        auto src = nmcCtps_.find(conn.srcIf), dst = nmcCtps_.find(conn.dstIf);
        if (src == nmcCtps_.end() || dst == nmcCtps_.end())
            return refuseAll("roadm-connection " + conn.name + ": no interface " + (src == nmcCtps_.end() ? conn.srcIf : conn.dstIf));
        // OR-DEV 4.6.4: the frequency and width of the NMC-CTPs must match
        if (src->second.startSlot != dst->second.startSlot || src->second.numSlots != dst->second.numSlots)
            return refuseAll("roadm-connection " + conn.name + ": the frequency and width of its interfaces differ");
        LinkType type;
        int inPort, outPort;
        std::string error = connectionPorts(src->second, dst->second, type, inPort, outPort);
        if (error.empty())
            error = createConnection(src->second.startSlot, src->second.numSlots, type, inPort, outPort);
        if (!error.empty())
            return refuseAll("roadm-connection " + conn.name + ": " + error);
        configuredConnections.back().name = conn.name;
        created.push_back(conn.name);
    }

    for (auto &nmc : cfg.nmcCtps)
        if (nmc.op == EditOp::Delete)
            nmcCtps_.erase(nmc.name);
}

void OXCControlPlaneFix::removeConnection(const std::string &name)
{
    // Simplification: deleting a connection the node does not have is not an error (NETCONF
    // data-missing): a rollback deletes the whole lightpath, also on the node that refused it
    auto it = std::find_if(configuredConnections.begin(), configuredConnections.end(),
                           [&](const OXCConnection &c) { return c.name == name; });
    if (it == configuredConnections.end()) {
        EV << "  No roadm-connection " << name << " to remove." << endl;
        return;
    }
    const OXCConnection &rec = *it;
    EV << "  Removing connection " << name << ": "
       << " (inPort=" << rec.inPort
       << ", outPort=" << rec.outPort
       << ", centralFrequency=" << grid_->getCentralFrequencyFromSlotBlock(rec.n, rec.m) << " THz"
       << ", bandwidth=" << grid_->getBandwidthFromM(rec.m) << " THz"
       << ", type=" << linkTypeToString(rec.type) << ")" << endl;

    // Remove the matrix route first: it turns its channels off downstream, and closing the
    // filter then turns them off at the matrix input only, so nothing stale is left lit
    if (rec.matrixInPort >= 0) {
        matrix_->removeRoute(rec.matrixInPort);
        EV << "  Removed matrix route for input port " << rec.matrixInPort << endl;
    }

    if (rec.demuxFilterIdx >= 0) {
        OpticalDemux *filter = rec.type == ADD ? addFilters_.at(rec.inPort) : demuxes_[rec.inPort];
        filter->clearFilter(rec.demuxFilterIdx);
        EV << "  Cleared " << (rec.type == ADD ? "add" : "demux") << " filter " << rec.demuxFilterIdx << " on port " << rec.inPort << endl;
    }

    // Free mux input if one was used
    if (rec.muxInputIdx >= 0) {
        muxes_[rec.outPort]->freeInput(rec.muxInputIdx);
        EV << "  Freed mux input " << rec.muxInputIdx << " on degree " << rec.outPort << endl;
    }

    // Clear the wavelength occupation over [n, n+m-1]
    for (int i = 0; i < rec.m; i++) {
        int slotIdx = rec.n + i;
        if (rec.type != ADD)
            degreeUsedWavelengths[rec.inPort][IN][slotIdx] = 0;
        if (rec.type != DROP)
            degreeUsedWavelengths[rec.outPort][OUT][slotIdx] = 0;
    }

    configuredConnections.erase(it);
    emit(spectrumUtilizationSignal, computeSpectrumUtilization());
    EV << "  Connection removed successfully." << endl;
}
