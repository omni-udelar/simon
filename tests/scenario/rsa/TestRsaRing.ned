//
// OMNeT Optical Network Simulator — RSA test ring
//
// Four ROADMs in a ring. Two transponders on the left side (transponder_i, on roadm_top
// and roadm_left) and two on the right side (transponder_d, on roadm_right and
// roadm_bottom), each with a client host. Fiber lengths are parameters, so a config can
// move a path across a modulation's reach limit (src/rsa/Modulation.cc).
//
//                  roadm_top
//                 /         \
//      roadm_left             roadm_right
//                 \         /
//                 roadm_bottom
//

package optical_network.tests.scenario.rsa;

import optical_network.controller.IController;
import optical_network.traffic.TrafficGenerator;
import optical_network.common.OpticalGrid;
import optical_network.switching.ROADM;
import optical_network.OpticalFiber;
import optical_network.xponder.OpticalTransponder;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.StandardHost;
import inet.node.ethernet.Eth10G;

network TestRsaRing
{
    parameters:
        double topLeftKm @unit(km) = default(1km);
        double topRightKm @unit(km) = default(1km);
        double bottomRightKm @unit(km) = default(1km);
        double bottomLeftKm @unit(km) = default(2km);
        @display("bgb=1000,500");
        **.grid = absPath("grid");

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=50,60");
        }
        grid: OpticalGrid {
            @display("p=150,60");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=500,250");
            numDevices = 8;
        }
        trafficGenerator: TrafficGenerator {
            @display("p=650,60");
        }
        roadm_top: ROADM {
            @display("p=500,125");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        roadm_bottom: ROADM {
            @display("p=500,375");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        roadm_left: ROADM {
            @display("p=250,250");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        roadm_right: ROADM {
            @display("p=750,250");
            numDegrees = 2;
            numAddsDrops = 1;
        }
        transponder_d[2]: OpticalTransponder {
            @display("p=750,125,c,250");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        transponder_i[2]: OpticalTransponder {
            @display("p=250,125,c,250");
            numClientPorts = 1;
            numLinePorts = 1;
        }
        host_d[2]: StandardHost {
            @display("p=950,200,c,100");
        }
        host_i[2]: StandardHost {
            @display("p=50,200,c,100");
        }

    connections allowunconnected:
        trafficGenerator.trafficOut --> controller.trafficIn;
        controller.control++ <--> roadm_top.control;
        controller.control++ <--> roadm_bottom.control;
        controller.control++ <--> roadm_left.control;
        controller.control++ <--> roadm_right.control;
        controller.control++ <--> transponder_d[0].control;
        controller.control++ <--> transponder_d[1].control;
        controller.control++ <--> transponder_i[0].control;
        controller.control++ <--> transponder_i[1].control;

        transponder_i[0].lineOut[0] --> roadm_top.add[0];
        roadm_top.drop[0] --> transponder_i[0].lineIn[0];
        transponder_i[1].lineOut[0] --> roadm_left.add[0];
        roadm_left.drop[0] --> transponder_i[1].lineIn[0];
        transponder_d[0].lineOut[0] --> roadm_right.add[0];
        roadm_right.drop[0] --> transponder_d[0].lineIn[0];
        transponder_d[1].lineOut[0] --> roadm_bottom.add[0];
        roadm_bottom.drop[0] --> transponder_d[1].lineIn[0];

        roadm_top.out[0] --> OpticalFiber { length = parent.topLeftKm; } --> roadm_left.in[0];
        roadm_left.out[0] --> OpticalFiber { length = parent.topLeftKm; } --> roadm_top.in[0];
        roadm_top.out[1] --> OpticalFiber { length = parent.topRightKm; } --> roadm_right.in[0];
        roadm_right.out[0] --> OpticalFiber { length = parent.topRightKm; } --> roadm_top.in[1];
        roadm_bottom.out[0] --> OpticalFiber { length = parent.bottomRightKm; } --> roadm_right.in[1];
        roadm_right.out[1] --> OpticalFiber { length = parent.bottomRightKm; } --> roadm_bottom.in[0];
        roadm_bottom.out[1] --> OpticalFiber { length = parent.bottomLeftKm; } --> roadm_left.in[1];
        roadm_left.out[1] --> OpticalFiber { length = parent.bottomLeftKm; } --> roadm_bottom.in[1];

        host_i[0].ethg++ <--> Eth10G <--> transponder_i[0].ethg[0];
        host_i[1].ethg++ <--> Eth10G <--> transponder_i[1].ethg[0];
        host_d[0].ethg++ <--> Eth10G <--> transponder_d[0].ethg[0];
        host_d[1].ethg++ <--> Eth10G <--> transponder_d[1].ethg[0];
}
