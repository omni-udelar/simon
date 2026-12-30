//
// OMNeT Optical Network Simulator
//

package optical_network.switching.controlplane;

import optical_network.common.controlplane.IOpticalControlPlaneController;

moduleinterface IOXCControlPlane extends IOpticalControlPlaneController
{
    parameters:
        string switchmatrix;
        string demux;
}
