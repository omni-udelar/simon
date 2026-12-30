//
// OMNeT Optical Network Simulator
//

package optical_network.common.controlplane;

import optical_network.common.controlplane.IOpticalControlPlane;
import optical_network.common.controlplane.IOpticalControlPlaneController;
import optical_network.southbound.OpticalNodeAgent;
import inet.queueing.server.PacketServer;
import inet.queueing.queue.PacketQueue;

module BaseControlPlane like IOpticalControlPlane
{
    parameters:
        @display("i=block/cogwheel");
        xml config = default(xml("<config></config>")) @mutable;
        string controlPlaneController = default("");
        string grid = default("");
    gates:
        inout control;
    submodules:
        // Etapa 3: agente adaptador entre el protocolo southbound y el hardware
        agent: OpticalNodeAgent {
            @display("p=100,200");
        }
        cpcontroller: <controlPlaneController> like IOpticalControlPlaneController {
            @display("p=100,100");
            config = default(xml("<config></config>"));
            grid = default("");
        }
        queue: PacketQueue {
            @display("p=300,100");
        }
    connections:
        // Flujo northbound: controlador → agente → queue → cpcontroller
        control$i --> agent.controlIn;
        agent.toQueue --> queue.in;
        queue.out --> cpcontroller.in;

        // Flujo southbound: cpcontroller → agente → controlador
        cpcontroller.out --> agent.fromCpCtrl;
        agent.controlOut --> control$o;
}



simple BaseControlPlaneController extends PacketServer like IOpticalControlPlaneController
{
    parameters:
        @class(BaseControlPlane);
        xml config = default(xml("<config></config>")) @mutable;
        string grid = default("");
        processingTime = default(0s);
}
