//
// OMNeT Optical Network Simulator
//

package optical_network.tests.scenario.otn;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.StandardHost;
import inet.node.ethernet.EthernetLink;

network TestOTN
{
    parameters:
        int numClients = default(1);
        int numODUs = default(1);
        @display("bgb=900,600");
    **.grid = absPath("grid");
    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=125,50");
        }
        grid: OpticalGrid {
            @display("p=50,50");
        }

        hostA[numClients]: StandardHost {
            @display("p=50,200,c,75");
        }

        hostB[numClients]: StandardHost {
            @display("p=850,200,c,75");
        }

        roadm[2]: ROADM {
            @display("p=200,100,r,500");
            numDegrees = 1;
            numAddsDrops = 1;
            numChannelsPerDegree = 1;
        }

        controller: <default("RmsaController")> like IController {
            @display("p=450,25");
            numDevices = 4;
        }

        trafficGenerator: TrafficGenerator {
            @display("p=650,25");
        }

        transponder[2]: OpticalTransponder {
            @display("p=200,300,r,500");
            numClientPorts = parent.numClients;
            numLinePorts = 1;
            numODUPerOTU = parent.numODUs;
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        
        for i=0..numClients-1 {
            hostA[i].ethg++ <--> EthernetLink { datarate = default(10Gbps); } <--> transponder[0].ethg[i];
        }

        transponder[0].lineOut[0] --> roadm[0].add[0];
        transponder[0].lineIn[0] <-- roadm[0].drop[0];

        roadm[0].out[0] --> OpticalFiber --> roadm[1].in[0];
        roadm[0].in[0] <-- OpticalFiber <-- roadm[1].out[0];

        transponder[1].lineOut[0] --> roadm[1].add[0];
        transponder[1].lineIn[0] <-- roadm[1].drop[0];

        for i=0..numClients-1 {
            transponder[1].ethg[i] <--> EthernetLink { datarate = default(10Gbps); } <--> hostB[i].ethg++;
        }

        controller.control[0] <--> roadm[0].control;
        controller.control[1] <--> roadm[1].control;
        controller.control[2] <--> transponder[0].control;
        controller.control[3] <--> transponder[1].control;
}
