//
// OMNeT Optical Network Simulator — RMSA controller end to end
//
// numFlows transponder pairs: transponderG[i] on roadmG, transponderS[i] on roadmS,
// with a pass-through OXC between them. gen[i] pings sink[i] across its lightpath.
// Every degree has numChannelsPerDegree (default 4) channels, so a fifth flow finds
// no free channel on the OXC.
//

package optical_network.tests.scenario.rmsacontroller;

import optical_network.common.OpticalGrid;
import optical_network.OpticalFiber;
import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.switching.OXC;
import optical_network.switching.ROADM;
import optical_network.xponder.OpticalTransponder;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.StandardHost;
import inet.node.ethernet.Eth10G;

network TestRmsaController
{
    parameters:
        @display("bgb=900,500");
        int numFlows = default(3);

        **.grid = absPath("grid");

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=60,60");
        }

        grid: OpticalGrid {
            @display("p=130,60");
        }

        gen[numFlows]: StandardHost {
            @display("p=50,160,c,75");
        }

        trafficGenerator: TrafficGenerator {
            @display("p=600,390");
        }

        transponderG[numFlows]: OpticalTransponder {
            @display("p=200,160,c,75");
            numClientPorts = 1;
            numLinePorts = 1;
        }

        // Terminal ROADMs: every transponder sits on an add/drop port
        roadmG: ROADM {
            @display("p=300,160");
            numDegrees = 1;
            numAddsDrops = parent.numFlows;
        }

        // Pass-through OXC between the two terminal ROADMs
        oxc: OXC {
            @display("p=400,160");
            numDegrees = 2;
        }

        roadmS: ROADM {
            @display("p=500,160");
            numDegrees = 1;
            numAddsDrops = parent.numFlows;
        }

        transponderS[numFlows]: OpticalTransponder {
            @display("p=600,160,c,75");
            numClientPorts = 1;
            numLinePorts = 1;
        }

        sink[numFlows]: StandardHost {
            @display("p=750,160,c,75");
        }

        controller: <default("RmsaController")> like IController {
            @display("p=400,390");
            numDevices = 2 * parent.numFlows + 3;
        }

    connections allowunconnected:
        controller.control[0] <--> oxc.control;
        controller.control[2 * numFlows + 1] <--> roadmG.control;
        controller.control[2 * numFlows + 2] <--> roadmS.control;

        roadmG.out[0] --> OpticalFiber --> oxc.in[0];
        oxc.out[0] --> OpticalFiber --> roadmG.in[0];
        oxc.out[1] --> OpticalFiber --> roadmS.in[0];
        roadmS.out[0] --> OpticalFiber --> oxc.in[1];
        trafficGenerator.trafficOut --> controller.trafficIn;

        for i=0..(numFlows-1) {
            gen[i].ethg++ <--> Eth10G <--> transponderG[i].ethg[0];
            transponderS[i].ethg[0] <--> Eth10G <--> sink[i].ethg++;

            transponderG[i].lineOut[0] --> roadmG.add[i];
            roadmG.drop[i] --> transponderG[i].lineIn[0];

            transponderS[i].lineOut[0] --> roadmS.add[i];
            roadmS.drop[i] --> transponderS[i].lineIn[0];

            controller.control[2*i + 1] <--> transponderG[i].control;
            controller.control[2*i + 2] <--> transponderS[i].control;
        }
}
