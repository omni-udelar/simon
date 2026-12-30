//
// OMNeT Optical Network Simulator: the amplified ROADM line shared by the test scenarios
//
//   hostA[i] - transponderA - roadmA ~~[ oxc ~~ ]~~ roadmB - transponderB - hostB[i]
//
// A hop (roadmA to roadmB, or roadmA to the OXC and the OXC to roadmB with transitOxc) is
// numSpans spans of spanKm, each ending in its preamplifier: edfaAB[] towards roadmB,
// edfaBA[] back. ROADMs and OXCs only attenuate (AGENTS.md), so the EDFAs make up the span
// loss. With transitOxc, the line crosses an OXC, which GNPy models as a Roadm.
//
// Client pair i (hostA[i], hostB[i]) sits on client port i of each transponder; with no
// otnConfig, the transponder maps client port i to line port i (TransceiverControlPlaneFix
// deriveOdus), and line port i sits on add/drop port i of its ROADM. A demand
// "transponderA.i" -> "transponderB.i" so carries pair i on its own channel. hostA[i]'s
// client app talks to hostB[i]; the ini sets when and how much.
//
// Every device reports to the controller, the amplifiers included.
//

package optical_network.tests.networks;

import optical_network.OpticalAmplifier;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import optical_network.controller.IController;
import optical_network.gnpy.GnpyModule;
import optical_network.switching.OXC;
import optical_network.switching.ROADM;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;

import inet.common.scenario.ScenarioManager;
import inet.node.ethernet.Eth100M;
import inet.node.ethernet.EthernetHost;

network AmplifiedLine
{
    parameters:
        int numClients = default(1);  // client pairs
        int numLinePorts = default(numClients);  // per transponder, each on its own add/drop port
        bool transitOxc = default(false);
        int numSpans = default(1);  // per hop
        double spanKm @unit(km) = default(80km);
        int numHops = transitOxc ? 2 : 1;
        @display("bgb=1000,450");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        grid: OpticalGrid {
            @display("p=50,40");
        }
        gnpyModule: GnpyModule {
            @display("p=150,40");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=450,40");
            numDevices = 4 + (parent.transitOxc ? 1 : 0) + 2 * parent.numHops * parent.numSpans;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=600,40");
        }
        scenarioManager: ScenarioManager {   // runtime changes (gains, attenuations); idle without a script
            @display("p=700,40");
        }

        hostA[numClients]: EthernetHost {
            @display("p=50,200,c,60");
            cli.destAddress = default("hostB[" + string(index) + "]");
        }
        transponderA: OpticalTransponder {
            @display("p=150,220");
            numClientPorts = parent.numClients;
            numLinePorts = parent.numLinePorts;
        }
        roadmA: ROADM {
            @display("p=250,220");
            numDegrees = 1;
            numAddsDrops = parent.numLinePorts;
            numChannelsPerDegree = default(max(4, parent.numLinePorts));
        }
        oxc: OXC if transitOxc {
            @display("p=500,220");
            numDegrees = 2;
            numChannelsPerDegree = default(max(4, parent.numLinePorts));
        }
        roadmB: ROADM {
            @display("p=750,220");
            numDegrees = 1;
            numAddsDrops = parent.numLinePorts;
            numChannelsPerDegree = default(max(4, parent.numLinePorts));
        }
        transponderB: OpticalTransponder {
            @display("p=850,220");
            numClientPorts = parent.numClients;
            numLinePorts = parent.numLinePorts;
        }
        hostB[numClients]: EthernetHost {
            @display("p=950,200,c,60");
            cli.destAddress = default("");
        }

        edfaAB[numHops * numSpans]: OpticalAmplifier {
            @display("p=300,150,r,60");
        }
        edfaBA[numHops * numSpans]: OpticalAmplifier {
            @display("p=300,300,r,60");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control++ <--> transponderA.control;
        controller.control++ <--> transponderB.control;
        controller.control++ <--> roadmA.control;
        controller.control++ <--> roadmB.control;
        controller.control++ <--> oxc.control if transitOxc;
        for i=0..numHops*numSpans-1 {
            controller.control++ <--> edfaAB[i].control;
            controller.control++ <--> edfaBA[i].control;
        }

        for i=0..numClients-1 {
            hostA[i].ethg <--> Eth100M <--> transponderA.ethg[i];
            transponderB.ethg[i] <--> Eth100M <--> hostB[i].ethg;
        }
        for i=0..numLinePorts-1 {
            transponderA.lineOut[i] --> roadmA.add[i];
            roadmA.drop[i] --> transponderA.lineIn[i];
            transponderB.lineOut[i] --> roadmB.add[i];
            roadmB.drop[i] --> transponderB.lineIn[i];
        }

        // roadmA -> [oxc ->] roadmB: each span ends in its EDFA; the EDFA ending a hop sits
        // right in front of the node
        roadmA.out[0] --> OpticalFiber { length = parent.spanKm; } --> edfaAB[0].in++;
        for i=1..numHops*numSpans-1 {
            edfaAB[i-1].out++ --> OpticalFiber { length = parent.spanKm; } --> edfaAB[i].in++ if i % numSpans != 0;
        }
        edfaAB[numSpans-1].out++ --> OpticalFiber { length = 0.001km; } --> oxc.in[0] if transitOxc;
        oxc.out[1] --> OpticalFiber { length = parent.spanKm; } --> edfaAB[numSpans].in++ if transitOxc;
        edfaAB[numHops*numSpans-1].out++ --> OpticalFiber { length = 0.001km; } --> roadmB.in[0];

        // and back
        roadmB.out[0] --> OpticalFiber { length = parent.spanKm; } --> edfaBA[0].in++;
        for i=1..numHops*numSpans-1 {
            edfaBA[i-1].out++ --> OpticalFiber { length = parent.spanKm; } --> edfaBA[i].in++ if i % numSpans != 0;
        }
        edfaBA[numSpans-1].out++ --> OpticalFiber { length = 0.001km; } --> oxc.in[1] if transitOxc;
        oxc.out[0] --> OpticalFiber { length = parent.spanKm; } --> edfaBA[numSpans].in++ if transitOxc;
        edfaBA[numHops*numSpans-1].out++ --> OpticalFiber { length = 0.001km; } --> roadmA.in[0];
}
