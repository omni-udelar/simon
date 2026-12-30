//
// OMNeT Optical Network Simulator — GNPy transmission_main_example with ROADMs
//
// TestGnpyTransmissionExample with a ROADM at each end, so the add, drop and
// ROADM equalization paths are checked against GNPy:
//
//   Site_A --> roadm Site_A --> Booster1 --> Span1 (80km SSMF) --> Edfa1 --> roadm Site_B --> Site_B
//
// GNPy's twin is roadm_example_network.json, run with --no-insert-edfas. GNPy's
// design needs an amplifier between a ROADM and a fiber, hence Booster1.
//

package optical_network.tests.validation.gnpy.roadm;

import optical_network.common.OpticalGrid;
import optical_network.OpticalFiber;
import optical_network.OpticalAmplifier;
import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.switching.ROADM;
import optical_network.xponder.OpticalTransponder;
import optical_network.gnpy.GnpyModule;

import inet.node.ethernet.EthernetHost;
import inet.node.ethernet.Eth100M;


network TestGnpyRoadmExample
{
    parameters:
        @display("bgb=1100,400");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        grid: OpticalGrid {
            @display("p=0,0");
        }

        gnpyModule: GnpyModule {
            @display("p=0,50");
        }

        genA: EthernetHost {
            @display("p=50,150");
        }
        sinkB: EthernetHost {
            @display("p=1050,150");
        }

        transponderA: OpticalTransponder {
            @display("p=150,150");
        }
        transponderB: OpticalTransponder {
            @display("p=950,150");
        }

        roadmA: ROADM {
            @display("p=250,150");
            numDegrees = 1;
            numAddsDrops = 1;
        }
        roadmB: ROADM {
            @display("p=850,150");
            numDegrees = 1;
            numAddsDrops = 1;
        }

        boosterFwd: OpticalAmplifier {
            @display("p=400,100");
            typeVariety = "std_medium_gain";
            gainTarget = 20dB;
            tiltTarget = 0dB;
        }
        edfaFwd: OpticalAmplifier {
            @display("p=700,100");
            typeVariety = "std_low_gain";
            gainTarget = 17dB;
            tiltTarget = 0dB;
        }

        // Reverse direction (topology completeness only)
        boosterRev: OpticalAmplifier {
            @display("p=700,220");
            typeVariety = "std_medium_gain";
            gainTarget = 20dB;
            tiltTarget = 0dB;
        }
        edfaRev: OpticalAmplifier {
            @display("p=400,220");
            typeVariety = "std_low_gain";
            gainTarget = 17dB;
            tiltTarget = 0dB;
        }

        controller: <default("RmsaController")> like IController {
            @display("p=550,320");
            numDevices = 8;
        }

        trafficGenerator: TrafficGenerator {
            @display("p=700,320");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control[0] <--> transponderA.control;
        controller.control[1] <--> transponderB.control;
        controller.control[2] <--> roadmA.control;
        controller.control[3] <--> roadmB.control;
        controller.control[4] <--> boosterFwd.control;
        controller.control[5] <--> edfaFwd.control;
        controller.control[6] <--> boosterRev.control;
        controller.control[7] <--> edfaRev.control;

        genA.ethg <--> Eth100M <--> transponderA.ethg[0];
        transponderB.ethg[0] <--> Eth100M <--> sinkB.ethg;

        transponderA.lineOut[0] --> roadmA.add[0];
        roadmA.drop[0] --> transponderA.lineIn[0];
        transponderB.lineOut[0] --> roadmB.add[0];
        roadmB.drop[0] --> transponderB.lineIn[0];

        // Forward: the 0.001 km fibers only carry the data plane; GNPy skips them
        roadmA.out[0] --> OpticalFiber { length = 0.001km; } --> boosterFwd.in++;
        boosterFwd.out++ --> OpticalFiber { length = 80km; } --> edfaFwd.in++;
        edfaFwd.out++ --> OpticalFiber { length = 0.001km; } --> roadmB.in[0];

        // Reverse (unused by demands)
        roadmB.out[0] --> OpticalFiber { length = 0.001km; } --> boosterRev.in++;
        boosterRev.out++ --> OpticalFiber { length = 80km; } --> edfaRev.in++;
        edfaRev.out++ --> OpticalFiber { length = 0.001km; } --> roadmA.in[0];
}
