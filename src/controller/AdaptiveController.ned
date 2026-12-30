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

        // QoT reaction, opt-in ("none" keeps the lightpath in place). "retune": when a receiver reports
        // its OTSi interface out of service (cause qot), the service is moved, break before make, to the
        // free channel of its route farthest from the occupied spectrum. The decision reads the nodes'
        // reports and the controller's spectrum database only, no QoT model.
        string qotReaction = default("none");
        double qotReactionDelay @unit(s) = default(0s);      // report to reaction (detection, decision)
        // Teardown to set-up of the retuned lightpath: laser tuning, WSS reconfiguration and power
        // settling, lumped into one delay during which the service has no lightpath
        double reconfigurationDelay @unit(s) = default(0s);
        // A failure reported within this time of a lightpath's set-up is a turn-up (provisioning)
        // failure: the lightpath never carried the service, and it is not retuned
        double qotTurnUpTime @unit(s) = default(1s);
        @signal[retuneStarted](type=long);      // demand id: torn down to be retuned
        @signal[retuneCompleted](type=long);    // demand id: set up on its new channel
        @statistic[retuneStarted](title="Retunes started"; source=retuneStarted; record=count,vector);
        @statistic[retuneCompleted](title="Retunes completed"; source=retuneCompleted; record=count,vector);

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
