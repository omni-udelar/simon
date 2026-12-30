//
// OMNeT Optical Network Simulator
//

#ifndef __LASER_STATUS_MAINTAINER_H_
#define __LASER_STATUS_MAINTAINER_H_

#include "messages/OpticalSignal_m.h"
#include <omnetpp.h>
#include <vector>

/*
 * @class LaserStatusMaintainer
 * @brief Maintains a list of laser statuses, optionally managing OMNeT++ object ownership.
 *
 */
class LaserStatusMaintainer
{
    std::vector<LaserStatus *> inputLaserStatus; // List of current laser statuses
    std::function<void(LaserStatus *)> takeFn_;  // Callback to take ownership of an object
    std::function<void(LaserStatus *)> dropFn_;  // Callback to drop ownership before deletion

    void takeOwnership(LaserStatus *obj);
    void dropAndDeleteOwned(LaserStatus *obj);

  public:
    /**
     * @brief Set callbacks for proper OMNeT++ object ownership management.
     *
     * When set, duplicated LaserStatus objects will be taken via takeFn after dup(),
     * and dropped via dropFn before deletion. This is required when the
     * LaserStatusMaintainer is used inside a cChannel (OpticalFiber), where the execution context
     * differs from the channel itself.
     *
     * Usage from a cComponent (e.g. OpticalFiber::initialize()):
     *   maintainer.setOwnershipCallbacks(
     *       [this](LaserStatus *obj) { take(obj); },
     *       [this](LaserStatus *obj) { drop(obj); }
     *   );
     */
    void setOwnershipCallbacks(
        std::function<void(LaserStatus *)> takeFn,
        std::function<void(LaserStatus *)> dropFn);

    /*
     * @brief Method to update the laser status
     * @return true if the laser was updated from on to off
     */
    bool updateLaserStatus(LaserStatus *laserStatus);

    std::vector<LaserStatus *> getStatusVector() const;

    void clear();
};
#endif /* __LASER_STATUS_MAINTAINER_H_ */
