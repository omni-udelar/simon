//
// OMNeT Optical Network Simulator
//

#include "TransceiverControlPlaneFix.h"
#include "common/controlplane/XMLMessages.h"
#include "rsa/OperationalMode.h"
#include "xponder/otn/ConfigurableClassifier.h"
#include "xponder/otn/ODUWrapper.h"
#include "xponder/otn/OTUWrapper.h"
#include "xponder/transmission/OpticalDestreamingReceiver.h"
#include "xponder/transmission/OpticalStreamingTransmitter.h"
#include "common.h"

#include "inet/common/ModuleAccess.h"
#include "inet/linklayer/ethernet/base/EthernetMacBase.h"
#include "inet/networklayer/common/NetworkInterface.h"

using namespace inet;

Define_Module(TransceiverControlPlaneFix);

void TransceiverControlPlaneFix::initialize(int stage)
{
    if (stage == INITSTAGE_LOCAL) {
        BaseControlPlane::initialize(stage);
        transponder_ = getParentModule()->getParentModule();

        numLinePorts = transponder_->par("numLinePorts").intValue();
        numODUPerOTU = transponder_->par("numODUPerOTU").intValue();

        for (int i = 0; i < numLinePorts * numODUPerOTU; i++)
            odu_.push_back(check_and_cast<ODUWrapper *>(transponder_->getSubmodule("odu", i)->getSubmodule("wrapper")));
        for (int i = 0; i < numLinePorts; i++) {
            otu_.push_back(check_and_cast<OTUWrapper *>(transponder_->getSubmodule("otu", i)->getSubmodule("wrapper")));
            cModule *transceiver = transponder_->getSubmodule("transceiver", i);
            transmitter_.push_back(check_and_cast<OpticalStreamingTransmitter *>(transceiver->getSubmodule("tx")));
            receiver_.push_back(check_and_cast<OpticalDestreamingReceiver *>(transceiver->getSubmodule("rx")));
        }
        oduConfigs.resize(numLinePorts * numODUPerOTU);

        oduMapper_ = check_and_cast<ConfigurableClassifier *>(transponder_->getSubmodule("clientToOTNMapper")->getSubmodule("classifier"));

        grid_ = getModuleFromPar<OpticalGrid>(transponder_->par("grid"), this);

    } else if (stage == INITSTAGE_NETWORK_LAYER) {
        // Associate client MAC addresses and xPonder MAC addresses to gate indexes
        cModule *clientSwitch = transponder_->getSubmodule("switch");
        int numClientInterfaces = clientSwitch->par("numEthInterfaces").intValue();
        clientPorts.resize(numClientInterfaces);

        for (int i = 0; i < numClientInterfaces; i++) {
            cModule *eth = clientSwitch->getSubmodule("eth", i);
            auto *xPonderSideInterface = check_and_cast<EthernetMacBase *>(eth->getSubmodule("mac"));
            auto *clientSideInterface = findConnectedModule<EthernetMacBase>(xPonderSideInterface->gate("phys$o"));
            if (clientSideInterface) {
                clientPorts[i] = {MacAddress(clientSideInterface->getMacAddress()),
                                  MacAddress(xPonderSideInterface->getMacAddress()),
                                  check_and_cast<NetworkInterface *>(eth)->getDatarate()};
                EV << "Mapping client MAC " << clientPorts[i].clientMacAddress
                   << " to xPonder MAC " << clientPorts[i].xPonderMacAddress << endl;
            }
        }

        cXMLElement *otnXml = const_cast<cXMLElement *>(transponder_->par("otnConfig").xmlValue());
        OTNConfig cfg = parseOTNStaticConfig(otnXml, numLinePorts);

        otus.resize(numLinePorts);
        for (int i = 0; i < numLinePorts; i++) {
            otus[i].config.id = i;
            otus[i].derivedOdus = cfg.derived;
            otus[i].derivedByDefault = cfg.derived;
        }
        for (const auto &otu : cfg.otus) {
            if (otu.id < 0 || otu.id >= numLinePorts)
                throw cRuntimeError("otnConfig: OTU %d, but the transponder has %d line ports", otu.id, numLinePorts);
            otus[otu.id].config = otu;
            otu_[otu.id]->setSAPIs(otu.txSAPI, otu.txDAPI, otu.expSAPI, otu.expDAPI);
        }
        for (const auto &odu : cfg.odus) {
            if (odu.id < 0 || odu.id >= numLinePorts * numODUPerOTU)
                throw cRuntimeError("otnConfig: ODU %d, but the transponder has %d ODUs", odu.id, numLinePorts * numODUPerOTU);
            oduConfigs[odu.id] = odu;
        }
        // Until an operational mode sets the line, an OTU without a configured rate is an OTU4
        for (int i = 0; i < numLinePorts; i++) {
            const auto &config = otus[i].config;
            applyOtuRate(i, config.hasRate ? config.rate : OtuSpec{OtuRate::OTU4, 0});
            for (int j = i * numODUPerOTU; j < (i + 1) * numODUPerOTU; j++) {
                if (!oduConfigs[j])
                    continue;
                if (!odu_[j]->isProvisioned())
                    throw cRuntimeError("otnConfig: ODU %d cannot be provisioned on %s (see the log)", j,
                                        toString(otus[i].rate).c_str());
            }
        }
        remapClients();
    }
}

void TransceiverControlPlaneFix::configureModule()
{
    // An edit-config: the OTSi interfaces of the line ports first, whose operational modes set
    // the OTUs, then the ODU interfaces in them
    DeviceConfig cfg = parseDeviceConfig(configXml);
    for (const auto &otsi : cfg.otsis) {
        configureOtsi(otsi);
        if (!configError_.empty())
            return;
    }
    if (!cfg.odus.empty())
        configureOdus(cfg.odus);
}

void TransceiverControlPlaneFix::configureOtsi(const OtsiInterface &otsi)
{
    // Simplification: the interface is found by its name, OTSI-lineIn[k] (line port k, both
    // directions, as the receiver's notifications name it), with no supporting-port
    int port = linePortFromOtsiInterfaceName(otsi.name);
    if (port < 0 || port >= numLinePorts) {
        refuse("interface " + otsi.name + ": no such line port");
        return;
    }

    // Deleting the OTSi interface: the laser goes off and the port is free for the next service
    if (otsi.op == EditOp::Delete) {
        transmitter_[port]->deprovision();
        receiver_[port]->deprovision();
        EV << "TransceiverControlPlaneFix::configureModule: Deprovisioned port " << port << endl;
        return;
    }

    // The operational mode is provisioned on the transponder, which sets its transceiver's
    // physical parameters from it. It goes first: setTxCentralFrequency() re-announces the
    // laser with the bandwidth the transceiver has at that moment.
    const OperationalMode *mode = findOperationalMode(otsi.operationalMode);
    if (!mode) {
        refuse("interface " + otsi.name + ": unknown operational mode '" + otsi.operationalMode + "'");
        return;
    }
    auto *tx = transmitter_[port];
    auto *rx = receiver_[port];
    tx->setModulationFormat(mode->modulation);
    tx->setBaudRate(mode->baudRate);
    tx->setTxOsnr(mode->txOsnr);

    // The line rate sets the OTU. Frames carry client bits only, without OTU/ODU overhead or
    // FEC, so they leave at the OTU's OPU payload rate. A rate no OTU has (non-OpenROADM
    // catalogue modes) gets the next OTU above it, and the line stays at the mode's rate.
    bool exact = false;
    OtuSpec lineOtu = otuForLineRate(mode->rateGbps, &exact);
    const auto &otuConfig = otus[port].config;
    if (otuConfig.hasRate && otuConfig.rate != lineOtu)
        EV_WARN << "TransceiverControlPlaneFix: port " << port << " configured as " << toString(otuConfig.rate)
                << ", but operational mode " << mode->name << " carries " << toString(lineOtu) << endl;
    if (otus[port].rate != lineOtu)
        applyOtuRate(port, lineOtu);
    tx->setDatarate(exact ? opuPayloadBitrate(serverOdu(lineOtu)) : mode->rateGbps * 1e9);

    rx->setModulationFormat(mode->modulation);
    rx->setBaudRate(mode->baudRate);
    // Below the lowest RX-power penalty point the mode gives no tolerance: too weak to decode
    rx->setRxSensitivity(mode->rxPower.upToBoundary.front());
    rx->setMaxInputPower(mode->maxRxPowerDbm);
    rx->setPreFecBerLimit(mode->preFecBerLimit);
    rx->setPreFecBerTca(otsi.preFecBerTcaHigh, otsi.preFecBerTcaLow);

    // The demand goes before the frequency: the laser announced on retune carries it
    if (otsi.demandId >= 0) {
        tx->setDemandId(otsi.demandId);
        EV << "TransceiverControlPlaneFix::configureModule: Set port " << port << " demandId=" << otsi.demandId << endl;
    }

    // A launch power provisioned with the service, or back to the port's own
    if (std::isinf(otsi.txPowerDbm))
        tx->restoreDefaultTxPower();
    else if (!std::isnan(otsi.txPowerDbm))
        tx->setTxPower(otsi.txPowerDbm);

    // The otsi frequency, on the grid's channel centres
    double centralFrequencyTHz = grid_->snapCentralFrequency(otsi.frequencyTHz);
    tx->setTxCentralFrequency(centralFrequencyTHz);
    rx->setRxCentralFrequency(centralFrequencyTHz);
    // The OTSi interface exists: the laser lights (a retuned one is already lit)
    tx->setLaserOn(true);

    EV << "TransceiverControlPlaneFix::configureModule: Set port " << port
       << " central frequency to " << centralFrequencyTHz << " THz"
       << " operational mode=" << otsi.operationalMode << ", " << toString(lineOtu) << endl;
}

void TransceiverControlPlaneFix::configureOdus(const std::vector<OduInterface> &interfaces)
{
    for (const auto &iface : interfaces) {
        ODUServiceConfig odu = iface.odu;
        if (odu.id < 0 || odu.id >= numLinePorts * numODUPerOTU) {
            refuse("interface " + iface.name + ": no such ODU");
            continue;
        }
        // ODU j is wired to the OTU of line port j / numODUPerOTU
        int port = odu.id / numODUPerOTU;
        odu.parentOTU = port;
        // A configured ODU replaces the derived ones of its OTU
        if (otus[port].derivedOdus) {
            otus[port].derivedOdus = false;
            for (int j = port * numODUPerOTU; j < (port + 1) * numODUPerOTU; j++)
                if (oduConfigs[j]) {
                    deprovisionOdu(j);
                    oduConfigs[j].reset();
                }
        }
        if (oduConfigs[odu.id]) {
            deprovisionOdu(odu.id);
            oduConfigs[odu.id].reset();
        }
        if (iface.op == EditOp::Delete) {
            EV << "TransceiverControlPlaneFix::configureModule: Deleted ODU " << odu.id << endl;
            restoreDerivedOdus(port);
            continue;
        }
        std::string error = provisionOdu(odu);
        if (!error.empty()) {
            // the ODU is not created; the controller undoes the service it belonged to
            EV_WARN << "TransceiverControlPlaneFix: ODU " << odu.id << " not provisioned: " << error << endl;
            refuse("ODU " + std::to_string(odu.id) + ": " + error);
            continue;
        }
        oduConfigs[odu.id] = odu;
        EV << "TransceiverControlPlaneFix::configureModule: Created ODU " << odu.id << endl;
    }
    remapClients();
}

void TransceiverControlPlaneFix::mapMACClientToODU(MacAddress clientMacAddress, int ODUInterfaceId)
{
    std::string filter = "EthernetMacHeader.src.str() == \"" + clientMacAddress.str() + "\"";
    oduMapper_->configureFilter(filter.c_str(), ODUInterfaceId);
    EV << "TransceiverControlPlane::createClientODUConnection: Configured ODU mapper filter for ODU interface "
       << ODUInterfaceId << " with filter " << filter << endl;
}

void TransceiverControlPlaneFix::remapClients()
{
    std::vector<int> owner(clientPorts.size(), -1);
    for (bool configured : {false, true})
        for (int j = 0; j < (int)oduConfigs.size(); j++) {
            if (!oduConfigs[j] || otus[j / numODUPerOTU].derivedOdus == configured)
                continue;
            for (int client : oduConfigs[j]->clientPorts)
                if (client >= 0 && client < (int)owner.size())
                    owner[client] = j;
        }
    for (int j = 0; j < (int)odu_.size(); j++)
        oduMapper_->clearFilters(j);
    for (int client = 0; client < (int)owner.size(); client++)
        if (owner[client] >= 0)
            mapMACClientToODU(clientPorts[client].clientMacAddress, owner[client]);
}

void TransceiverControlPlaneFix::applyOtuRate(int port, const OtuSpec &rate)
{
    auto &otu = otus[port];
    int first = port * numODUPerOTU, last = first + numODUPerOTU;
    for (int j = first; j < last; j++)
        if (odu_[j]->isProvisioned())
            deprovisionOdu(j);
    otu.rate = rate;
    otu.slots.reset(numTributarySlots(serverOdu(rate)));
    otu_[port]->setOtu(rate);
    EV << "TransceiverControlPlaneFix: line port " << port << " carries " << toString(rate) << ", "
       << otu.slots.size() << " tributary slots" << endl;

    if (otu.derivedOdus)
        deriveOdus(port);
    for (int j = first; j < last; j++) {
        if (!oduConfigs[j])
            continue;
        std::string error = provisionOdu(*oduConfigs[j]);
        if (!error.empty())
            EV_WARN << "TransceiverControlPlaneFix: ODU " << j << " not provisioned on " << toString(rate) << ": " << error << endl;
    }
}

void TransceiverControlPlaneFix::deriveOdus(int port)
{
    OduSpec ho = serverOdu(otus[port].rate);
    int share = numTributarySlots(ho) / numODUPerOTU;
    auto fits = [&](const OduSpec &lo) {
        int m = tributarySlotsRequired(lo, ho);
        return m > 0 && m <= share;
    };
    // One ODU on an OTUk is the OTU's own ODUk. Otherwise the largest ODUflex that fits an equal
    // share: GFP in 1.25G slots, IMP in the 5G slots of an OTUCn (ODUflex(GFP) stops at 100G).
    OduSpec lo;
    if (numODUPerOTU == 1 && ho.rate >= OduRate::ODU1 && ho.rate <= OduRate::ODU4)
        lo = ho;
    else if (ho.rate == OduRate::ODUCN) {
        lo = {OduRate::ODUFLEX_IMP, 0};
        for (int s = 5 * share; s >= 2 && lo.n == 0; s--)
            if ((s == 2 || s == 8 || s % 5 == 0) && fits({OduRate::ODUFLEX_IMP, s}))
                lo.n = s;
    } else {
        lo = {OduRate::ODUFLEX_GFP, 0};
        for (int n = std::min(share, 80); n >= 1 && lo.n == 0; n--)
            if (fits({OduRate::ODUFLEX_GFP, n}))
                lo.n = n;
        if (lo.n == 0)
            lo = {OduRate::ODU0, 0};
    }
    if ((lo.rate == OduRate::ODUFLEX_GFP || lo.rate == OduRate::ODUFLEX_IMP) && lo.n == 0)
        throw cRuntimeError("TransceiverControlPlaneFix: %d ODUs do not fit in %s", numODUPerOTU, toString(otus[port].rate).c_str());

    int numClientPorts = transponder_->par("numClientPorts").intValue();
    for (int i = 0; i < numODUPerOTU; i++) {
        ODUServiceConfig odu;
        odu.id = port * numODUPerOTU + i;
        odu.rate = lo;
        odu.parentOTU = port;
        if (odu.id < numClientPorts)
            odu.clientPorts.push_back(odu.id);
        oduConfigs[odu.id] = odu;
    }
}

void TransceiverControlPlaneFix::restoreDerivedOdus(int port)
{
    // Simplification: an OpenROADM device keeps what it was told; this transponder, built with
    // derived ODUs, goes back to them once a service's configured ODUs are all deleted
    auto &otu = otus[port];
    if (!otu.derivedByDefault || otu.derivedOdus)
        return;
    for (int j = port * numODUPerOTU; j < (port + 1) * numODUPerOTU; j++)
        if (oduConfigs[j])
            return;
    otu.derivedOdus = true;
    deriveOdus(port);
    for (int j = port * numODUPerOTU; j < (port + 1) * numODUPerOTU; j++) {
        std::string error = provisionOdu(*oduConfigs[j]);
        if (!error.empty())
            EV_WARN << "TransceiverControlPlaneFix: derived ODU " << j << " not provisioned: " << error << endl;
    }
    EV << "TransceiverControlPlaneFix: line port " << port << " is back to its derived ODUs" << endl;
}

std::string TransceiverControlPlaneFix::provisionOdu(const ODUServiceConfig &cfg)
{
    if (cfg.parentOTU != cfg.id / numODUPerOTU)
        return "ODU " + std::to_string(cfg.id) + " is wired to OTU " + std::to_string(cfg.id / numODUPerOTU) +
               ", not to OTU " + std::to_string(cfg.parentOTU);
    auto &otu = otus[cfg.parentOTU];
    OduSpec ho = serverOdu(otu.rate);

    ClientMapping mapping = cfg.hasMapping ? cfg.mapping : defaultMapping(cfg.rate);
    if (!isValidMapping(cfg.rate, mapping))
        return toString(cfg.rate) + " cannot carry Ethernet with " + toString(mapping) + " mapping";
    double clientRate = cbrClientBitrate(cfg.rate, mapping);
    for (int port : cfg.clientPorts) {
        if (port < 0 || port >= (int)clientPorts.size())
            return "no client port " + std::to_string(port);
        // A CBR mapping carries the client PHY as it is: the port must be that Ethernet rate
        if (clientRate > 0 && clientPorts[port].datarate != clientRate)
            return "client port " + std::to_string(port) + " runs at " + std::to_string(clientPorts[port].datarate / 1e9) +
                   " Gbit/s, " + toString(cfg.rate) + " CBR carries " + std::to_string(clientRate / 1e9) + " Gbit/s";
    }

    bool direct = isDirectlyMapped(cfg.rate, ho);
    int required = tributarySlotsRequired(cfg.rate, ho);
    if (required < 0)
        return toString(cfg.rate) + " cannot be carried in " + toString(otu.rate);
    int tpn = direct ? 0 : cfg.tributaryPort > 0 ? cfg.tributaryPort : cfg.id % numODUPerOTU + 1;
    if (!direct && !otu.slots.slotsOf(tpn).empty())
        return "tributary port " + std::to_string(tpn) + " is in use";
    std::vector<int> slots = cfg.tributarySlots.empty() ? otu.slots.firstFit(required) : cfg.tributarySlots;
    if ((int)slots.size() != required)
        return toString(cfg.rate) + " needs " + std::to_string(required) + " tributary slots, " +
               (cfg.tributarySlots.empty() ? std::to_string(otu.slots.numFree()) + " are free" : std::to_string(slots.size()) + " are given");
    if (direct && otu.slots.numFree() != otu.slots.size())
        return toString(cfg.rate) + " fills " + toString(otu.rate) + ", which carries other ODUs";
    // A direct mapping marks every slot with TPN -1, so nothing else is multiplexed with it
    if (!otu.slots.allocate(direct ? -1 : tpn, slots))
        return "tributary slots " + formatTributarySlots(slots, ho.rate == OduRate::ODUCN) + " are taken";

    OduProvisioning provisioning;
    provisioning.spec = cfg.rate;
    provisioning.mapping = mapping;
    provisioning.payloadType = payloadType(cfg.rate, mapping);
    provisioning.expPayloadType = cfg.expPayloadType >= 0 ? cfg.expPayloadType : provisioning.payloadType;
    provisioning.tributaryPort = tpn;
    provisioning.tributarySlots = direct ? "" : formatTributarySlots(slots, ho.rate == OduRate::ODUCN);
    odu_[cfg.id]->setSAPIs(cfg.txSAPI, cfg.txDAPI, cfg.expSAPI, cfg.expDAPI);
    odu_[cfg.id]->provision(provisioning);
    otu_[cfg.parentOTU]->addTributary(tpn, cfg.id % numODUPerOTU, cfg.rate, provisioning.tributarySlots);

    EV << "TransceiverControlPlaneFix: ODU " << cfg.id << " = " << toString(cfg.rate) << " in " << toString(otu.rate)
       << (direct ? " (direct)" : ", TPN " + std::to_string(tpn) + ", TS " + provisioning.tributarySlots) << endl;
    return "";
}

void TransceiverControlPlaneFix::deprovisionOdu(int odu)
{
    int port = odu / numODUPerOTU;
    const auto &provisioning = odu_[odu]->getProvisioning();
    if (odu_[odu]->isProvisioned()) {
        int tpn = provisioning.tributaryPort;
        otus[port].slots.release(tpn == 0 ? -1 : tpn);
        otu_[port]->removeTributary(tpn);
    }
    odu_[odu]->deprovision();
}
