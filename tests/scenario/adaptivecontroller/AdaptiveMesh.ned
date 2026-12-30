//
// OMNeT Optical Network Simulator: controller reaction to faults and QoT degradation
//
// Four ROADMs, one transponder each, spans of 40 km each ending in its preamplifier:
//
//            40 km
//   roadmA ---------- roadmB
//      |            /    |
//    40 km    40 km    120 km (3 spans)
//      |      /          |
//   roadmC ---------- roadmD
//            40 km
//
// trxA - trxB rides A-B and can be restored over A-C-B. trxC - trxD rides C-D; its only
// other routes (C-B-D, 160 km; C-A-B-D, 200 km) are too long for a tight latency bound.
// Every amplifier reports to the controller, so it sees the faults of every span; a
// ScenarioManager cuts, degrades and repairs fibers. hostA (on trxA) and hostB (on trxB)
// are the client of trxA - trxB.
//

package optical_network.tests.scenario.adaptivecontroller;

import optical_network.OpticalAmplifier;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import optical_network.controller.IController;
import optical_network.gnpy.GnpyModule;
import optical_network.switching.ROADM;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;

import inet.common.scenario.ScenarioManager;
import inet.node.ethernet.Eth100M;
import inet.node.ethernet.EthernetHost;

network AdaptiveMesh
{
    parameters:
        @display("bgb=800,600");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    types:
        channel Span extends OpticalFiber {
            length = 40km;
        }
        channel Patch extends OpticalFiber {
            length = 0.001km;
        }

    submodules:
        grid: OpticalGrid {
            @display("p=50,30");
        }
        gnpyModule: GnpyModule {
            @display("p=150,30");
        }
        controller: <default("AdaptiveController")> like IController {
            @display("p=400,30");
            numDevices = 22;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=550,30");
        }
        scenarioManager: ScenarioManager {
            @display("p=700,30");
        }

        // degrees: roadmA 0->B 1->C; roadmB 0->A 1->C 2->D; roadmC 0->A 1->B 2->D; roadmD 0->C 1->B
        roadmA: ROADM {
            @display("p=200,150");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        roadmB: ROADM {
            @display("p=600,150");
            numDegrees = 3;
            numAddsDrops = 1;
        }
        roadmC: ROADM {
            @display("p=200,450");
            numDegrees = 3;
            numAddsDrops = 1;
        }
        roadmD: ROADM {
            @display("p=600,450");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        trxA: OpticalTransponder {
            @display("p=100,100");
        }
        trxB: OpticalTransponder {
            @display("p=700,100");
        }
        trxC: OpticalTransponder {
            @display("p=100,500");
        }
        trxD: OpticalTransponder {
            @display("p=700,500");
        }
        hostA: EthernetHost {
            @display("p=50,170");
        }
        hostB: EthernetHost {
            @display("p=750,170");
        }

        // edfaXY: the preamplifier of the span from X to Y
        edfaAB: OpticalAmplifier {
            @display("p=400,130");
        }
        edfaBA: OpticalAmplifier {
            @display("p=400,170");
        }
        edfaAC: OpticalAmplifier {
            @display("p=180,300");
        }
        edfaCA: OpticalAmplifier {
            @display("p=220,300");
        }
        edfaCB: OpticalAmplifier {
            @display("p=380,300");
        }
        edfaBC: OpticalAmplifier {
            @display("p=420,300");
        }
        edfaCD: OpticalAmplifier {
            @display("p=400,430");
        }
        edfaDC: OpticalAmplifier {
            @display("p=400,470");
        }
        edfaBD[3]: OpticalAmplifier {
            @display("p=580,220,c,80");
        }
        edfaDB[3]: OpticalAmplifier {
            @display("p=620,220,c,80");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control++ <--> roadmA.control;
        controller.control++ <--> roadmB.control;
        controller.control++ <--> roadmC.control;
        controller.control++ <--> roadmD.control;
        controller.control++ <--> trxA.control;
        controller.control++ <--> trxB.control;
        controller.control++ <--> trxC.control;
        controller.control++ <--> trxD.control;
        controller.control++ <--> edfaAB.control;
        controller.control++ <--> edfaBA.control;
        controller.control++ <--> edfaAC.control;
        controller.control++ <--> edfaCA.control;
        controller.control++ <--> edfaCB.control;
        controller.control++ <--> edfaBC.control;
        controller.control++ <--> edfaCD.control;
        controller.control++ <--> edfaDC.control;
        for i=0..2 {
            controller.control++ <--> edfaBD[i].control;
            controller.control++ <--> edfaDB[i].control;
        }

        hostA.ethg <--> Eth100M <--> trxA.ethg[0];
        hostB.ethg <--> Eth100M <--> trxB.ethg[0];

        trxA.lineOut[0] --> roadmA.add[0];
        roadmA.drop[0] --> trxA.lineIn[0];
        trxB.lineOut[0] --> roadmB.add[0];
        roadmB.drop[0] --> trxB.lineIn[0];
        trxC.lineOut[0] --> roadmC.add[0];
        roadmC.drop[0] --> trxC.lineIn[0];
        trxD.lineOut[0] --> roadmD.add[0];
        roadmD.drop[0] --> trxD.lineIn[0];

        // A <-> B
        roadmA.out[0] --> Span --> edfaAB.in++;
        edfaAB.out++ --> Patch --> roadmB.in[0];
        roadmB.out[0] --> Span --> edfaBA.in++;
        edfaBA.out++ --> Patch --> roadmA.in[0];
        // A <-> C
        roadmA.out[1] --> Span --> edfaAC.in++;
        edfaAC.out++ --> Patch --> roadmC.in[0];
        roadmC.out[0] --> Span --> edfaCA.in++;
        edfaCA.out++ --> Patch --> roadmA.in[1];
        // C <-> B
        roadmC.out[1] --> Span --> edfaCB.in++;
        edfaCB.out++ --> Patch --> roadmB.in[1];
        roadmB.out[1] --> Span --> edfaBC.in++;
        edfaBC.out++ --> Patch --> roadmC.in[1];
        // C <-> D
        roadmC.out[2] --> Span --> edfaCD.in++;
        edfaCD.out++ --> Patch --> roadmD.in[0];
        roadmD.out[0] --> Span --> edfaDC.in++;
        edfaDC.out++ --> Patch --> roadmC.in[2];
        // B <-> D, three spans
        roadmB.out[2] --> Span --> edfaBD[0].in++;
        roadmD.out[1] --> Span --> edfaDB[0].in++;
        for i=1..2 {
            edfaBD[i-1].out++ --> Span --> edfaBD[i].in++;
            edfaDB[i-1].out++ --> Span --> edfaDB[i].in++;
        }
        edfaBD[2].out++ --> Patch --> roadmD.in[1];
        edfaDB[2].out++ --> Patch --> roadmB.in[2];
}
