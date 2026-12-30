//
// OMNeT Optical Network Simulator
//

#include "controller/RmsaController.h"

#include "rsa/algorithms/PathFinder.h"

#include <algorithm>

Define_Module(RmsaController);

void RmsaController::initialize()
{
    BaseController::initialize();
    rsa.setTopology(&builder.getTopology());
    qotDecisionTimeSignal_ = registerSignal("qotDecisionTime");
}

void RmsaController::routeDemand(int id, DemandSpec &spec)
{
    std::vector<Option> options = computeOptions(spec);

    if (spec.maxDelay > SIMTIME_ZERO) {
        size_t before = options.size();
        options.erase(std::remove_if(options.begin(), options.end(), [&](const Option &o) { return !withinBound(spec, o); }),
                      options.end());
        EV << "Latency bound " << spec.maxDelay << ": " << options.size() << " of " << before << " options fit" << endl;
    }

    if (options.empty()) {
        EV_ERROR << "No route for " << spec.src << " <-> " << spec.dst << " (RMSA rejection)" << endl;
        recordRejected(id, spec, "RMSA", 0);
        return;
    }

    std::vector<PathStep> steps;
    const Option *accepted = nullptr;
    for (const auto &opt : options) {
        qot_.beforeCommit(spec.src, spec.dst, spec.rateGbps);
        steps = allocator_.commit(id, opt);

        EV << endl << "==== [LINK STATE AFTER COMMIT for " << spec.src << " <-> " << spec.dst << "] ====" << endl;
        for (const auto &uptr : builder.getTopology().allLinks) {
            const Link &l = *uptr;
            EV << "  " << l.srcModule << "." << l.srcGate << " --> " << l.dstModule << "." << l.dstGate << " | Slots: [ ";
            for (size_t i = 0; i < l.slots.size(); i++)
                EV << (l.slots.test(i) ? "X" : "_") << (i != l.slots.size() - 1 ? " " : "");
            EV << " ]" << endl;
        }
        EV << "=========================================" << endl;

        if (admit(id, spec)) {
            accepted = &opt;
            break;
        }
    }

    if (accepted == nullptr) {
        recordRejected(id, spec, qot_.rejectionReason(), (int)options.size());
        return;
    }

    recordAccepted(id, spec, (int)options.size());
    activate(id, *accepted, steps);
}

bool RmsaController::admit(int demandId, const DemandSpec &spec)
{
    bool admitted = qot_.admit(demandId, spec.src, spec.dst, spec.rateGbps, allocator_);
    if (qot_.mode() != "none")
        emit(qotDecisionTimeSignal_, qot_.decisionTimeUs());
    for (int victim : qot_.takeTornDown())
        tearDownForDegradation(victim, demandId);
    return admitted;
}

bool RmsaController::withinBound(const DemandSpec &spec, const Option &option) const
{
    return spec.maxDelay == SIMTIME_ZERO || pathDelay(option.path.totalLengthKm) <= spec.maxDelay;
}

std::vector<RmsaController::Option> RmsaController::computeOptions(const DemandSpec &spec)
{
    // A lightpath uses a mode both of its transponders support
    std::set<std::string> modes, dstModes = supportedModes(spec.dst);
    for (const std::string &mode : supportedModes(spec.src))
        if (dstModes.count(mode))
            modes.insert(mode);
    std::vector<Option> options = rsa.calculateOptions(spec.src, spec.dst, spec.rateGbps, spec.targetWidthGHz, modes, spec.startSlot);
    size_t before = options.size();
    options.erase(std::remove_if(options.begin(), options.end(), [&](const Option &o) { return !oxcChannelsFree(o.path); }),
                  options.end());
    if (options.size() != before)
        EV_INFO << "[RmsaController] " << spec.src << " -> " << spec.dst << ": " << before - options.size()
                << " path(s) cross a node degree with no free channel\n";
    return options;
}

std::vector<CandidatePath> RmsaController::candidatePaths(const DemandSpec &spec)
{
    auto src = PathFinder::parseNodePortSpec(spec.src), dst = PathFinder::parseNodePortSpec(spec.dst);
    return PathFinder::findKShortestPaths(src.nodeName, dst.nodeName, 5, &builder.getTopology(), src.portIndex, dst.portIndex);
}
