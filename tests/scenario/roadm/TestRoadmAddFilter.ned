//
// OMNeT Optical Network Simulator — the WSS behind a ROADM add port
//
// tpX and tpV sit on the add ports of the hub. First-fit puts both lightpaths on the
// same channel, on different fibers: X towards roadmA, V towards roadmB. Cutting
// hub -> roadmA restores X through roadmB, onto the degree that carries V, while tpX
// is still lit on its old channel. Only the add port's filter keeps that channel off
// the degree, where it would reach tpVfar through V's drop filter.
//

package optical_network.tests.scenario.roadm;

import optical_network.common.OpticalGrid;
import optical_network.OpticalFiber;
import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.switching.ROADM;
import optical_network.xponder.OpticalTransponder;
import inet.common.scenario.ScenarioManager;

network TestRoadmAddFilter
{
    parameters:
        @display("bgb=700,400");
        **.grid = absPath("grid");

    submodules:
        grid: OpticalGrid {
            @display("p=60,40");
        }
        lightpaths: TrafficGenerator {
            @display("p=160,40");
        }
        scenarioManager: ScenarioManager {
            @display("p=260,40");
        }
        controller: <default("AdaptiveController")> like IController {
            @display("p=360,40");
            numDevices = 7;
        }
        tpX: OpticalTransponder {
            @display("p=60,180");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        tpV: OpticalTransponder {
            @display("p=60,280");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        hub: ROADM {
            @display("p=200,230");
            numDegrees = 2;        // 0: roadmA, 1: roadmB
            numAddsDrops = 2;      // 0: tpX, 1: tpV
        }
        roadmA: ROADM {
            @display("p=450,140");
            numDegrees = 2;        // 0: hub, 1: roadmB
            numAddsDrops = 1;      // 0: tpXfar
        }
        roadmB: ROADM {
            @display("p=450,320");
            numDegrees = 2;        // 0: hub, 1: roadmA
            numAddsDrops = 1;      // 0: tpVfar
        }
        tpXfar: OpticalTransponder {
            @display("p=620,140");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        tpVfar: OpticalTransponder {
            @display("p=620,320");
            numClientPorts = 1;
            numLinePorts = 1;
        }

    connections allowunconnected:
        tpX.lineOut[0] --> hub.add[0];
        hub.drop[0] --> tpX.lineIn[0];
        tpV.lineOut[0] --> hub.add[1];
        hub.drop[1] --> tpV.lineIn[0];
        tpXfar.lineOut[0] --> roadmA.add[0];
        roadmA.drop[0] --> tpXfar.lineIn[0];
        tpVfar.lineOut[0] --> roadmB.add[0];
        roadmB.drop[0] --> tpVfar.lineIn[0];

        hub.out[0] --> OpticalFiber { length = 10km; } --> roadmA.in[0];
        roadmA.out[0] --> OpticalFiber { length = 10km; } --> hub.in[0];
        hub.out[1] --> OpticalFiber { length = 10km; } --> roadmB.in[0];
        roadmB.out[0] --> OpticalFiber { length = 10km; } --> hub.in[1];
        roadmA.out[1] --> OpticalFiber { length = 10km; } --> roadmB.in[1];
        roadmB.out[1] --> OpticalFiber { length = 10km; } --> roadmA.in[1];

        controller.control[0] <--> hub.control;
        controller.control[1] <--> roadmA.control;
        controller.control[2] <--> roadmB.control;
        controller.control[3] <--> tpX.control;
        controller.control[4] <--> tpV.control;
        controller.control[5] <--> tpXfar.control;
        controller.control[6] <--> tpVfar.control;
        lightpaths.trafficOut --> controller.trafficIn;
}
