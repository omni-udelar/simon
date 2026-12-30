//
// OMNeT Optical Network Simulator — GNPy transmission_main_example replica
//
// Mirrors GNPy's canonical `transmission_main_example` on the edfa_example_network:
//
//   Site_A (Transceiver) --> Span1 (80km SSMF) --> Edfa1 (std_low_gain) --> Site_B (Transceiver)
//
// Mapping to this network:
//   transponderA  = Site_A          fiber(80km) = Span1
//   edfaFwd       = Edfa1           transponderB = Site_B
//
// Power mode is enabled in omnetpp.ini; the C-band grid is filled with ~76
// demands (config.xml) to reproduce a realistic multi-channel NLI load.
// A symmetric reverse path (edfaRev) exists only for topology/control-plane
// completeness — no demands traverse it.
//

package optical_network.tests.validation.gnpy.transmission;

import optical_network.common.OpticalGrid;
import optical_network.OpticalFiber;
import optical_network.OpticalAmplifier;
import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;
import optical_network.gnpy.GnpyModule;

import inet.node.ethernet.EthernetHost;
import inet.node.ethernet.Eth100M;


network TestGnpyTransmissionExample
{
    parameters:
        @display("bgb=1000,400");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        grid: OpticalGrid {
            @display("p=0,0");
        }

        gnpyModule: GnpyModule {
            @display("p=0,50");
        }

        // Traffic endpoints
        genA: EthernetHost {
            @display("p=50,150");
        }
        sinkB: EthernetHost {
            @display("p=950,150");
        }

        // Site_A / Site_B transceivers
        transponderA: OpticalTransponder {
            @display("p=200,150");
        }
        transponderB: OpticalTransponder {
            @display("p=800,150");
        }

        // Edfa1 (std_low_gain) — receiver-side preamp after the 80 km span
        edfaFwd: OpticalAmplifier {
            @display("p=500,100");
            typeVariety = "std_low_gain";
            gainTarget = 15dB;
            tiltTarget = 0dB;
            noiseFigure = 6.62dB;
        }

        // Reverse-direction amplifier (topology completeness only)
        edfaRev: OpticalAmplifier {
            @display("p=500,220");
            typeVariety = "std_low_gain";
            gainTarget = 15dB;
            tiltTarget = 0dB;
            noiseFigure = 6.62dB;
        }

        // Centralized controller with GNPy integration
        controller: <default("RmsaController")> like IController {
            @display("p=500,320");
            numDevices = 4;  // transponderA + transponderB + edfaFwd + edfaRev
        }

        // Feeds the <timeConfig> demand batches from config.xml into the controller
        trafficGenerator: TrafficGenerator {
            @display("p=650,320");
        }

    connections allowunconnected:
        // Control plane
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control[0] <--> transponderA.control;
        controller.control[1] <--> transponderB.control;
        controller.control[2] <--> edfaFwd.control;
        controller.control[3] <--> edfaRev.control;

        // Ethernet links
        genA.ethg <--> Eth100M <--> transponderA.ethg[0];
        transponderB.ethg[0] <--> Eth100M <--> sinkB.ethg;

        // Forward optical path: Site_A -> Span1(80km) -> Edfa1 -> Site_B
        // The post-EDFA fiber is negligible (0.001 km) — it only provides the
        // transmission channel the data plane requires; Edfa1 sits directly at the
        // receiver as in GNPy's edfa_example (Edfa1 -> Site_B).
        transponderA.lineOut[0] --> OpticalFiber { length = 80km; } --> edfaFwd.in++;
        edfaFwd.out++ --> OpticalFiber { length = 0.001km; } --> transponderB.lineIn[0];

        // Reverse optical path (unused by demands): Site_B -> 80km -> edfaRev -> Site_A
        transponderB.lineOut[0] --> OpticalFiber { length = 80km; } --> edfaRev.in++;
        edfaRev.out++ --> OpticalFiber { length = 0.001km; } --> transponderA.lineIn[0];
}
