//
// OMNeT Optical Network Simulator
//

package optical_network;

import optical_network.common.controlplane.BaseControlPlane;

simple OpticalAmplifierCore
{
    parameters:
        @class(OpticalAmplifier);
        @networkNode();

        // Amplifier identification
        string typeVariety = default("std_medium_gain");
        double gainTarget @unit(dB) @mutable = default(16dB); // changeable at runtime, like a target-gain edit-config
        double tiltTarget @unit(dB) = default(0dB);
        double noiseFigure @unit(dB) = default(5dB);

        // GNPy integration
        bool gnpyEnabled = default(false);
        string gnpyModule = default("");  // Path to GnpyModule (set via **.gnpyModule = absPath("gnpyModule"))

        // Statistics
        // Optical Supervisory Channel launched on every output span
        double oscFrequency @unit(THz) = default(198.5THz);
        double oscLaunchPower @unit(dBm) = default(0dBm);

        @signal[opticalAlarm]; // OpticalAlarmEvent: OTS alarms of the inputs (OSC receivers)
        @signal[opticalPm];    // OpticalPmEvent: OSC launch and input powers
        @signal[outputPower](type="double");
        @signal[gsnr](type="double");
        @statistic[outputPower](title="Amplifier Output Power"; source=outputPower; record=histogram,mean,max,min);
        @statistic[gsnr](title="GSNR after amplifier"; source=gsnr; record=histogram,mean,max,min);

    gates:
        input in[];
        output out[];
}

module OpticalAmplifier
{
    parameters:
        @opticalRole(amplifier);
        @display("i=abstract/switch"); // generic icon if amplifier doesn't exist
        string typeVariety = default("std_medium_gain");
        double gainTarget @unit(dB) = default(16dB);
        double tiltTarget @unit(dB) = default(0dB);
        double noiseFigure @unit(dB) = default(5dB);
        bool gnpyEnabled = default(false);
        string grid = default(""); // needed by controlplane
        controlplane.controlPlaneController = default("AmplifierControlPlane");
    gates:
        input in[];
        output out[];
        inout control @loose;
    submodules:
        core: OpticalAmplifierCore {
            @display("p=150,100");
            typeVariety = parent.typeVariety;
            gainTarget = parent.gainTarget;
            tiltTarget = parent.tiltTarget;
            noiseFigure = parent.noiseFigure;
            gnpyEnabled = parent.gnpyEnabled;
            gates:
                in[sizeof(parent.in)];
                out[sizeof(parent.out)];
        }
        controlplane: BaseControlPlane {
            @display("p=150,250");
        }
    connections allowunconnected:
        for i=0..sizeof(in)-1 {
            in[i] --> core.in[i];
        }
        for i=0..sizeof(out)-1 {
            core.out[i] --> out[i];
        }
        control <--> controlplane.control;
}
