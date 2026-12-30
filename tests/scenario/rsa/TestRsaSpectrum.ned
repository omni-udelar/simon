//
// OMNeT Optical Network Simulator — RSA spectrum exhaustion
//
// Two ROADMs joined by one fiber pair, with two sliceable transponder pairs: a[k] on
// roadmA talks to b[k] on roadmB. Each transponder's add/drop link only carries its own
// channels, so the shared fiber is the first link to run out of slots.
//

package optical_network.tests.scenario.rsa;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.common.OpticalGrid;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.xponder.OpticalTransponder;

network TestRsaSpectrum
{
    parameters:
        @display("bgb=700,300");
        **.grid = absPath("grid");

    submodules:
        grid: OpticalGrid {
            @display("p=50,50");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=350,50");
            numDevices = 6;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=550,50");
        }
        roadmA: ROADM {
            @display("p=200,180");
            numDegrees = 1;
            numAddsDrops = 2;
            // more channels than the 344-slot grid can hold, so slots run out first
            numChannelsPerDegree = 64;
        }
        roadmB: ROADM {
            @display("p=500,180");
            numDegrees = 1;
            numAddsDrops = 2;
            numChannelsPerDegree = 64;
        }
        a[2]: OpticalTransponder {
            @display("p=80,140,col,80");
            numClientPorts = 0;
            sliceable = true;
        }
        b[2]: OpticalTransponder {
            @display("p=620,140,col,80");
            numClientPorts = 0;
            sliceable = true;
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control++ <--> roadmA.control;
        controller.control++ <--> roadmB.control;
        for i=0..1 {
            controller.control++ <--> a[i].control;
            controller.control++ <--> b[i].control;
            a[i].lineOut[0] --> roadmA.add[i];
            roadmA.drop[i] --> a[i].lineIn[0];
            b[i].lineOut[0] --> roadmB.add[i];
            roadmB.drop[i] --> b[i].lineIn[0];
        }
        roadmA.out[0] --> OpticalFiber --> roadmB.in[0];
        roadmB.out[0] --> OpticalFiber --> roadmA.in[0];
}
