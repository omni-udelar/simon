//
// OMNeT Optical Network Simulator — RSA hop-limit chain
//
// A chain of four ROADMs, 1 km apart. Three sources sit on roadm[0]. dst4 sits on
// roadm[2], 4 links from a source (add, 2 fibers, drop); dst5[*] sit on roadm[3],
// 5 links away. 16QAM allows at most 4 links, QPSK 10 (src/rsa/Modulation.cc).
//
//   src[0..2] - roadm[0] - roadm[1] - roadm[2] - roadm[3]
//                                       |          |
//                                      dst4     dst5[0..1]
//

package optical_network.tests.scenario.rsa;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.common.OpticalGrid;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.xponder.OpticalTransponder;

network TestRsaChain
{
    parameters:
        @display("bgb=1000,400");
        **.grid = absPath("grid");

    submodules:
        grid: OpticalGrid {
            @display("p=50,50");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=500,50");
            numDevices = 10;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=700,50");
        }
        roadm[4]: ROADM {
            @display("p=250,200,row,200");
            numDegrees = 2;
            numAddsDrops = 3;
        }
        src[3]: OpticalTransponder {
            @display("p=100,120,col,80");
            numClientPorts = 0;
        }
        dst4: OpticalTransponder {
            @display("p=650,320");
            numClientPorts = 0;
        }
        dst5[2]: OpticalTransponder {
            @display("p=850,320,row,80");
            numClientPorts = 0;
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        for i=0..3 {
            controller.control++ <--> roadm[i].control;
        }
        for i=0..2 {
            controller.control++ <--> src[i].control;
        }
        controller.control++ <--> dst4.control;
        for i=0..1 {
            controller.control++ <--> dst5[i].control;
        }

        for i=0..2 {
            roadm[i].out[0] --> OpticalFiber --> roadm[i+1].in[0];
            roadm[i+1].out[1] --> OpticalFiber --> roadm[i].in[1];
        }

        for i=0..2 {
            src[i].lineOut[0] --> roadm[0].add[i];
            roadm[0].drop[i] --> src[i].lineIn[0];
        }
        dst4.lineOut[0] --> roadm[2].add[0];
        roadm[2].drop[0] --> dst4.lineIn[0];
        for i=0..1 {
            dst5[i].lineOut[0] --> roadm[3].add[i];
            roadm[3].drop[i] --> dst5[i].lineIn[0];
        }
}
