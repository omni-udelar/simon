//
// OMNeT Optical Network Simulator
//

package optical_network.switching.controlplane;

import optical_network.common.controlplane.BaseControlPlaneController;
import optical_network.switching.controlplane.IOXCControlPlane;

simple OXCControlPlaneFix extends BaseControlPlaneController like IOXCControlPlane
{
    parameters:
        @class("OXCControlPlaneFix");
        string switchmatrix = default("");
        string demux = default("");

        @signal[spectrumUtilization](type="double");
        @statistic[spectrumUtilization](title="Spectrum utilization (fraction)"; source=spectrumUtilization; record=vector,mean,max,timeavg);
}
