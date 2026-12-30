//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.transmission;

//
// Optical transceiver with an Ethernet interface on the electrical side. Receives
// Ethernet frames and transmits them over an optical link. Includes a queue for the
// incoming packets waiting to be transmitted.
//
module OpticalTransceiver
{
    parameters:
        @display("i=block/rxtx");
    gates:
        inout electrical;
        input opticalIn;
        output opticalOut;
    submodules:
        tx: OpticalStreamingTransmitter {
            @display("p=100,400");
        }

        rx: OpticalDestreamingReceiver {
            @display("p=300,400");
        }
    connections:
        electrical$i --> tx.in;
        electrical$o <-- rx.out;

        rx.in <-- opticalIn;
        tx.out --> opticalOut;
}
