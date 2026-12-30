//
// OMNeT Optical Network Simulator
//

package optical_network.common.controlplane;

moduleinterface IOpticalControlPlaneController
{
    parameters:
        string grid;

        xml config @mutable;
    gates:
        input in;
        output out;
}
