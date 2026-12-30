//
// OMNeT Optical Network Simulator
//

#pragma once

#include "common/controlplane/ConfigData.h"
#include "inet/common/XMLUtils.h"
#include "messages/ControlPlaneMessage_m.h"
#include "southbound/AlarmTypes.h"
#include <omnetpp.h>

using namespace omnetpp;
using namespace inet;
using namespace xmlutils;

// --- Provisioning: an OpenROADM edit-config (controller -> device) ---
/// The edit-config that applies cfg to a device: <config><org-openroadm-device> with its objects
ControlPlaneMessage *editConfigMessage(const std::string &nodeName, const DeviceConfig &cfg);
/// The objects of an edit-config; throws cRuntimeError on an object it does not model
DeviceConfig parseDeviceConfig(const cXMLElement *xml);

/// One <ODU> element (OpenROADM odu names); throws cRuntimeError on a value it does not know
ODUServiceConfig parseODUElement(const cXMLElement *elem);

// --- Static OTN parse; with no OTU or ODU in it, one OTU per line port and derived ODUs ---
OTNConfig parseOTNStaticConfig(const cXMLElement *xml, int numLinePorts);

// --- Device notifications (OpenROADM alarm-notification / change-notification) ---
// The returned element is the payload of an OpticalCtrlMsg (ALARM / NOTIFICATION);
// the receiver of the message owns and deletes it.
cXMLElement *alarmNotificationToXML(const AlarmNotification &alarm);
AlarmNotification parseAlarmNotification(const cXMLElement *xml);
cXMLElement *changeNotificationToXML(const ChangeNotification &change);
ChangeNotification parseChangeNotification(const cXMLElement *xml);
cXMLElement *tcaNotificationToXML(const TcaNotification &tca);
TcaNotification parseTcaNotification(const cXMLElement *xml);
/// true if a NOTIFICATION payload is a threshold-crossing alert
bool isTcaNotification(const cXMLElement *xml);
cXMLElement *pmNotificationToXML(const PmNotification &pm);
PmNotification parsePmNotification(const cXMLElement *xml);
/// true if a NOTIFICATION payload is a PM report
bool isPmNotification(const cXMLElement *xml);

// --- Reply to a configuration (NETCONF rpc-reply) ---
/// <rpc-reply> with <ok/>, or with an <rpc-error> whose error-message is the given reason
cXMLElement *rpcReplyToXML(const std::string &error);
/// The error-message of an rpc-reply, or "" for <ok/>
std::string parseRpcReply(const cXMLElement *xml);
