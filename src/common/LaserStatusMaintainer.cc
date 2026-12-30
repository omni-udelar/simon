//
// OMNeT Optical Network Simulator
//

#include "LaserStatusMaintainer.h"

void LaserStatusMaintainer::takeOwnership(LaserStatus *obj)
{
    if (takeFn_)
        takeFn_(obj);
}

void LaserStatusMaintainer::dropAndDeleteOwned(LaserStatus *obj)
{
    if (dropFn_)
        dropFn_(obj);
    delete obj;
}

bool LaserStatusMaintainer::updateLaserStatus(LaserStatus *laserStatus)
{
    if (laserStatus->isOn()) {
        for (auto &status : inputLaserStatus) {
            if (status->getCentralFrequency() == laserStatus->getCentralFrequency()) {
                dropAndDeleteOwned(status); // Drop + delete old status
                status = laserStatus->dup(); // Duplicate new status
                takeOwnership(status);       // Take ownership of the duplicate
                return false;
            }
        }
        LaserStatus *newStatus = laserStatus->dup();
        takeOwnership(newStatus);
        inputLaserStatus.push_back(newStatus);
        return false;
    } else {
        for (auto it = inputLaserStatus.begin(); it != inputLaserStatus.end();) {
            if ((*it)->getCentralFrequency() == laserStatus->getCentralFrequency()) {
                dropAndDeleteOwned(*it);
                it = inputLaserStatus.erase(it);
                return true; // Laser was turned off
            } else {
                ++it;
            }
        }
        return false;
    }
}

std::vector<LaserStatus *> LaserStatusMaintainer::getStatusVector() const
{
    return inputLaserStatus;
}

void LaserStatusMaintainer::clear()
{
    for (auto &status : inputLaserStatus) {
        dropAndDeleteOwned(status);
    }
    inputLaserStatus.clear();
}

void LaserStatusMaintainer::setOwnershipCallbacks(
    std::function<void(LaserStatus *)> takeFn,
    std::function<void(LaserStatus *)> dropFn)
{
    takeFn_ = takeFn;
    dropFn_ = dropFn;
}
