package optical_network.amplifier.controlplane;

import optical_network.common.controlplane.BaseControlPlaneController;

simple AmplifierControlPlane extends BaseControlPlaneController
{
    parameters:
        @class(AmplifierControlPlane);
        @display("i=block/control");
}
