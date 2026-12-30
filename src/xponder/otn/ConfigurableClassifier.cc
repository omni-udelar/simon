//
// OMNeT Optical Network Simulator
//

#include "ConfigurableClassifier.h"

Define_Module(ConfigurableClassifier);

ConfigurableClassifier::~ConfigurableClassifier()
{
    // delete[] filters;
}

void ConfigurableClassifier::initialize(int stage)
{
    PacketClassifierBase::initialize(stage);
    if (stage == INITSTAGE_LOCAL) {
        numOutputs = gateSize("out");
    filters = new std::vector<PacketFilter *>[numOutputs];

        auto packetFilters = dynamic_cast<cValueArray *>(par("packetFilters").objectValue());
        if (packetFilters) {
            for (int i = 0; i < packetFilters->size(); i++) {
                EV << "Configuring filter " << i << " with expression: " << packetFilters->get(i).str() << EV_ENDL;
                configureFilter((cValue &)packetFilters->get(i), i);
            }
        }
    }
}

int ConfigurableClassifier::classifyPacket(Packet *packet)
{
    for (int i = 0; i < numOutputs; i++) {
        for (int j = 0; j < filters[i].size(); j++) {
            if (filters[i][j]->matches(packet)) {
                EV << "Packet matches outout " << i << " with filter " << j << EV_ENDL;
                return i;
            }
        }
    }
    return -1;
}

void ConfigurableClassifier::configureFilter(cValue &filterExpression, int i)
{
    Enter_Method("configureFilter");
    PacketFilter *newFilter = new PacketFilter;
    newFilter->setExpression(filterExpression);
    filters[i].push_back(newFilter);
}

void ConfigurableClassifier::configureFilter(const char *filterExpression, int i)
{
    Enter_Method("configureFilter");
    PacketFilter *newFilter = new PacketFilter;
    newFilter->setExpression(filterExpression);
    filters[i].push_back(newFilter);
}

void ConfigurableClassifier::clearFilters(int i)
{
    Enter_Method("clearFilters");
    for (auto *filter : filters[i])
        delete filter;
    filters[i].clear();
}

void ConfigurableClassifier::pushPacket(Packet *packet, const cGate *gate)
{
    Enter_Method("pushPacket");
    take(packet);
    checkPacketStreaming(nullptr);
    EV_INFO << "Classifying packet" << EV_FIELD(packet) << EV_ENDL;
    int index = classifyPacket(packet);
    if (index != -1) {
        handlePacketProcessed(packet);
        emit(packetPushedSignal, packet);
        pushOrSendPacket(packet, outputGates[index], consumers[index]);
    } else {
        EV << "Packet dont matches any registered client, dropping" << EV_ENDL;
    }
}
