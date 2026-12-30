//
// OMNeT Optical Network Simulator
//

package optical_network.common.controlplane;

moduleinterface IOpticalControlPlane
{
    parameters:
        string controlPlaneController;

        string grid;

        xml config @mutable;
    gates:
        inout control;
}
