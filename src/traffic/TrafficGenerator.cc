#include "TrafficGenerator.h"
#include "inet/common/XMLUtils.h"

using namespace omnetpp;
using namespace inet::xmlutils;

namespace optical_network {
namespace traffic {

Define_Module(TrafficGenerator);

TrafficGenerator::~TrafficGenerator()
{
    cancelAndDelete(timer);
}

void TrafficGenerator::initialize()
{
    config = par("configuration").xmlValue();

    if (config == nullptr) {
        throw cRuntimeError(
            "TrafficGenerator received a null XML configuration"
        );
    }

    EV_INFO << "TrafficGenerator initialized\n";
    EV_INFO << "Root XML element: "
            << config->getTagName()
            << "\n";

    timeConfigs.clear();

    cXMLElementList timeConfigElements =
        config->getChildrenByTagName("timeConfig");

    for (auto *timeConfig : timeConfigElements) {
        timeConfigs.push_back(timeConfig);
    }

    EV_INFO << "Found "
            << timeConfigs.size()
            << " timeConfig element(s)\n";

    for (size_t i = 0; i < timeConfigs.size(); ++i) {
        cXMLElement *timeConfig = timeConfigs[i];

        const char *startTime =
            getMandatoryAttribute(*timeConfig, "startTime");

        cXMLElementList demandElements =
            timeConfig->getChildrenByTagName("demand");

        EV_INFO << "timeConfig[" << i << "]"
                << ": startTime=" << startTime
                << ", demands=" << demandElements.size()
                << "\n";
    }

    timer = new cMessage("timeConfigTimer");

    scheduleNextTimeConfig();
}

void TrafficGenerator::scheduleNextTimeConfig()
{
    if (currentConfigIndex >= timeConfigs.size()) {
        EV_INFO << "No more timeConfig elements to schedule\n";
        return;
    }

    double startTime =
        atof(
            getMandatoryAttribute(
                *timeConfigs[currentConfigIndex],
                "startTime"
            )
        );

    scheduleAt(startTime, timer);

    EV_INFO << "Scheduled timeConfig["
            << currentConfigIndex
            << "] for time "
            << startTime
            << "\n";
}

void TrafficGenerator::handleMessage(cMessage *msg)
{
    if (msg != timer) {
        throw cRuntimeError(
            "TrafficGenerator received an unexpected message"
        );
    }

    EV_INFO << "Triggered timeConfig["
            << currentConfigIndex
            << "] at simulation time "
            << simTime()
            << "\n";

    cMessage *trafficEvent =
        new cMessage("trafficConfiguration");

    trafficEvent->setContextPointer(
        timeConfigs[currentConfigIndex]
    );

    send(trafficEvent, "trafficOut");

    EV_INFO << "Sent timeConfig["
            << currentConfigIndex
            << "] to the controller\n";

    currentConfigIndex++;

    scheduleNextTimeConfig();
}

}
}