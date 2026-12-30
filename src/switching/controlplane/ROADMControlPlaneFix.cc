//
// OMNeT Optical Network Simulator
//

#include "ROADMControlPlaneFix.h"

#include "common.h"

using namespace inet;

Define_Module(ROADMControlPlaneFix);

void ROADMControlPlaneFix::initialize(int stage)
{
    OXCControlPlaneFix::initialize(stage);
    if (stage == INITSTAGE_LOCAL) {
        numAddsDrops = oxc_->par("numAddsDrops");
        for (int i = 0; i < numAddsDrops; ++i)
            addFilters_.push_back(check_and_cast<OpticalDemux *>(oxc_->getSubmodule("addFilter", i)));
    }
}
