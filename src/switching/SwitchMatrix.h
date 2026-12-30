//
// OMNeT Optical Network Simulator
//

#ifndef SWITCHMATRIX_H
#define SWITCHMATRIX_H

#include <omnetpp.h>
#include <unordered_map>

#include "common.h"
#include "common/LaserStatusMaintainer.h"
#include "messages/OpticalSignal_m.h"

#include "inet/common/SimpleModule.h"
#include "inet/common/lifecycle/ModuleOperations.h"
#include "inet/common/lifecycle/OperationalMixin.h"

using namespace omnetpp;
using namespace inet;

extern template class inet::OperationalMixin<inet::SimpleModule>;

#ifdef GNPY_INTEGRATION
class GnpyModule;  // Forward declaration
#endif

/**
 * @class SwitchMatrix
 * @brief This class interconnects input and output ports acording to the
 *  configurated routes.
 */
class SwitchMatrix : public OperationalMixin<inet::SimpleModule>
{
  public:
    virtual ~SwitchMatrix();

    typedef uint32_t Port; // Type for port identification

    Port numInPorts;  // Number of input ports
    Port numOutPorts; // Number of output ports

    // Routes are stored as a map from input port to output port
    std::unordered_map<Port, Port> routes;
    // Track output transmissionId per input port for streaming finishTx
    std::unordered_map<Port, txid_t> activeTxIds_;

    LaserStatusMaintainer *inputLaserStatus = nullptr;

    simsignal_t forwardedSignalPowerSignal;
    simsignal_t forwardedSignalGsnrSignal;
    simsignal_t droppedWhenDownSignal;
    simsignal_t nodeStateChangedSignal;

#ifdef GNPY_INTEGRATION
    GnpyModule* gnpyModule_ = nullptr;  // Cached pointer to GNPy service module
    std::string elementUid_;              // This ROADM's GNPy element UID
#endif

    virtual void initialize(int stage) override;

    virtual void handleMessageWhenUp(cMessage *msg) override;
    virtual void handleMessageWhenDown(cMessage *msg) override;

    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;

    virtual bool isInitializeStage(int stage) const override { return stage == INITSTAGE_LOCAL; }
    virtual bool isModuleStartStage(int stage) const override { return stage == ModuleStartOperation::STAGE_LOCAL; }
    virtual bool isModuleStopStage(int stage) const override { return stage == ModuleStopOperation::STAGE_LOCAL; };

    virtual void finish() override;

    /** @brief Report the node state to the channel model and listeners */
    void notifyNodeState(bool up);

  public:
    /**
     * @brief Gets the number of input ports
     * @return Number of input ports
     */
    Port getNumInPorts() const { return numInPorts; }

    /**
     * @brief Gets the number of output ports
     * @return Number of output ports
     */
    Port getNumOutPorts() const { return numOutPorts; }

    /**
     * @brief Configure a route from an input port to an output port
     * @param inPort The input port number
     * @param outPort The output port number
     * @return true if the route was configured successfully, false otherwise
     */
    bool addRoute(Port inPort, Port outPort);

    /**
     * @brief Remove a route for an input port
     * @param inPort The input port number
     * @return true if the route was removed successfully, false otherwise
     */
    bool removeRoute(Port inPort);

    /**
     * @brief Get the output port for a given input port
     * @param inPort The input port number
     * @return The output port number, or numOutPorts if no route is configured
     */
    Port getRoute(Port inPort) const;

    /**
     * @brief Check if a route is configured for an input port
     * @param inPort The input port number
     * @return true if a route is configured, false otherwise
     */
    bool hasRoute(Port inPort) const;

    /**
     * @brief Clear all configured routes
     */
    void clearRoutes();
};

#endif // SWITCHMATRIX_H
