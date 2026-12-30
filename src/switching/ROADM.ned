//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

import optical_network.switching.OpticalDemux;
import optical_network.switching.SwitchMatrix;
import optical_network.switching.OpticalMux;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import optical_network.switching.OXC;

module ROADM extends OXC
{
    parameters:
        @opticalRole(roadm);
        int numAddsDrops = default(4);  // Number of add/drop ports for connecting xponders

        controlplane.controlPlaneController = default(isFlexiGrid ? "ROADMControlPlaneFlexi" : "ROADMControlPlaneFix");

        matrix.numInPorts = numDegrees * numChannelsPerDegree + numAddsDrops;
        matrix.numOutPorts = numDegrees * numChannelsPerDegree + numAddsDrops;
    gates:
        input add[numAddsDrops] @loose;
        output drop[numAddsDrops] @loose;
    submodules:
        // Filters on add ports it passes only the provisioned channel
        addFilter[numAddsDrops]: OpticalDemux {
            numOutputs = 1;
        }
    connections:
        for i=0..(numAddsDrops-1) {
            add[i] --> IdealFiber --> addFilter[i].in;
            addFilter[i].out[0] --> IdealFiber --> matrix.in[numDegrees * numChannelsPerDegree + i];
            matrix.out[numDegrees * numChannelsPerDegree + i] --> IdealFiber --> drop[i];
        }
}
