//
// OMNeT Optical Network Simulator — transponders end to end through two ROADMs
//
// TestTransponderRoadm: a transponder pair with two client ports and two line ports,
// each line port on its own ROADM add/drop port. hostA/hostB sit on transponder[0],
// hostC/hostD on transponder[1]. The otnConfig decides which ODU, OTU and so which
// lightpath carries each client.
//
// TestTransponderRoadmIp: one client port per transponder, with an IP router in front:
// hostA - router[0] - transponder[0] ~~ transponder[1] - router[1] - hostC.
// The transponders bridge the two routers as one Ethernet link.
//

package optical_network.tests.scenario.transponder;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.Router;
import inet.node.inet.StandardHost;
import inet.node.ethernet.Eth10G;

network TestTransponderRoadm
{
    parameters:
        @display("bgb=800,500");
        **.grid = absPath("grid");

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=125,50");
        }
        grid: OpticalGrid {
            @display("p=50,50");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=400,25");
            numDevices = 4;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=550,25");
        }
        roadm[2]: ROADM {
            @display("p=200,100,r,400");
            numDegrees = 1;
            numAddsDrops = 2;
        }
        transponder[2]: OpticalTransponder {
            @display("p=200,250,r,400");
            numClientPorts = 2;
            numLinePorts = 2;
        }
        hostA: StandardHost {
            @display("p=50,200");
        }
        hostB: StandardHost {
            @display("p=50,300");
        }
        hostC: StandardHost {
            @display("p=750,200");
        }
        hostD: StandardHost {
            @display("p=750,300");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control[0] <--> roadm[0].control;
        controller.control[1] <--> roadm[1].control;
        controller.control[2] <--> transponder[0].control;
        controller.control[3] <--> transponder[1].control;

        hostA.ethg++ <--> Eth10G <--> transponder[0].ethg[0];
        hostB.ethg++ <--> Eth10G <--> transponder[0].ethg[1];
        transponder[1].ethg[0] <--> Eth10G <--> hostC.ethg++;
        transponder[1].ethg[1] <--> Eth10G <--> hostD.ethg++;

        for i=0..1 {
            transponder[0].lineOut[i] --> roadm[0].add[i];
            transponder[0].lineIn[i] <-- roadm[0].drop[i];
            transponder[1].lineOut[i] --> roadm[1].add[i];
            transponder[1].lineIn[i] <-- roadm[1].drop[i];
        }
        roadm[0].out[0] --> OpticalFiber --> roadm[1].in[0];
        roadm[0].in[0] <-- OpticalFiber <-- roadm[1].out[0];
}

network TestTransponderRoadmIp
{
    parameters:
        @display("bgb=900,400");
        **.grid = absPath("grid");

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=125,50");
        }
        grid: OpticalGrid {
            @display("p=50,50");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=450,25");
            numDevices = 4;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=600,25");
        }
        roadm[2]: ROADM {
            @display("p=300,100,r,300");
            numDegrees = 1;
            numAddsDrops = 1;
        }
        transponder[2]: OpticalTransponder {
            @display("p=300,250,r,300");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        router[2]: Router {
            @display("p=175,250,r,550");
        }
        hostA: StandardHost {
            @display("p=50,250");
        }
        hostC: StandardHost {
            @display("p=850,250");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control[0] <--> roadm[0].control;
        controller.control[1] <--> roadm[1].control;
        controller.control[2] <--> transponder[0].control;
        controller.control[3] <--> transponder[1].control;

        hostA.ethg++ <--> Eth10G <--> router[0].ethg++;
        router[0].ethg++ <--> Eth10G <--> transponder[0].ethg[0];
        transponder[1].ethg[0] <--> Eth10G <--> router[1].ethg++;
        router[1].ethg++ <--> Eth10G <--> hostC.ethg++;

        transponder[0].lineOut[0] --> roadm[0].add[0];
        transponder[0].lineIn[0] <-- roadm[0].drop[0];
        transponder[1].lineOut[0] --> roadm[1].add[0];
        transponder[1].lineIn[0] <-- roadm[1].drop[0];
        roadm[0].out[0] --> OpticalFiber --> roadm[1].in[0];
        roadm[0].in[0] <-- OpticalFiber <-- roadm[1].out[0];
}
