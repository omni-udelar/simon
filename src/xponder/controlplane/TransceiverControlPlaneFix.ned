//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.controlplane;

import optical_network.common.controlplane.BaseControlPlaneController;
import optical_network.xponder.controlplane.ITransceiverControlPlane;

simple TransceiverControlPlaneFix extends BaseControlPlaneController like ITransceiverControlPlane
{
    parameters:
        @class(TransceiverControlPlaneFix);
}
