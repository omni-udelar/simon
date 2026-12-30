//
// OMNeT Optical Network Simulator: explicit network states
//
// Three ROADMs; A and B are joined by two parallel fibers, so a path must name its degree:
//
//              fiber 1 (degree 0), 80 km
//   roadmA ================================ roadmB
//      \       fiber 2 (degree 1), 80 km      /
//       \                                    /
//      80 km                              80 km
//         \                              /
//          ----------- roadmC -----------
//
// degrees: roadmA 0->B (fiber 1), 1->B (fiber 2), 2->C; roadmB 0->A (fiber 1), 1->A
// (fiber 2), 2->C; roadmC 0->A, 1->B. Every span ends in its preamplifier. trxA and trxB have
// five line ports, each on its own add/drop port, and five client ports: with no otnConfig,
// client port i rides line port i, so hostA[i] - hostB[i] travels on demand "trxA.i" ->
// "trxB.i". Every device reports to the controller; a ScenarioManager cuts fibers.
//

package optical_network.tests.scenario.networkstate;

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

network StateMesh
{
    parameters:
        int numPorts = 5;
        @display("bgb=900,600");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    types:
        channel Span extends OpticalFiber {
            length = 80km;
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
        controller: <default("RmsaController")> like IController {
            @display("p=450,30");
            numDevices = 13;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=600,30");
        }
        scenarioManager: ScenarioManager {
            @display("p=750,30");
        }

        roadmA: ROADM {
            @display("p=250,200");
            numDegrees = 3;
            numAddsDrops = parent.numPorts;
            numChannelsPerDegree = default(parent.numPorts);
        }
        roadmB: ROADM {
            @display("p=650,200");
            numDegrees = 3;
            numAddsDrops = parent.numPorts;
            numChannelsPerDegree = default(parent.numPorts);
        }
        roadmC: ROADM {
            @display("p=450,450");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        trxA: OpticalTransponder {
            @display("p=150,200");
            numClientPorts = parent.numPorts;
            numLinePorts = parent.numPorts;
        }
        trxB: OpticalTransponder {
            @display("p=750,200");
            numClientPorts = parent.numPorts;
            numLinePorts = parent.numPorts;
        }
        hostA[numPorts]: EthernetHost {
            @display("p=50,150,c,60");
            cli.destAddress = default("hostB[" + string(index) + "]");
        }
        hostB[numPorts]: EthernetHost {
            @display("p=850,150,c,60");
            cli.destAddress = default("");
        }

        // edfaXY: the preamplifier of the span from X to Y; edfaAB[k], edfaBA[k] on fiber k+1
        edfaAB[2]: OpticalAmplifier {
            @display("p=450,130,r,40");
        }
        edfaBA[2]: OpticalAmplifier {
            @display("p=450,260,r,40");
        }
        edfaAC: OpticalAmplifier {
            @display("p=330,330");
        }
        edfaCA: OpticalAmplifier {
            @display("p=370,330");
        }
        edfaCB: OpticalAmplifier {
            @display("p=530,330");
        }
        edfaBC: OpticalAmplifier {
            @display("p=570,330");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control++ <--> roadmA.control;
        controller.control++ <--> roadmB.control;
        controller.control++ <--> roadmC.control;
        controller.control++ <--> trxA.control;
        controller.control++ <--> trxB.control;
        for k=0..1 {
            controller.control++ <--> edfaAB[k].control;
            controller.control++ <--> edfaBA[k].control;
        }
        controller.control++ <--> edfaAC.control;
        controller.control++ <--> edfaCA.control;
        controller.control++ <--> edfaCB.control;
        controller.control++ <--> edfaBC.control;

        for i=0..numPorts-1 {
            hostA[i].ethg <--> Eth100M <--> trxA.ethg[i];
            trxB.ethg[i] <--> Eth100M <--> hostB[i].ethg;
            trxA.lineOut[i] --> roadmA.add[i];
            roadmA.drop[i] --> trxA.lineIn[i];
            trxB.lineOut[i] --> roadmB.add[i];
            roadmB.drop[i] --> trxB.lineIn[i];
        }

        // A <-> B, two parallel fibers
        for k=0..1 {
            roadmA.out[k] --> Span --> edfaAB[k].in++;
            edfaAB[k].out++ --> Patch --> roadmB.in[k];
            roadmB.out[k] --> Span --> edfaBA[k].in++;
            edfaBA[k].out++ --> Patch --> roadmA.in[k];
        }
        // A <-> C
        roadmA.out[2] --> Span --> edfaAC.in++;
        edfaAC.out++ --> Patch --> roadmC.in[0];
        roadmC.out[0] --> Span --> edfaCA.in++;
        edfaCA.out++ --> Patch --> roadmA.in[2];
        // C <-> B
        roadmC.out[1] --> Span --> edfaCB.in++;
        edfaCB.out++ --> Patch --> roadmB.in[2];
        roadmB.out[2] --> Span --> edfaBC.in++;
        edfaBC.out++ --> Patch --> roadmC.in[1];
}
