//
// OMNeT Optical Network Simulator
//

package optical_network.xponder.transmission;

import inet.protocolelement.transceiver.base.StreamingReceiverBase;

simple OpticalDestreamingReceiver extends StreamingReceiverBase
{
    parameters:
        @class(OpticalDestreamingReceiver);
        string gnpyModule = default("");  // Path to GnpyModule (set via **.gnpyModule = absPath("gnpyModule"))

        string modulationFormat = default("BPSK") @mutable;         // Modulation format configured
        // Receive power window. The transponder sets both from its operational mode.
        double rxSensitivity = default(-30dBm) @unit(dBm) @mutable; // Receiver sensitivity
        double maxInputPower = default(100dBm) @unit(dBm) @mutable; // Overload: signals above this power are not decoded
        double rxCentralFrequency @unit(THz) = default(193.1 THz) @mutable;  // Central frequency of the received signal.
        double frequencyTolerance @unit(GHz) = default(0GHz);       // Allowed laser/LO offset at each edge of the receiver window

        // Must match the transmitter: a signal with another modulation order or baud rate is rejected
        double baudrate @unit(bps) = default(32 Gbps) @mutable;   // Baud rate of the received signal.
        double rollOff = default(0) @mutable;                      // Rolloff factor for the received signal.

        // QoT (when GNPy stamps the lightpath's operational-mode QoT on the signal): a frame whose
        // OSNR is below the mode's required OSNR is uncorrectable (a hard threshold, no waterfall). It is delivered with bitError set
        // and discarded by upper layers. CD or PMD beyond the mode's spec reject the frame.
        // Pre-FEC BER (PM): the modulation's AWGN curve shifted so that the required OSNR gives
        // preFecBerLimit (the FEC's limit). The transponder sets the limit and the TCA thresholds.
        double preFecBerLimit = default(0) @mutable;   // 0: no pre-FEC BER PM
        double preFecBerTcaHigh = default(0) @mutable; // TCA raised above it; 0: no TCA
        double preFecBerTcaLow = default(0) @mutable;  // TCA cleared below it

        // portLossOfLight alarm of the line port. Off on sliceable transponders: their port carries several
        // lightpaths with one laser, so the channel a receiver watches goes dark without a fault.
        bool lossOfLightAlarm = default(true);

        @signal[opticalAlarm];       // OpticalAlarmEvent: portLossOfLight on the line port
        @signal[opticalStateChange]; // OpticalStateEvent: operational state of the OTSi interface
        @signal[opticalTca];         // OpticalTcaEvent: pre-FEC BER crossed a TCA threshold
        @signal[preFecBer](type="double");
        @signal[receivedPower](type="double");
        @signal[receivedGsnr](type="double");
        @signal[receivedOsnr](type="double");
        @signal[osnrMargin](type="double");
        @signal[rxRejected](type="long");
        @signal[fecFailure](type="long");
        @signal[deliveredBitrate](type="double");
        @statistic[receivedPower](title="Received Optical Power"; source=receivedPower; record=histogram,mean,max,min);
        @statistic[receivedGsnr](title="Received GSNR"; source=receivedGsnr; record=histogram,mean,max,min);
        @statistic[receivedOsnr](title="Received OSNR [dB, 0.1 nm]"; source=receivedOsnr; record=histogram,mean,min);
        @statistic[preFecBer](title="Pre-FEC BER"; source=preFecBer; record=mean,max,vector);
        @statistic[osnrMargin](title="OSNR margin over the operational mode's required OSNR [dB]"; source=osnrMargin; record=histogram,mean,min,vector);
        // Reason codes: 1 power low, 2 overload, 4 frequency, 5 modulation, 6 CD, 7 PMD, 8 busy, 9 loss of signal
        @statistic[rxRejected](title="Frames rejected (reason code)"; source=rxRejected; record=count,histogram,vector);
        @statistic[fecFailure](title="Frames uncorrectable by FEC (OSNR below required)"; source=fecFailure; record=count);
        @statistic[deliveredBitrate](title="Delivered bitrate [bps]"; source=deliveredBitrate; record=histogram,mean,timeavg);
}
