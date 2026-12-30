//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.transmission;

import inet.protocolelement.transceiver.base.StreamingTransmitterBase;

simple OpticalStreamingTransmitter extends StreamingTransmitterBase
{
    parameters:
        @class(OpticalStreamingTransmitter);
        datarate @mutable;   // the rate the transponder sets (its client rate), or baudrate × modulationOrder if none
        string gnpyModule = default("");  // Path to GnpyModule (set via **.gnpyModule = absPath("gnpyModule"))

        double txPower @unit(dBm) = default(0dBm) @mutable;                 // Transmit power of the transmitted signal.
        double txCentralFrequency @unit(THz) = default(193.1 THz) @mutable;  // Central frequency of the transmitted signal.

        double baudrate @unit(bps) = default(32 Gbps) @mutable;   // Baud rate of the transmitted signal.
        double rollOff = default(0) @mutable;                      // Rolloff factor for the transmitted signal.
        double txOsnr @unit(dB) = default(40dB) @mutable;          // Transmitter back-to-back OSNR.
        string modulationFormat = default("BPSK") @mutable;        // Modulation format configured

        @signal[transmittedPower](type="double");
        @statistic[transmittedPower](title="Transmitted Optical Power"; source=transmittedPower; record=histogram,mean,max,min);
}
