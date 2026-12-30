//
// OMNeT Optical Network Simulator
//

#ifndef __CONFIGURABLECLASSIFIER_H
#define __CONFIGURABLECLASSIFIER_H

#include "inet/common/packet/PacketFilter.h"
#include "inet/queueing/base/PacketClassifierBase.h"
#include "omnetpp.h"

#include "vector"

using namespace omnetpp;
using namespace inet;
using namespace queueing;

class ConfigurableClassifier : public PacketClassifierBase
{
  protected:
    int numOutputs;
    // PacketFilter *filters;
    std::vector<PacketFilter *> *filters;

    virtual void initialize(int stage) override;
    virtual int classifyPacket(Packet *packet) override;

  public:
    virtual ~ConfigurableClassifier();

    /*
     * Configure the filter at index i.
     */
    virtual void configureFilter(cValue &filterExpresison, int i);

    /*
     * Configure the filter at index i with an expression string.
     */
    virtual void configureFilter(const char *filterExpression, int i);

    /*
     * Removes every filter of output i: no frame reaches it.
     */
    virtual void clearFilters(int i);

    virtual void pushPacket(Packet *packet, const cGate *gate) override;
};

#endif // __CONFIGURABLECLASSIFIER_H
