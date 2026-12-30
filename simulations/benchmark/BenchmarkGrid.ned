//
// OMNeT Optical Network Simulator: the grid of the performance benchmark
//
// rows x cols ROADMs, numbered row by row. Neighbours in a row or a column are joined by one
// 80 km span per direction, each ending in its preamplifier; the borders do not wrap around,
// so a ROADM has 2 (corner), 3 (border) or 4 degrees. Every node has one transponder with
// portsPerNode line ports, and one client host per port: with no otnConfig, client port i
// rides line port i.
//
// Who talks to whom is fixed, so the size alone defines the scenario, and spread over all
// distances. Ports 0 .. P/2-1 of a node are "west" ends and P/2 .. P-1 "east" ends: port k of
// node i pairs with port P/2 + k of the node 1 + k * (N/2) / (P/2) after it (modulo N,
// integer divisions). That is N * P / 2 lightpaths; with P/2 = N/2 they join every pair of nodes.
// The hosts at the west ends send requests and the ones at the east ends answer.
// benchmark.py writes the demands of the same pairs.
//

package optical_network.simulations.benchmark;

import optical_network.OpticalAmplifier;
import optical_network.OpticalFiber;
import optical_network.common.OpticalGrid;
import optical_network.common.PerformanceMonitor;
import optical_network.controller.IController;
import optical_network.gnpy.GnpyModule;
import optical_network.switching.ROADM;
import optical_network.traffic.TrafficGenerator;
import optical_network.xponder.OpticalTransponder;

import inet.node.ethernet.Eth10G;
import inet.node.ethernet.EthernetHost;

network BenchmarkGrid
{
    parameters:
        int rows = default(2);          // at least 2
        int cols = default(2);          // at least 2
        int portsPerNode = default(4);  // even
        bool hasGnpy = default(true);   // false: no GnpyModule, so no embedded Python and flat-gain EDFAs
        int numNodes = rows * cols;
        @display("bgb=1000,800");
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        performanceMonitor: PerformanceMonitor {   // first: its clock covers the others' initialization
            @display("p=50,40");
        }
        grid: OpticalGrid {
            @display("p=150,40");
        }
        gnpyModule: GnpyModule if hasGnpy {
            @display("p=250,40");
        }
        controller: <default("RmsaController")> like IController {
            @display("p=450,40");
            numDevices = 2 * parent.numNodes + 2 * (parent.rows * (parent.cols - 1) + (parent.rows - 1) * parent.cols);
        }
        trafficGenerator: TrafficGenerator {
            @display("p=600,40");
        }

        roadm[numNodes]: ROADM {
            @display("p=350,250,ri,200,150");
            numDegrees = (index % parent.cols > 0 ? 1 : 0) + (index % parent.cols < parent.cols - 1 ? 1 : 0)
                       + (index >= parent.cols ? 1 : 0) + (index < parent.numNodes - parent.cols ? 1 : 0);
            numAddsDrops = parent.portsPerNode;
            numChannelsPerDegree = default(4 * parent.portsPerNode);   // about twice the load of the busiest span
        }
        transponder[numNodes]: OpticalTransponder {
            @display("p=300,200,ri,250,200");
            numClientPorts = parent.portsPerNode;
            numLinePorts = parent.portsPerNode;
        }
        edfaEast[rows * (cols - 1)]: OpticalAmplifier {    // along the rows, node i -> i + 1
            @display("p=400,300,ri,150,100");
        }
        edfaWest[rows * (cols - 1)]: OpticalAmplifier {    // i + 1 -> i
            @display("p=450,350,ri,100,50");
        }
        edfaSouth[(rows - 1) * cols]: OpticalAmplifier {   // down the columns, node i -> i + cols
            @display("p=500,400,ri,150,100");
        }
        edfaNorth[(rows - 1) * cols]: OpticalAmplifier {   // i + cols -> i
            @display("p=550,450,ri,100,50");
        }
        host[numNodes * portsPerNode]: EthernetHost {
            @display("p=250,150,ri,300,250");
            csmacdSupport = false;
            // node: int(index / P), port: index % P
            cli.destAddress = index % parent.portsPerNode >= parent.portsPerNode / 2 ? "" :
                "host[" + string((int(index / parent.portsPerNode) + 1 + int(index % parent.portsPerNode * int(parent.numNodes / 2) / int(parent.portsPerNode / 2))) % parent.numNodes
                                 * parent.portsPerNode + int(parent.portsPerNode / 2) + index % parent.portsPerNode) + "]";
        }

    connections:
        trafficGenerator.trafficOut --> controller.trafficIn;
        for i=0..numNodes-1 {
            controller.control++ <--> roadm[i].control;
            controller.control++ <--> transponder[i].control;
        }
        // each link takes the next degree of both its ends, in[d] and out[d] alike
        for r=0..rows-1, for c=0..cols-2 {
            roadm[r*cols + c].out++ --> OpticalFiber { length = 80km; } --> edfaEast[r*(cols-1) + c].in++;
            edfaEast[r*(cols-1) + c].out++ --> OpticalFiber { length = 0.001km; } --> roadm[r*cols + c + 1].in++;
            roadm[r*cols + c + 1].out++ --> OpticalFiber { length = 80km; } --> edfaWest[r*(cols-1) + c].in++;
            edfaWest[r*(cols-1) + c].out++ --> OpticalFiber { length = 0.001km; } --> roadm[r*cols + c].in++;
            controller.control++ <--> edfaEast[r*(cols-1) + c].control;
            controller.control++ <--> edfaWest[r*(cols-1) + c].control;
        }
        for i=0..(rows-1)*cols-1 {
            roadm[i].out++ --> OpticalFiber { length = 80km; } --> edfaSouth[i].in++;
            edfaSouth[i].out++ --> OpticalFiber { length = 0.001km; } --> roadm[i + cols].in++;
            roadm[i + cols].out++ --> OpticalFiber { length = 80km; } --> edfaNorth[i].in++;
            edfaNorth[i].out++ --> OpticalFiber { length = 0.001km; } --> roadm[i].in++;
            controller.control++ <--> edfaSouth[i].control;
            controller.control++ <--> edfaNorth[i].control;
        }
        for i=0..numNodes-1, for k=0..portsPerNode-1 {
            host[i*portsPerNode + k].ethg <--> Eth10G <--> transponder[i].ethg[k];
            transponder[i].lineOut[k] --> roadm[i].add[k];
            roadm[i].drop[k] --> transponder[i].lineIn[k];
        }
}
