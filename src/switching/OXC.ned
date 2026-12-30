//
// OMNeT Optical Network Simulator
//

package optical_network.switching;

import optical_network.switching.WSS;
import optical_network.switching.SwitchMatrix;
import optical_network.common.controlplane.BaseControlPlane;
import optical_network.switching.controlplane.IOXCControlPlane;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import inet.common.lifecycle.NodeStatus;


channel IdealFiber extends OpticalFiber
{
    parameters:
        int srcAnchorX = default(50);
        int srcAnchorY = default(50);
        int destAnchorX = default(50);
        int destAnchorY = default(50);
        @display("m=m,$srcAnchorX,$srcAnchorY,$destAnchorX,$destAnchorY");

        length = 0m;   // Internal backplane — zero delay to avoid race with deliverImmediately gates
        delay = 0s;
}

module OXC
{
    parameters:
        @networkNode();
        @opticalRole(oxc);
        @display("i=abstract/opticalrouter");
        string grid = default("");
        int numDegrees = default(4);               // Number of degrees (input/output pairs) in the OXC
        int numChannelsPerDegree = default(4);     // Number of channels per degree (input/output pair)

        bool isFlexiGrid = default(true);          // If true, the OXC supports flexi-grid operation
        string typeVariety = default("default");   // Equipment catalog entry (QoT model)
        double targetPchOut @unit(dBm) = default(nan dBm); // Per-channel output power; nan keeps the catalog value
        // Per-channel output power of the drop toward a transponder (OpenROADM MW-Wr drop output,
        // -22 to +1 dBm); nan: targetPchOut. Only ROADM drop paths use it.
        double dropPchOut @unit(dBm) = default(nan dBm);

        controlplane.controlPlaneController = default(isFlexiGrid ? "OXCControlPlaneFlexi" : "OXCControlPlaneFix");
        *.grid = default(absPath(this.grid));
    gates:
        input in[numDegrees] @loose;
        output out[numDegrees] @loose;
        inout control @loose;
    submodules:
        // Node lifecycle state, driven at runtime by the INET ScenarioManager
        // (<shutdown>/<startup>/<crash module="..."/>). Declared first so it is
        // initialized before the operational elements read it.
        status: NodeStatus {
            @display("p=60,30;is=s");
        }

        wss[numDegrees]: WSS {
            @display("p=80,100,c,200;b=60,160,rect,#e8ecff");
            numPorts = default(parent.numChannelsPerDegree);
        }

        matrix: SwitchMatrix {
            @display("p=380,${100 + (parent.numDegrees - 1) * 100};b=80,${160 + (parent.numDegrees - 1) * 200},rect,#e8ffec");
            numInPorts = default(parent.numDegrees * parent.numChannelsPerDegree);
            numOutPorts = default(parent.numDegrees * parent.numChannelsPerDegree);
        }

        controlplane: BaseControlPlane;
    connections:
        for i=0..(numDegrees-1) {
            in[i] --> wss[i].lineIn;
            wss[i].lineOut --> out[i];
        }

        for i=0..(numDegrees-1), for j=0..(numChannelsPerDegree-1) {
            wss[i].demuxOut[j] --> IdealFiber {
                srcAnchorX = 100;
                srcAnchorY = int(100 * (2 * j + 1) / (2 * parent.numChannelsPerDegree + 1));
                destAnchorX = 0;
                destAnchorY = int(100 * (2 * (i * parent.numChannelsPerDegree + j) + 1) / (2 * parent.numDegrees * parent.numChannelsPerDegree + 1));
            } --> matrix.in[i * numChannelsPerDegree + j];

            matrix.out[i * numChannelsPerDegree + j] --> IdealFiber {
                srcAnchorX = 0;
                srcAnchorY = int(100 * (2 * (i * parent.numChannelsPerDegree + j) + 2) / (2 * parent.numDegrees * parent.numChannelsPerDegree + 1));
                destAnchorX = 100;
                destAnchorY = int(100 * (2 * j + 2) / (2 * parent.numChannelsPerDegree + 1));
            } --> wss[i].muxIn[j];
        }

        control <--> controlplane.control;
}
