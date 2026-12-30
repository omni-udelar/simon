//
// OMNeT Optical Network Simulator
//

#ifndef __AMPLIFIERCONTROLPLANE_H
#define __AMPLIFIERCONTROLPLANE_H

#include "common/controlplane/BaseControlPlane.h"

class AmplifierControlPlane : public BaseControlPlane
{
  protected:
    virtual void configureModule() override;
};

#endif // __AMPLIFIERCONTROLPLANE_H
