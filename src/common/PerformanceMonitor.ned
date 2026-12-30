//
// OMNeT Optical Network Simulator
//

package optical_network.common;

//
// Samples what a simulation costs to run, next to the load that causes it: wall-clock and
// CPU time, events, and process memory, against the simulated time, the active lightpaths
// and the frames on the line. One CSV row every sampleInterval, and one at the end.
//
// Optional: a network that wants it adds one, as its first submodule, so that its clock
// starts before the other modules initialize (the GNPy load is then counted).
//
//   sim_time_s           simulated time
//   wall_s, cpu_s        real time and CPU time of the process since the monitor initialized
//   events               events processed so far
//   rss_mb, peak_rss_mb  resident memory of the process, now and at most so far (Linux; nan elsewhere)
//   active_lightpaths    demands that hold a lightpath (bidirectional: one demand counts once)
//   tx_frames, tx_bits   sent by the line transmitters so far, OTN overhead included
//   rx_frames            delivered error-free by the line receivers so far
//
// A second CSV has one row per QoT check of a candidate lightpath (qotDecisionTime of the
// controller), with the load and memory it was taken under:
//
//   sim_time_s, active_lightpaths, rss_mb   as above, when the check ended
//   decision_us                             real time of the check, without the QoT module's logging
//
simple PerformanceMonitor
{
    parameters:
        @display("i=block/timer");
        string controllerModule = default("^.controller");  // a BaseController: its service database is read
        double sampleInterval @unit(s) = default(100ms);     // simulated time between rows
        string csvFile = default("results/performance.csv");
        string qotDecisionsCsvFile = default("results/qot_decisions.csv");
}
