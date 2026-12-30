//
// OMNeT Optical Network Simulator
//

package optical_network.xponder;

import inet.queueing.queue.PacketQueue;
import inet.queueing.server.PacketServer;
import optical_network.xponder.transmission.OpticalTransceiver;
import optical_network.xponder.otn.ODU;
import optical_network.xponder.otn.OTU;
import optical_network.xponder.otn.OTUTransceiverMapper;
import optical_network.xponder.otn.ClientToOTNMapper;
import optical_network.common.controlplane.BaseControlPlane;
import optical_network.xponder.controlplane.ITransceiverControlPlane;

import inet.queueing.classifier.ContentBasedClassifier;
import inet.node.ethernet.EthernetSwitch;
import inet.queueing.common.PacketMultiplexer;
import inet.linklayer.ethernet.basic.EthernetInterface;
import inet.node.ethernet.EthernetLink;

module OpticalTransponder
{
    parameters:
        @networkNode();
        @opticalRole(transponder);
        @display("i=device/device");
        int numClientPorts = default(2);
        // Operational modes this transponder supports (names, separated by spaces; "OpenROADM" stands
        // for all OpenROADM modes): the RSA only chooses among the modes both ends support.
        // Empty: the OpenROADM modes.
        string supportedModes = default("");
        string grid = default("");
        bool isFlexiGrid = default(true);
        bool sliceable = default(false);

        int numLinePorts = default(1);
        // Low-order ODU terminations per line port. With no otnConfig, they share the OTU equally.
        int numODUPerOTU = default(1);

        // Link between the client switch and the ODU classifier, shared by all client ports. Model plumbing
        // with no counterpart in a real transponder: it must stay above the clients' total rate, or they
        // contend here instead of in their ODUs. Any INET Ethernet rate (800 Gbps is the highest).
        double switchDatarate @unit(bps) = default(800Gbps);

        // OTU and ODU interfaces (OpenROADM names): <OTU id> with rate, otucn-n-rate and trail trace;
        // <ODU id> with rate (ODU0..ODU4, ODU2e, ODUflex-gfp/-cbr/-imp and its parameter),
        // client-mapping, trib-port-number, trib-slots or opucn-trib-slots, and client-port.
        xml otnConfig = default(xml("<otnConfig></otnConfig>"));

        controlplane.controlPlaneController = default(isFlexiGrid ? "TransceiverControlPlaneFlexi" : "TransceiverControlPlaneFix");
        transceiver[*].rx.lossOfLightAlarm = default(!sliceable);
        lineEth.mac.promiscuous = default(true);
        lineEth.interfaceTableModule = default("");
    gates:
        inout ethg[numClientPorts] @labels(EtherFrame-conn) @loose;
        input lineIn[numLinePorts] @loose ;
        output lineOut[numLinePorts] @loose;
        inout control @loose;
    submodules:
        lineEth: EthernetInterface {
            @display("p=50,150");
        }

        clientToOTNMapper: ClientToOTNMapper {
            @display("p=150,150");
            numODUPorts = parent.numODUPerOTU * parent.numLinePorts;
        }

        odu[numODUPerOTU * numLinePorts]: ODU {
            @display("p=300,150,c,100");
        }

        otu[numLinePorts]: OTU {
            @display("p=400,150,c,100");
            numClientPorts = parent.numODUPerOTU;
        }

        otuTrxMapper: OTUTransceiverMapper {
            @display("p=550,150");
            numOtuPorts = parent.numLinePorts;
            numTransceiverPorts = parent.numLinePorts;
        }

        transceiver[numLinePorts]: OpticalTransceiver {
            @display("p=700,150,c,100");
        }

        switch: EthernetSwitch {
            @display("p=50,50");
            numEthInterfaces = parent.numClientPorts + 1;
        }

        controlplane: BaseControlPlane {
            @display("p=350,50");
        }
    connections:
        for i=0..(numClientPorts-1) {
            ethg[i] <--> switch.ethg[i];
        }

        switch.ethg[numClientPorts] <--> EthernetLink { datarate = parent.switchDatarate; } <--> lineEth.phys;
        lineEth.upperLayerOut --> clientToOTNMapper.in;
        lineEth.upperLayerIn <-- clientToOTNMapper.out;

        for j=0..(numLinePorts-1), for i=0..(numODUPerOTU-1) {
            clientToOTNMapper.oduPort[i + j*numODUPerOTU] <--> odu[i + j*numODUPerOTU].clientPort;
            odu[i + j*numODUPerOTU].otuPort <--> otu[j].oduPort[i];
        }

        for i=0..(numLinePorts-1) {
            otu[i].out --> otuTrxMapper.otuIn[i];
            otu[i].serverIn <-- otuTrxMapper.otuOut[i];

            otuTrxMapper.trxOut[i] --> transceiver[i].electrical$i;
            otuTrxMapper.trxIn[i] <-- transceiver[i].electrical$o;

        	transceiver[i].opticalOut --> lineOut[i];
        	transceiver[i].opticalIn <-- lineIn[i];
        }

        control <--> controlplane.control;
}
