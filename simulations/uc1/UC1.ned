//
// OMNeT Optical Network Simulator
//

package optical_network.simulations.uc1;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import optical_network.OpticalAmplifier;
import optical_network.gnpy.GnpyModule;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.StandardHost;
import inet.node.ethernet.Eth10G;

// The line of UC1: client hosts, two transponders and two ROADMs joined by one amplified span each way
network UC1
{
    parameters:
        int n = default(1);
        // client host pairs; the first n ride one line port each, by default
        int numClients = default(n);
        @display("bgb=900,600");
    	**.grid = absPath("grid");
    	**.gnpyModule = absPath(".gnpyModule");
    submodules:
		gnpyModule: GnpyModule {
            @display("p=0,50");
        }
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
            numAddsDrops = parent.n;
            numChannelsPerDegree = parent.n;
        }

        edfa[2]: OpticalAmplifier {
            @display("p=450,140,c,80");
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
            numLinePorts = parent.n;
            numODUPerOTU = default(1);
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        
        for i=0..numClients-1 {
            hostA[i].ethg++ <--> Eth10G <--> transponder[0].ethg[i];
        }

        for i=0..n-1 {
            transponder[0].lineOut[i] --> roadm[0].add[i];
            transponder[0].lineIn[i] <-- roadm[0].drop[i];
        }

        roadm[0].out[0] --> OpticalFiber --> edfa[0].in++;
        edfa[0].out++ --> OpticalFiber --> roadm[1].in[0];
        edfa[1].in++ <-- OpticalFiber <-- roadm[1].out[0];
        roadm[0].in[0] <-- OpticalFiber <-- edfa[1].out++;

        for i=0..n-1 {
            transponder[1].lineOut[i] --> roadm[1].add[i];
            transponder[1].lineIn[i] <-- roadm[1].drop[i];
        }

        for i=0..numClients-1 {
            transponder[1].ethg[i] <--> Eth10G <--> hostB[i].ethg++;
        }

        controller.control[0] <--> roadm[0].control;
        controller.control[1] <--> roadm[1].control;
        controller.control[2] <--> transponder[0].control;
        controller.control[3] <--> transponder[1].control;
}
