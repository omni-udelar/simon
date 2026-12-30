//
// OMNeT Optical Network Simulator
//

#include "XMLMessages.h"
#include "messages/ControlPlaneMessage_m.h"

// ------------------------------------------------------------------
// Tag-name constants — single source of truth for all XML tags/attrs
// ------------------------------------------------------------------
// edit-config: NETCONF <config> holding org-openroadm-device objects
static const char *TAG_CONFIG = "config";
static const char *TAG_ORG_OPENROADM_DEVICE = "org-openroadm-device";
static const char *ATTR_OPERATION = "operation";
static const char *TAG_INTERFACE_OBJ = "interface";
static const char *TAG_NAME = "name";
static const char *TAG_IF_TYPE = "type";
static const char *TAG_SUPPORTING_PORT = "supporting-port";
static const char *TAG_NMC_CTP = "nmc-ctp";
static const char *TAG_FREQUENCY = "frequency";
static const char *TAG_WIDTH = "width";
static const char *TAG_OTSI = "otsi";
static const char *TAG_TRANSMIT_POWER = "transmit-power";
static const char *TAG_OPTICAL_OPERATIONAL_MODE = "optical-operational-mode";
static const char *TAG_ODU_CONTAINER = "odu";
static const char *TAG_ROADM_CONNECTIONS = "roadm-connections";
static const char *TAG_CONNECTION_NAME = "connection-name";
static const char *TAG_SOURCE = "source";
static const char *TAG_SRC_IF = "src-if";
static const char *TAG_DESTINATION = "destination";
static const char *TAG_DST_IF = "dst-if";
static const char *TAG_LINE_AMPLIFIER = "line-amplifier";
static const char *TAG_AMP_NUMBER = "amp-number";
static const char *TAG_TARGET_GAIN = "target-gain";
// SimON extensions on the otsi container
static const char *TAG_DEMAND_ID = "demand-id";
static const char *TAG_TCA_HIGH = "pre-fec-ber-tca-high";
static const char *TAG_TCA_LOW = "pre-fec-ber-tca-low";
// org-openroadm-interfaces identities
static const char *IF_TYPE_NMC_CTP = "openROADM-if:networkMediaChannelConnectionTerminationPoint";
static const char *IF_TYPE_OTSI = "openROADM-if:otsi";
static const char *IF_TYPE_OTN_ODU = "openROADM-if:otnOdu";
// OTU and ODU leaves (OpenROADM otu and odu names)
static const char *TAG_OTU = "OTU";
static const char *TAG_ODU = "ODU";
static const char *TAG_BITRATE = "bitrate";
static const char *TAG_TX_SAPI = "tx-sapi";
static const char *TAG_TX_DAPI = "tx-dapi";
static const char *TAG_EXPECTED_SAPI = "expected-sapi";
static const char *TAG_EXPECTED_DAPI = "expected-dapi";
static const char *TAG_PARENT_OTU = "parent-otu";
static const char *TAG_CLIENT_PORT = "client-port";
static const char *TAG_RATE = "rate";
static const char *TAG_OTUCN_N_RATE = "otucn-n-rate";
static const char *TAG_ODUFLEX_GFP_NUM_TS = "oduflex-gfp-num-ts";
static const char *TAG_ODUFLEX_CBR_SERVICE = "oduflex-cbr-service";
static const char *TAG_ODUFLEX_IMP_S = "oduflex-imp-s";
static const char *TAG_CLIENT_MAPPING = "client-mapping";
static const char *TAG_EXP_PAYLOAD_TYPE = "exp-payload-type";
static const char *TAG_TRIB_PORT_NUMBER = "trib-port-number";
static const char *TAG_TRIB_SLOTS = "trib-slots";
static const char *TAG_OPUCN_TRIB_SLOTS = "opucn-trib-slots";
static const char *ATTR_ID = "id";

// ------------------------------------------------------------------
// Helpers
// ------------------------------------------------------------------

static cXMLElement *newTextElement(const char *tagName, const char *value)
{
    auto *el = new cXMLElement(tagName, nullptr);
    el->setNodeValue(value);
    return el;
}

static std::string formatDouble(double value)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%.9g", value);
    return buf;
}

static std::string optionalText(const cXMLElement *elem, const char *tag);

// ------------------------------------------------------------------
// edit-config: DeviceConfig <-> <config><org-openroadm-device>
//
// Simplifications (docs/specification-sources.md, Southbound provisioning): only the objects
// and leaves the devices use; no NETCONF session, datastore or commit; "operation" without the
// nc: namespace, merge by default; a delete of an object the device lacks is not an error; the
// odu leaves are flat; demand-id, pre-fec-ber-tca-high/-low (otsi) and client-port,
// client-mapping (odu) are SimON extensions.
// ------------------------------------------------------------------

static cXMLElement *appendElement(cXMLElement *parent, const char *tagName)
{
    auto *el = new cXMLElement(tagName, nullptr);
    parent->appendChild(el);
    return el;
}

static void appendText(cXMLElement *parent, const char *tagName, const std::string &value)
{
    parent->appendChild(newTextElement(tagName, value.c_str()));
}

/// An interface entry: merged (no operation attribute: the NETCONF default) or deleted
static cXMLElement *appendInterface(cXMLElement *device, EditOp op, const std::string &name, const char *type)
{
    auto *iface = appendElement(device, TAG_INTERFACE_OBJ);
    if (op == EditOp::Delete)
        iface->setAttribute(ATTR_OPERATION, "delete");
    appendText(iface, TAG_NAME, name);
    appendText(iface, TAG_IF_TYPE, type);
    return iface;
}

/// The odu leaves of an ODU (flat: see the Southbound provisioning simplification)
static void appendOduLeaves(cXMLElement *parent, const ODUServiceConfig &odu)
{
    appendText(parent, TAG_RATE, toString(odu.rate.rate));
    switch (odu.rate.rate) {
        case OduRate::ODUFLEX_GFP: appendText(parent, TAG_ODUFLEX_GFP_NUM_TS, std::to_string(odu.rate.n)); break;
        case OduRate::ODUFLEX_CBR: appendText(parent, TAG_ODUFLEX_CBR_SERVICE, "ODUflex-cbr-" + std::to_string(odu.rate.n) + "G"); break;
        case OduRate::ODUFLEX_IMP: appendText(parent, TAG_ODUFLEX_IMP_S, std::to_string(odu.rate.n)); break;
        default: break;
    }
    if (odu.hasMapping)
        appendText(parent, TAG_CLIENT_MAPPING, toString(odu.mapping));
    if (odu.expPayloadType >= 0) {
        char pt[8];
        snprintf(pt, sizeof(pt), "%02X", odu.expPayloadType);
        appendText(parent, TAG_EXP_PAYLOAD_TYPE, pt);
    }
    for (auto [tag, value] : {std::pair{TAG_TX_SAPI, &odu.txSAPI}, {TAG_TX_DAPI, &odu.txDAPI},
                              {TAG_EXPECTED_SAPI, &odu.expSAPI}, {TAG_EXPECTED_DAPI, &odu.expDAPI}})
        if (!value->empty())
            appendText(parent, tag, *value);
    if (odu.tributaryPort > 0)
        appendText(parent, TAG_TRIB_PORT_NUMBER, std::to_string(odu.tributaryPort));
    if (!odu.tributarySlots.empty())
        appendText(parent, TAG_TRIB_SLOTS, formatTributarySlots(odu.tributarySlots, false));
    for (int port : odu.clientPorts)
        appendText(parent, TAG_CLIENT_PORT, std::to_string(port));
}

ControlPlaneMessage *editConfigMessage(const std::string &nodeName, const DeviceConfig &cfg)
{
    auto *root = new cXMLElement(TAG_CONFIG, nullptr);
    auto *device = appendElement(root, TAG_ORG_OPENROADM_DEVICE);

    for (auto &nmc : cfg.nmcCtps) {
        auto *iface = appendInterface(device, nmc.op, nmc.name, IF_TYPE_NMC_CTP);
        if (nmc.op == EditOp::Delete)
            continue;
        appendText(iface, TAG_SUPPORTING_PORT, nmc.supportingPort);
        auto *ctp = appendElement(iface, TAG_NMC_CTP);
        appendText(ctp, TAG_FREQUENCY, formatDouble(nmc.frequencyTHz));
        appendText(ctp, TAG_WIDTH, formatDouble(nmc.widthGHz));
    }
    for (auto &otsi : cfg.otsis) {
        auto *iface = appendInterface(device, otsi.op, otsi.name, IF_TYPE_OTSI);
        if (otsi.op == EditOp::Delete)
            continue;
        auto *leaves = appendElement(iface, TAG_OTSI);
        appendText(leaves, TAG_FREQUENCY, formatDouble(otsi.frequencyTHz));
        if (std::isinf(otsi.txPowerDbm))
            appendElement(leaves, TAG_TRANSMIT_POWER)->setAttribute(ATTR_OPERATION, "delete");
        else if (!std::isnan(otsi.txPowerDbm))
            appendText(leaves, TAG_TRANSMIT_POWER, formatDouble(otsi.txPowerDbm));
        appendText(leaves, TAG_OPTICAL_OPERATIONAL_MODE, otsi.operationalMode);
        if (otsi.demandId >= 0)
            appendText(leaves, TAG_DEMAND_ID, std::to_string(otsi.demandId));
        if (otsi.preFecBerTcaHigh > 0) {
            appendText(leaves, TAG_TCA_HIGH, formatDouble(otsi.preFecBerTcaHigh));
            appendText(leaves, TAG_TCA_LOW, formatDouble(otsi.preFecBerTcaLow));
        }
    }
    for (auto &odu : cfg.odus) {
        auto *iface = appendInterface(device, odu.op, odu.name, IF_TYPE_OTN_ODU);
        if (odu.op != EditOp::Delete)
            appendOduLeaves(appendElement(iface, TAG_ODU_CONTAINER), odu.odu);
    }
    for (auto &conn : cfg.roadmConnections) {
        auto *entry = appendElement(device, TAG_ROADM_CONNECTIONS);
        if (conn.op == EditOp::Delete)
            entry->setAttribute(ATTR_OPERATION, "delete");
        appendText(entry, TAG_CONNECTION_NAME, conn.name);
        if (conn.op == EditOp::Delete)
            continue;
        appendText(appendElement(entry, TAG_SOURCE), TAG_SRC_IF, conn.srcIf);
        appendText(appendElement(entry, TAG_DESTINATION), TAG_DST_IF, conn.dstIf);
    }
    for (auto &amp : cfg.lineAmplifiers) {
        auto *entry = appendElement(device, TAG_LINE_AMPLIFIER);
        appendText(entry, TAG_AMP_NUMBER, std::to_string(amp.ampNumber));
        appendText(entry, TAG_TARGET_GAIN, formatDouble(amp.targetGain));
    }

    auto *msg = new ControlPlaneMessage(("edit-config " + nodeName).c_str());
    msg->setXmlConfig(root);
    return msg;
}

static EditOp editOp(const cXMLElement *elem)
{
    const char *op = elem->getAttribute(ATTR_OPERATION);
    if (!op || !strcmp(op, "merge") || !strcmp(op, "create") || !strcmp(op, "replace"))
        return EditOp::Merge;
    if (!strcmp(op, "delete") || !strcmp(op, "remove"))
        return EditOp::Delete;
    throw cRuntimeError("edit-config: unknown operation '%s' (at %s)", op, elem->getSourceLocation());
}

static double numberLeaf(const cXMLElement *elem, const char *tag)
{
    std::string text = optionalText(elem, tag);
    if (text.empty())
        throw cRuntimeError("edit-config: <%s> without <%s> (at %s)", elem->getTagName(), tag, elem->getSourceLocation());
    return std::stod(text);
}

DeviceConfig parseDeviceConfig(const cXMLElement *xml)
{
    DeviceConfig cfg;
    const cXMLElement *device = xml ? xml->getFirstChildWithTag(TAG_ORG_OPENROADM_DEVICE) : nullptr;
    if (!device)
        return cfg;

    for (const cXMLElement *iface = device->getFirstChildWithTag(TAG_INTERFACE_OBJ); iface;
         iface = iface->getNextSiblingWithTag(TAG_INTERFACE_OBJ)) {
        EditOp op = editOp(iface);
        std::string name = optionalText(iface, TAG_NAME);
        std::string type = optionalText(iface, TAG_IF_TYPE);
        if (type == IF_TYPE_NMC_CTP) {
            NmcCtpInterface nmc;
            nmc.op = op;
            nmc.name = name;
            if (op == EditOp::Merge) {
                nmc.supportingPort = optionalText(iface, TAG_SUPPORTING_PORT);
                const cXMLElement *ctp = iface->getFirstChildWithTag(TAG_NMC_CTP);
                if (!ctp)
                    throw cRuntimeError("edit-config: interface %s without <nmc-ctp>", name.c_str());
                nmc.frequencyTHz = numberLeaf(ctp, TAG_FREQUENCY);
                nmc.widthGHz = numberLeaf(ctp, TAG_WIDTH);
            }
            cfg.nmcCtps.push_back(nmc);
        }
        else if (type == IF_TYPE_OTSI) {
            OtsiInterface otsi;
            otsi.op = op;
            otsi.name = name;
            if (op == EditOp::Merge) {
                const cXMLElement *leaves = iface->getFirstChildWithTag(TAG_OTSI);
                if (!leaves)
                    throw cRuntimeError("edit-config: interface %s without <otsi>", name.c_str());
                otsi.frequencyTHz = numberLeaf(leaves, TAG_FREQUENCY);
                otsi.operationalMode = optionalText(leaves, TAG_OPTICAL_OPERATIONAL_MODE);
                if (const cXMLElement *power = leaves->getFirstChildWithTag(TAG_TRANSMIT_POWER))
                    otsi.txPowerDbm = editOp(power) == EditOp::Delete ? TX_POWER_DEFAULT : numberLeaf(leaves, TAG_TRANSMIT_POWER);
                std::string demand = optionalText(leaves, TAG_DEMAND_ID);
                otsi.demandId = demand.empty() ? -1 : std::stoi(demand);
                if (leaves->getFirstChildWithTag(TAG_TCA_HIGH)) {
                    otsi.preFecBerTcaHigh = numberLeaf(leaves, TAG_TCA_HIGH);
                    otsi.preFecBerTcaLow = numberLeaf(leaves, TAG_TCA_LOW);
                }
            }
            cfg.otsis.push_back(otsi);
        }
        else if (type == IF_TYPE_OTN_ODU) {
            OduInterface odu;
            odu.op = op;
            odu.name = name;
            if (op == EditOp::Merge) {
                const cXMLElement *leaves = iface->getFirstChildWithTag(TAG_ODU_CONTAINER);
                if (!leaves)
                    throw cRuntimeError("edit-config: interface %s without <odu>", name.c_str());
                odu.odu = parseODUElement(leaves);
            }
            odu.odu.id = oduFromInterfaceName(name);
            cfg.odus.push_back(odu);
        }
        else
            throw cRuntimeError("edit-config: interface %s of type '%s' is not modelled (at %s)", name.c_str(), type.c_str(),
                                iface->getSourceLocation());
    }

    for (const cXMLElement *entry = device->getFirstChildWithTag(TAG_ROADM_CONNECTIONS); entry;
         entry = entry->getNextSiblingWithTag(TAG_ROADM_CONNECTIONS)) {
        RoadmConnection conn;
        conn.op = editOp(entry);
        conn.name = optionalText(entry, TAG_CONNECTION_NAME);
        if (const cXMLElement *src = entry->getFirstChildWithTag(TAG_SOURCE))
            conn.srcIf = optionalText(src, TAG_SRC_IF);
        if (const cXMLElement *dst = entry->getFirstChildWithTag(TAG_DESTINATION))
            conn.dstIf = optionalText(dst, TAG_DST_IF);
        cfg.roadmConnections.push_back(conn);
    }

    for (const cXMLElement *entry = device->getFirstChildWithTag(TAG_LINE_AMPLIFIER); entry;
         entry = entry->getNextSiblingWithTag(TAG_LINE_AMPLIFIER)) {
        LineAmplifier amp;
        std::string number = optionalText(entry, TAG_AMP_NUMBER);
        amp.ampNumber = number.empty() ? 1 : std::stoi(number);
        amp.targetGain = numberLeaf(entry, TAG_TARGET_GAIN);
        cfg.lineAmplifiers.push_back(amp);
    }
    return cfg;
}

static std::vector<int> parseClientPorts(const cXMLElement *oduElem)
{
    std::vector<int> ports;
    cXMLElement *child = oduElem->getFirstChildWithTag(TAG_CLIENT_PORT);
    while (child) {
        const char *text = child->getNodeValue();
        if (text)
            ports.push_back(std::stoi(text));
        child = child->getNextSiblingWithTag(TAG_CLIENT_PORT);
    }
    return ports;
}

static std::string optionalText(const cXMLElement *elem, const char *tag)
{
    const cXMLElement *child = elem->getFirstChildWithTag(tag);
    return child && child->getNodeValue() ? child->getNodeValue() : "";
}

static void readTrailTrace(const cXMLElement *elem, std::string &txSAPI, std::string &txDAPI,
                           std::string &expSAPI, std::string &expDAPI)
{
    txSAPI = optionalText(elem, TAG_TX_SAPI);
    txDAPI = optionalText(elem, TAG_TX_DAPI);
    expSAPI = optionalText(elem, TAG_EXPECTED_SAPI);
    expDAPI = optionalText(elem, TAG_EXPECTED_DAPI);
}

// The OTN names throw std::invalid_argument; report them against the XML element
template <typename F>
static auto parseOtnValue(const cXMLElement *elem, F parse)
{
    try {
        return parse();
    }
    catch (const std::exception &e) {
        throw cRuntimeError("%s (at %s)", e.what(), elem->getSourceLocation());
    }
}

static OTUServiceConfig readOTUElement(const cXMLElement *elem)
{
    OTUServiceConfig otu;
    otu.id = elem->getAttribute(ATTR_ID) ? std::stoi(elem->getAttribute(ATTR_ID)) : 0;
    std::string rate = optionalText(elem, TAG_RATE);
    if (rate.empty())
        rate = optionalText(elem, TAG_BITRATE); // legacy name, with OPUk values
    if (!rate.empty()) {
        otu.hasRate = true;
        otu.rate.rate = parseOtnValue(elem, [&] { return parseOtuRate(rate); });
        if (otu.rate.rate == OtuRate::OTUCN) {
            std::string n = optionalText(elem, TAG_OTUCN_N_RATE);
            if (n.empty())
                throw cRuntimeError("OTUCn without %s (at %s)", TAG_OTUCN_N_RATE, elem->getSourceLocation());
            otu.rate.n = std::stoi(n);
        }
    }
    readTrailTrace(elem, otu.txSAPI, otu.txDAPI, otu.expSAPI, otu.expDAPI);
    return otu;
}

static ODUServiceConfig readODUElement(const cXMLElement *elem)
{
    ODUServiceConfig odu;
    odu.id = elem->getAttribute(ATTR_ID) ? std::stoi(elem->getAttribute(ATTR_ID)) : 0;
    std::string rate = optionalText(elem, TAG_RATE);
    if (rate.empty())
        rate = optionalText(elem, TAG_BITRATE);
    odu.rate.rate = rate.empty() ? OduRate::ODU4 : parseOtnValue(elem, [&] { return parseOduRate(rate); });
    const char *parameterTag = nullptr;
    switch (odu.rate.rate) {
        case OduRate::ODUFLEX_GFP: parameterTag = TAG_ODUFLEX_GFP_NUM_TS; break;
        case OduRate::ODUFLEX_IMP: parameterTag = TAG_ODUFLEX_IMP_S; break;
        case OduRate::ODUFLEX_CBR: parameterTag = TAG_ODUFLEX_CBR_SERVICE; break;
        case OduRate::ODUCN: throw cRuntimeError("An ODUCn is not provisioned: it is the OTUCn's own ODU (at %s)", elem->getSourceLocation());
        default: break;
    }
    if (parameterTag) {
        std::string value = optionalText(elem, parameterTag);
        if (value.empty())
            throw cRuntimeError("%s without %s (at %s)", rate.c_str(), parameterTag, elem->getSourceLocation());
        // oduflex-cbr-service is an identity such as "ODUflex-cbr-25G": its rate is the number in it
        auto digits = value.find_first_of("0123456789");
        odu.rate.n = std::stoi(value.substr(odu.rate.rate == OduRate::ODUFLEX_CBR ? value.find_last_of('-') + 1 : digits));
    }
    std::string mapping = optionalText(elem, TAG_CLIENT_MAPPING);
    if (!mapping.empty()) {
        odu.hasMapping = true;
        odu.mapping = parseOtnValue(elem, [&] { return parseClientMapping(mapping); });
    }
    std::string pt = optionalText(elem, TAG_EXP_PAYLOAD_TYPE);
    if (!pt.empty())
        odu.expPayloadType = std::stoi(pt, nullptr, 16);
    readTrailTrace(elem, odu.txSAPI, odu.txDAPI, odu.expSAPI, odu.expDAPI);
    std::string parent = optionalText(elem, TAG_PARENT_OTU);
    odu.parentOTU = parent.empty() ? 0 : std::stoi(parent);
    std::string tpn = optionalText(elem, TAG_TRIB_PORT_NUMBER);
    odu.tributaryPort = tpn.empty() ? 0 : std::stoi(tpn);
    std::string slots = optionalText(elem, TAG_TRIB_SLOTS);
    if (slots.empty())
        slots = optionalText(elem, TAG_OPUCN_TRIB_SLOTS);
    odu.tributarySlots = parseTributarySlots(slots);
    odu.clientPorts = parseClientPorts(elem);
    return odu;
}

ODUServiceConfig parseODUElement(const cXMLElement *elem)
{
    return readODUElement(elem);
}

OTNConfig parseOTNStaticConfig(const cXMLElement *xml, int numLinePorts)
{
    OTNConfig config;
    if (xml) {
        for (cXMLElement *child = xml->getFirstChildWithTag(TAG_OTU); child; child = child->getNextSiblingWithTag(TAG_OTU))
            config.otus.push_back(readOTUElement(child));
        for (cXMLElement *child = xml->getFirstChildWithTag(TAG_ODU); child; child = child->getNextSiblingWithTag(TAG_ODU))
            config.odus.push_back(readODUElement(child));
    }

    // Nothing configured: one OTU per line port, its rate following the operational mode, and
    // ODUs the transponder sizes to it
    if (config.otus.empty() && config.odus.empty()) {
        EV << "No explicit OTU/ODU configuration found in XML, the transponder derives it" << endl;
        config.derived = true;
        for (int i = 0; i < numLinePorts; ++i) {
            OTUServiceConfig otu;
            otu.id = i;
            config.otus.push_back(otu);
        }
    }
    return config;
}

// ------------------------------------------------------------------
// Device notifications (org-openroadm-alarm / org-openroadm-device)
// ------------------------------------------------------------------

static const char *TAG_ALARM_NOTIFICATION = "alarm-notification";
static const char *TAG_CHANGE_NOTIFICATION = "change-notification";
static const char *TAG_RESOURCE = "resource";
static const char *TAG_DEVICE = "device";
static const char *TAG_NODE_ID = "node-id";
static const char *TAG_CIRCUIT_PACK_NAME = "circuit-pack-name";
static const char *TAG_PORT_NAME = "port-name";
static const char *TAG_INTERFACE = "interface";
static const char *TAG_INTERFACE_NAME = "interface-name";
static const char *TAG_RESOURCE_TYPE = "resourceType";
static const char *TAG_TYPE = "type";
static const char *TAG_PROBABLE_CAUSE = "probableCause";
static const char *TAG_CAUSE = "cause";
static const char *TAG_DIRECTION = "direction";
static const char *TAG_LOCATION = "location";
static const char *TAG_RAISE_TIME = "raiseTime";
static const char *TAG_SEVERITY = "severity";
static const char *TAG_CHANGE_TIME = "change-time";
static const char *TAG_CHANGED_BY = "changed-by";
static const char *TAG_SERVER_ID = "server-id";
static const char *TAG_EDIT = "edit";
static const char *TAG_TARGET = "target";
static const char *TAG_OPERATIONAL_STATE = "operational-state";
static const char *TAG_OPERATION = "operation";
static const char *TAG_PORT = "port";

/// Text of the child at the given tag path ("a/b/c"), or "" if missing
static std::string childText(const cXMLElement *xml, const std::vector<const char *> &path)
{
    const cXMLElement *el = xml;
    for (const char *tag : path) {
        el = el ? el->getFirstChildWithTag(tag) : nullptr;
        if (!el)
            return "";
    }
    return el->getNodeValue() ? el->getNodeValue() : "";
}

cXMLElement *alarmNotificationToXML(const AlarmNotification &alarm)
{
    auto *root = new cXMLElement(TAG_ALARM_NOTIFICATION, nullptr);
    root->appendChild(newTextElement(ATTR_ID, alarm.id.c_str()));

    // resource: the device and the affected entity inside it
    auto *resource = appendElement(root, TAG_RESOURCE);
    auto *device = appendElement(resource, TAG_DEVICE);
    device->appendChild(newTextElement(TAG_NODE_ID, alarm.nodeId.c_str()));
    auto *entity = appendElement(resource, TAG_RESOURCE);
    if (alarm.resourceType == ResourceType::Port) {
        auto *port = appendElement(entity, TAG_PORT);
        port->appendChild(newTextElement(TAG_CIRCUIT_PACK_NAME, alarm.circuitPackName.c_str()));
        port->appendChild(newTextElement(TAG_PORT_NAME, alarm.portName.c_str()));
    }
    else {
        auto *iface = appendElement(entity, TAG_INTERFACE);
        iface->appendChild(newTextElement(TAG_INTERFACE_NAME, alarm.interfaceName.c_str()));
    }

    auto *resourceType = appendElement(root, TAG_RESOURCE_TYPE);
    resourceType->appendChild(newTextElement(TAG_TYPE, toString(alarm.resourceType)));

    auto *cause = appendElement(root, TAG_PROBABLE_CAUSE);
    cause->appendChild(newTextElement(TAG_CAUSE, toString(alarm.cause)));
    cause->appendChild(newTextElement(TAG_DIRECTION, toString(alarm.direction)));
    cause->appendChild(newTextElement(TAG_LOCATION, toString(alarm.location)));

    root->appendChild(newTextElement(TAG_RAISE_TIME, alarm.raiseTime.str().c_str()));
    root->appendChild(newTextElement(TAG_SEVERITY, toString(alarm.severity)));
    return root;
}

AlarmNotification parseAlarmNotification(const cXMLElement *xml)
{
    if (!xml || std::string(xml->getTagName()) != TAG_ALARM_NOTIFICATION)
        throw cRuntimeError("parseAlarmNotification: <%s> is not an alarm-notification",
                            xml ? xml->getTagName() : "null");

    AlarmNotification alarm;
    alarm.id = childText(xml, {ATTR_ID});
    alarm.nodeId = childText(xml, {TAG_RESOURCE, TAG_DEVICE, TAG_NODE_ID});
    alarm.resourceType = resourceTypeFromString(childText(xml, {TAG_RESOURCE_TYPE, TAG_TYPE}));
    if (alarm.resourceType == ResourceType::Port) {
        alarm.circuitPackName = childText(xml, {TAG_RESOURCE, TAG_RESOURCE, TAG_PORT, TAG_CIRCUIT_PACK_NAME});
        alarm.portName = childText(xml, {TAG_RESOURCE, TAG_RESOURCE, TAG_PORT, TAG_PORT_NAME});
    }
    else {
        alarm.interfaceName = childText(xml, {TAG_RESOURCE, TAG_RESOURCE, TAG_INTERFACE, TAG_INTERFACE_NAME});
    }
    alarm.cause = probableCauseFromString(childText(xml, {TAG_PROBABLE_CAUSE, TAG_CAUSE}));
    alarm.direction = alarmDirectionFromString(childText(xml, {TAG_PROBABLE_CAUSE, TAG_DIRECTION}));
    alarm.location = alarmLocationFromString(childText(xml, {TAG_PROBABLE_CAUSE, TAG_LOCATION}));
    alarm.raiseTime = SimTime::parse(childText(xml, {TAG_RAISE_TIME}).c_str());
    alarm.severity = alarmSeverityFromString(childText(xml, {TAG_SEVERITY}));
    return alarm;
}

cXMLElement *changeNotificationToXML(const ChangeNotification &change)
{
    auto *root = new cXMLElement(TAG_CHANGE_NOTIFICATION, nullptr);
    root->appendChild(newTextElement(TAG_CHANGE_TIME, change.changeTime.str().c_str()));
    auto *changedBy = appendElement(root, TAG_CHANGED_BY);
    changedBy->appendChild(newTextElement(TAG_SERVER_ID, change.changedBy.c_str()));
    auto *edit = appendElement(root, TAG_EDIT);
    edit->appendChild(newTextElement(TAG_TARGET, change.target.c_str()));
    edit->appendChild(newTextElement(TAG_OPERATION, change.operation.c_str()));
    edit->appendChild(newTextElement(TAG_OPERATIONAL_STATE, toString(change.operationalState)));
    return root;
}

ChangeNotification parseChangeNotification(const cXMLElement *xml)
{
    if (!xml || std::string(xml->getTagName()) != TAG_CHANGE_NOTIFICATION)
        throw cRuntimeError("parseChangeNotification: <%s> is not a change-notification",
                            xml ? xml->getTagName() : "null");

    ChangeNotification change;
    change.changeTime = SimTime::parse(childText(xml, {TAG_CHANGE_TIME}).c_str());
    change.changedBy = childText(xml, {TAG_CHANGED_BY, TAG_SERVER_ID});
    change.target = childText(xml, {TAG_EDIT, TAG_TARGET});
    change.operation = childText(xml, {TAG_EDIT, TAG_OPERATION});
    change.operationalState = operationalStateFromString(childText(xml, {TAG_EDIT, TAG_OPERATIONAL_STATE}));
    return change;
}

// ------------------------------------------------------------------
// Threshold-crossing alert
// ------------------------------------------------------------------
static const char *TAG_TCA_NOTIFICATION = "tca-notification";
static const char *TAG_TCA_TIME = "time";
static const char *TAG_TCA_NODE = "node-id";
static const char *TAG_TCA_INTERFACE = "interface-name";
static const char *TAG_TCA_PM_TYPE = "pm-type";
static const char *TAG_TCA_DIRECTION = "direction";
static const char *TAG_TCA_VALUE = "value";
static const char *TAG_TCA_THRESHOLD = "threshold";

cXMLElement *tcaNotificationToXML(const TcaNotification &tca)
{
    auto *root = new cXMLElement(TAG_TCA_NOTIFICATION, nullptr);
    root->appendChild(newTextElement(TAG_TCA_TIME, tca.time.str().c_str()));
    root->appendChild(newTextElement(TAG_TCA_NODE, tca.nodeId.c_str()));
    root->appendChild(newTextElement(TAG_TCA_INTERFACE, tca.interfaceName.c_str()));
    root->appendChild(newTextElement(TAG_TCA_PM_TYPE, tca.pmType.c_str()));
    root->appendChild(newTextElement(TAG_TCA_DIRECTION, tca.raised ? "raised" : "cleared"));
    root->appendChild(newTextElement(TAG_TCA_VALUE, formatDouble(tca.value).c_str()));
    root->appendChild(newTextElement(TAG_TCA_THRESHOLD, formatDouble(tca.threshold).c_str()));
    return root;
}

bool isTcaNotification(const cXMLElement *xml)
{
    return xml && std::string(xml->getTagName()) == TAG_TCA_NOTIFICATION;
}

TcaNotification parseTcaNotification(const cXMLElement *xml)
{
    if (!isTcaNotification(xml))
        throw cRuntimeError("parseTcaNotification: <%s> is not a tca-notification", xml ? xml->getTagName() : "null");
    TcaNotification tca;
    tca.time = SimTime::parse(childText(xml, {TAG_TCA_TIME}).c_str());
    tca.nodeId = childText(xml, {TAG_TCA_NODE});
    tca.interfaceName = childText(xml, {TAG_TCA_INTERFACE});
    tca.pmType = childText(xml, {TAG_TCA_PM_TYPE});
    tca.raised = childText(xml, {TAG_TCA_DIRECTION}) == "raised";
    tca.value = std::stod(childText(xml, {TAG_TCA_VALUE}));
    tca.threshold = std::stod(childText(xml, {TAG_TCA_THRESHOLD}));
    return tca;
}

// ------------------------------------------------------------------
// PM report
// ------------------------------------------------------------------
static const char *TAG_PM_NOTIFICATION = "pm-notification";
static const char *TAG_PM_PORT = "port-name";

cXMLElement *pmNotificationToXML(const PmNotification &pm)
{
    auto *root = new cXMLElement(TAG_PM_NOTIFICATION, nullptr);
    root->appendChild(newTextElement(TAG_TCA_TIME, pm.time.str().c_str()));
    root->appendChild(newTextElement(TAG_TCA_NODE, pm.nodeId.c_str()));
    root->appendChild(newTextElement(TAG_PM_PORT, pm.port.c_str()));
    root->appendChild(newTextElement(TAG_TCA_PM_TYPE, pm.pmType.c_str()));
    root->appendChild(newTextElement(TAG_TCA_VALUE, formatDouble(pm.value).c_str()));
    return root;
}

bool isPmNotification(const cXMLElement *xml)
{
    return xml && std::string(xml->getTagName()) == TAG_PM_NOTIFICATION;
}

PmNotification parsePmNotification(const cXMLElement *xml)
{
    if (!isPmNotification(xml))
        throw cRuntimeError("parsePmNotification: <%s> is not a pm-notification", xml ? xml->getTagName() : "null");
    PmNotification pm;
    pm.time = SimTime::parse(childText(xml, {TAG_TCA_TIME}).c_str());
    pm.nodeId = childText(xml, {TAG_TCA_NODE});
    pm.port = childText(xml, {TAG_PM_PORT});
    pm.pmType = childText(xml, {TAG_TCA_PM_TYPE});
    pm.value = std::stod(childText(xml, {TAG_TCA_VALUE}));
    return pm;
}

// ------------------------------------------------------------------
// Reply to an edit-config (NETCONF rpc-reply: ok or rpc-error)
// ------------------------------------------------------------------
static const char *TAG_RPC_REPLY = "rpc-reply";
static const char *TAG_OK = "ok";
static const char *TAG_RPC_ERROR = "rpc-error";
static const char *TAG_ERROR_MESSAGE = "error-message";

cXMLElement *rpcReplyToXML(const std::string &error)
{
    auto *root = new cXMLElement(TAG_RPC_REPLY, nullptr);
    if (error.empty()) {
        appendElement(root, TAG_OK);
        return root;
    }
    // RFC 6241 section 4.3: a configuration the device cannot apply
    auto *rpcError = appendElement(root, TAG_RPC_ERROR);
    rpcError->appendChild(newTextElement("error-type", "application"));
    rpcError->appendChild(newTextElement("error-tag", "operation-failed"));
    rpcError->appendChild(newTextElement("error-severity", "error"));
    rpcError->appendChild(newTextElement(TAG_ERROR_MESSAGE, error.c_str()));
    return root;
}

std::string parseRpcReply(const cXMLElement *xml)
{
    if (!xml || std::string(xml->getTagName()) != TAG_RPC_REPLY)
        throw cRuntimeError("parseRpcReply: <%s> is not an rpc-reply", xml ? xml->getTagName() : "null");
    if (xml->getFirstChildWithTag(TAG_OK))
        return "";
    std::string error = childText(xml, {TAG_RPC_ERROR, TAG_ERROR_MESSAGE});
    return error.empty() ? "rpc-error" : error;
}
