//
// OMNeT Optical Network Simulator
//

#ifndef __ROADM_CONTROL_PLANE_FIX_H
#define __ROADM_CONTROL_PLANE_FIX_H

#include <omnetpp.h>

#include "OXCControlPlaneFix.h"

using namespace omnetpp;

class ROADMControlPlaneFix : public OXCControlPlaneFix
{
  protected:
    int numAddsDrops;

    virtual void initialize(int stage) override;

};
#endif // __ROADM_CONTROL_PLANE_FIX_H
