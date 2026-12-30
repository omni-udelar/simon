//
// OMNeT Optical Network Simulator — the Brittany mesh
//
// 5-node mesh network based on GNPy's meshTopologyExampleV2.json
// (Brittany region, France: Lannion, Lorient, Vannes, Rennes, Brest)
//
// Uses ROADM modules with add/drop ports for transponder connections.
// EDFAs are placed inline between fiber spans as explicit NED modules.
// BuildTopology walks through them transparently, recording them as
// IntermediateElements on the logical link between switching nodes.
//
// Topology:
//
//          Brest ---75km--- Lannion ---125km--- Rennes
//           |                /                     |
//         145km          130km                   105km
//           |          /                           |
//         Lorient ---10km--- Vannes ---------------+
//
// 6 bidirectional inter-ROADM links with inline EDFAs,
// 5 transponders, 2 Ethernet hosts.
//
// Each site has one transponder with linePorts line ports, each on its own ROADM add/drop
// pair: one laser per demand. The demand files name the port at each end ("trxBrest.3"),
// as an operator does when it provisions a service: the RSA does not look for a free port.
//

package optical_network.simulations.brittany;

import optical_network.common.OpticalGrid;
import optical_network.OpticalFiber;
import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.switching.ROADM;
import optical_network.xponder.OpticalTransponder;
import optical_network.OpticalAmplifier;
import optical_network.gnpy.GnpyModule;

import inet.node.ethernet.EthernetHost;
import inet.node.ethernet.Eth100M;


network Brittany
{
    parameters:
        int linePorts = default(1);  // per transponder: the highest port the demand file names, plus 1
        @display("bgb=1200,700");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        grid: OpticalGrid {
            @display("p=0,0");
        }

        gnpyModule: GnpyModule {
            @display("p=0,50");
        }

        // ===================== 5 ROADM Nodes =====================
        // numDegrees = inter-node links only (transponders use add/drop)

        lannion: ROADM {
            @display("p=500,100;i=abstract/opticalswitch_l");
            numDegrees = 3;      // degree 0->Lorient, 1->Rennes, 2->Brest
            numAddsDrops = parent.linePorts;
        }

        lorient: ROADM {
            @display("p=300,400;i=abstract/opticalswitch_l");
            numDegrees = 3;      // degree 0->Lannion, 1->Vannes, 2->Brest
            numAddsDrops = parent.linePorts;
        }

        vannes: ROADM {
            @display("p=700,400;i=abstract/opticalswitch_l");
            numDegrees = 2;      // degree 0->Lorient, 1->Rennes
            numAddsDrops = parent.linePorts;
        }

        rennes: ROADM {
            @display("p=900,100;i=abstract/opticalswitch_l");
            numDegrees = 2;      // degree 0->Lannion, 1->Vannes
            numAddsDrops = parent.linePorts;
        }

        brest: ROADM {
            @display("p=100,100;i=abstract/opticalswitch_l");
            numDegrees = 2;      // degree 0->Lannion, 1->Lorient
            numAddsDrops = parent.linePorts;
        }

        // ===================== 5 Transponders =====================

        trxLannion: OpticalTransponder {
            @display("p=500,200");
            numLinePorts = parent.linePorts;
        }

        trxLorient: OpticalTransponder {
            @display("p=300,500");
            numLinePorts = parent.linePorts;
        }

        trxVannes: OpticalTransponder {
            @display("p=700,500");
            numLinePorts = parent.linePorts;
        }

        trxRennes: OpticalTransponder {
            @display("p=900,200");
            numLinePorts = parent.linePorts;
        }

        trxBrest: OpticalTransponder {
            @display("p=100,200");
            numLinePorts = parent.linePorts;
        }

        // ===================== Inline EDFAs =====================
        // Each unidirectional fiber path gets its own EDFA(s).
        // Naming: edfa<Src><Dst><SpanNumber>

        // Link 1: Lannion <-> Lorient (130km = 60km + 70km)
        edfaLannionLorient1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 12dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaLorientLannion1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 12dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // Link 2: Lannion <-> Rennes (125km = 60km + 65km)
        edfaLannionRennes1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 12dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaRennesLannion1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 12dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // Link 3: Lannion <-> Brest (75km = 35km + 40km)
        edfaLannionBrest1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 7dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaBrestLannion1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 7dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // Link 4: Brest <-> Lorient (145km = 70km + 75km)
        edfaBrestLorient1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 14dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaLorientBrest1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 14dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // Link 5: Lorient <-> Vannes (10km single span, EDFA at end)
        edfaLorientVannes1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 4dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaVannesLorient1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 4dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // Link 6: Vannes <-> Rennes (105km = 50km + 55km)
        edfaVannesRennes1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 10dB; tiltTarget = 0dB; noiseFigure = 6dB; }
        edfaRennesVannes1: OpticalAmplifier { typeVariety = default("openroadm_ila_standard"); gainTarget = 10dB; tiltTarget = 0dB; noiseFigure = 6dB; }

        // ===================== Ethernet Hosts =====================

        hostA: EthernetHost {
            @display("p=500,300");
        }

        hostB: EthernetHost {
            @display("p=900,300");
        }

        // ===================== Controller =====================

        controller: <default("RmsaController")> like IController {
            @display("p=600,600");
            numDevices = default(10);  // 5 ROADMs + 5 transponders
        }

        trafficGenerator: TrafficGenerator {
            @display("p=700,600");
        }


    connections allowunconnected:

        // ===================== Control Plane =====================
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control[0] <--> lannion.control;
        controller.control[1] <--> lorient.control;
        controller.control[2] <--> vannes.control;
        controller.control[3] <--> rennes.control;
        controller.control[4] <--> brest.control;
        controller.control[5] <--> trxLannion.control;
        controller.control[6] <--> trxLorient.control;
        controller.control[7] <--> trxVannes.control;
        controller.control[8] <--> trxRennes.control;
        controller.control[9] <--> trxBrest.control;

        // ===================== Ethernet =====================
        hostA.ethg <--> Eth100M <--> trxLannion.ethg[0];
        hostB.ethg <--> Eth100M <--> trxRennes.ethg[0];

        // ===================== Transponder <-> ROADM (add/drop ports) =====================
        for i=0..linePorts-1 {
            trxLannion.lineOut[i] --> lannion.add[i];
            lannion.drop[i] --> trxLannion.lineIn[i];
        }

        for i=0..linePorts-1 {
            trxLorient.lineOut[i] --> lorient.add[i];
            lorient.drop[i] --> trxLorient.lineIn[i];
        }

        for i=0..linePorts-1 {
            trxVannes.lineOut[i] --> vannes.add[i];
            vannes.drop[i] --> trxVannes.lineIn[i];
        }

        for i=0..linePorts-1 {
            trxRennes.lineOut[i] --> rennes.add[i];
            rennes.drop[i] --> trxRennes.lineIn[i];
        }

        for i=0..linePorts-1 {
            trxBrest.lineOut[i] --> brest.add[i];
            brest.drop[i] --> trxBrest.lineIn[i];
        }

        // ===================== Inter-ROADM Fiber Links with Inline EDFAs =====================
        // Each link: ROADM.out -> Fiber(span1) -> EDFA -> Fiber(span2) -> ROADM.in
        // Each direction has its own EDFA (unidirectional amplification).

        // Link 1: Lannion <-> Lorient (130km = 60km + 70km)
        lannion.out[0] --> OpticalFiber { length = 60km; } --> edfaLannionLorient1.in++;
        edfaLannionLorient1.out++ --> OpticalFiber { length = 70km; } --> lorient.in[0];

        lorient.out[0] --> OpticalFiber { length = 70km; } --> edfaLorientLannion1.in++;
        edfaLorientLannion1.out++ --> OpticalFiber { length = 60km; } --> lannion.in[0];

        // Link 2: Lannion <-> Rennes (125km = 60km + 65km)
        lannion.out[1] --> OpticalFiber { length = 60km; } --> edfaLannionRennes1.in++;
        edfaLannionRennes1.out++ --> OpticalFiber { length = 65km; } --> rennes.in[0];

        rennes.out[0] --> OpticalFiber { length = 65km; } --> edfaRennesLannion1.in++;
        edfaRennesLannion1.out++ --> OpticalFiber { length = 60km; } --> lannion.in[1];

        // Link 3: Lannion <-> Brest (75km = 35km + 40km)
        lannion.out[2] --> OpticalFiber { length = 35km; } --> edfaLannionBrest1.in++;
        edfaLannionBrest1.out++ --> OpticalFiber { length = 40km; } --> brest.in[0];

        brest.out[0] --> OpticalFiber { length = 40km; } --> edfaBrestLannion1.in++;
        edfaBrestLannion1.out++ --> OpticalFiber { length = 35km; } --> lannion.in[2];

        // Link 4: Brest <-> Lorient (145km = 70km + 75km)
        brest.out[1] --> OpticalFiber { length = 70km; } --> edfaBrestLorient1.in++;
        edfaBrestLorient1.out++ --> OpticalFiber { length = 75km; } --> lorient.in[2];

        lorient.out[2] --> OpticalFiber { length = 75km; } --> edfaLorientBrest1.in++;
        edfaLorientBrest1.out++ --> OpticalFiber { length = 70km; } --> brest.in[1];

        // Link 5: Lorient <-> Vannes (10km = single span + EDFA)
        lorient.out[1] --> OpticalFiber { length = 10km; } --> edfaLorientVannes1.in++;
        edfaLorientVannes1.out++ --> OpticalFiber { length = 0km; } --> vannes.in[0];

        vannes.out[0] --> OpticalFiber { length = 10km; } --> edfaVannesLorient1.in++;
        edfaVannesLorient1.out++ --> OpticalFiber { length = 0km; } --> lorient.in[1];

        // Link 6: Vannes <-> Rennes (105km = 50km + 55km)
        vannes.out[1] --> OpticalFiber { length = 50km; } --> edfaVannesRennes1.in++;
        edfaVannesRennes1.out++ --> OpticalFiber { length = 55km; } --> rennes.in[1];

        rennes.out[1] --> OpticalFiber { length = 55km; } --> edfaRennesVannes1.in++;
        edfaRennesVannes1.out++ --> OpticalFiber { length = 50km; } --> vannes.in[1];
}
