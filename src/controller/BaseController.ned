//
// OMNeT Optical Network Simulator
//

package optical_network.controller;

//
// What every controller does: topology discovery, the link/node state from the
// devices' alarms, and the service database: <demand> and <offDemand> requests, the
// lightpath of each demand and its configuration on the devices. Also evaluates
// explicit <qot-lightpath> elements (GNPy). Not usable on its own: a subclass
// chooses the lightpath of a new demand.
//
simple BaseController
{
    parameters:
        @display("i=block/control");
        int numDevices = default(1);

        // Alarms/notifications received from the devices and the resulting
        // topology changes (one row per notification). Empty = disabled.
        string topologyEventsCsv = default("results/topology_events.csv");

        // QoT model of the data plane. GNPy integration: when true, the lightpaths are
        // registered in the GnpyModule submodule (must be present in the network), which
        // computes what they experience; QoT admission (gnpyAffectsRouting) is a subclass's.
        bool gnpyEnabled = default(false);
        // ML Surrogate: when true, delegates QoT evaluation to MLBridge
        bool mlSurrogateEnabled = default(false);
        string mlScriptDir = default("");
        string mlModuleName = default("ml_surrogate");
        string mlModelPath = default("");
        string mlVenvSitePkgs = default("");
        double mlSurrogateThreshold = default(0.85);
        bool mlRecordTiming = default(false);
        // Shadow mode: evaluates both GNPy and ML models simultaneously
        bool mlShadowEnabled = default(false);
        string mlShadowCsvPath = default("results/shadow_evaluation.csv");

        // A demand with a latency bound (<demand ... maxDelayUs="250"/>) only takes a
        // path whose propagation delay fits it.
        double fiberDelayPerKm @unit(s) = default(5us);   // propagation delay used for latency bounds
        // Operational modes beyond the OpenROADM ones, for transponders that are not OpenROADM
        // compliant: a JSON array of modes (rsa/OperationalModeCatalog.h). Empty: OpenROADM modes only.
        string modeCatalog = default("");

        @signal[linkStateChanged](type=long);   // 1 = link back in service, 0 = out of service
        @signal[affectedDemands](type=long);    // demands crossing a link/node whose state changed
        @statistic[linkStateChanged](title="Link state changes (1 up, 0 down)"; source=linkStateChanged; record=count,vector);
        @statistic[affectedDemands](title="Demands affected by a topology change"; source=affectedDemands; record=sum,vector);
    gates:
        inout control[numDevices];
        input trafficIn;
}
