//
// OMNeT Optical Network Simulator
//

package optical_network.controller;

//
// An RmsaController that reacts to the state of the network: restores the
// demands hit by a fault and keeps each demand's OpenROADM service state.
//
simple AdaptiveController extends RmsaController like IController
{
    parameters:
        @class(AdaptiveController);

        // Restoration: when a link goes out of service, the demands crossing it are
        // torn down and routed again (Yen K-shortest, links out of service skipped)
        // after restorationDelay (fault detection + path computation + signalling),
        // within their latency bound; when no path fits, the demand stays down
        // (restorationFailed) and is retried whenever a link comes back into service.
        // With GNPy, the QoT model follows the new lightpath (it is registered and the
        // network re-evaluated), but the route is not chosen by QoT.
        bool restorationEnabled = default(false);
        double restorationDelay @unit(s) = default(50ms);

        // Service operational state (OpenROADM: inService, degraded, outOfService):
        //  - outOfService: no lightpath, a fault on its links or nodes (cause "link"), or a receiver
        //    reporting its OTSi interface out of service (cause "qot"). A QoT failure leaves the
        //    lightpath in place, with no restoration: the receiver reports when it recovers.
        //  - degraded: a receiver on its lightpath raised its pre-FEC BER TCA. The controller provisions
        //    the TCA from the minimum OSNR margin of the lightpath's operational mode: raised at the BER
        //    of that margin, cleared at the BER 1 dB above it. A cut keeps it.
        //  - inService otherwise.
        // The controller reads no QoT model: only the nodes' notifications.
        // minimumOsnrMargins (OpenROADM controller-behaviour-settings): "<operational mode>=<dB>",
        // separated by spaces. A mode not listed has no TCA and is never degraded.
        string minimumOsnrMargins = default("");

        // exceeded-attenuation-crossing-warning (OpenROADM): raised on a span whose measured loss comes
        // within this of its engineered-spanloss (engineered - current < threshold); cleared otherwise.
        // The span losses come from the nodes' OSC power PMs.
        double thresholdObservedVsDesignAttenuation @unit(dB) = default(1dB);
        @signal[attenuationWarning];            // AttenuationWarningEvent: raised or cleared on a span
        @signal[serviceStateChange](type=long); // demand id: its service state changed
        @statistic[serviceStateChange](title="Service state changes"; source=serviceStateChange; record=count,vector);

        @signal[demandRestored](type=long);     // demand id, routed again after a fault
        @signal[restorationFailed](type=long);  // demand id, no path within its bound: it is down
        @statistic[demandRestored](title="Demands restored"; source=demandRestored; record=count,vector);
        @statistic[restorationFailed](title="Failed restorations"; source=restorationFailed; record=count,vector);
}
