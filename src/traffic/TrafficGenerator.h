#ifndef __OPTICAL_NETWORK_TRAFFICGENERATOR_H
#define __OPTICAL_NETWORK_TRAFFICGENERATOR_H

#include <omnetpp.h>
#include <vector>

namespace optical_network {
namespace traffic {

class TrafficGenerator : public omnetpp::cSimpleModule
{
  protected:
    omnetpp::cXMLElement *config = nullptr;
    std::vector<omnetpp::cXMLElement *> timeConfigs;

    omnetpp::cMessage *timer = nullptr;
    size_t currentConfigIndex = 0;

    void scheduleNextTimeConfig();

    virtual void initialize() override;
    virtual void handleMessage(omnetpp::cMessage *msg) override;
    virtual ~TrafficGenerator() override;
};

}
}

#endif