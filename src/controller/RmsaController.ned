//
// OMNeT Optical Network Simulator
//

package optical_network.controller;

//
// Routes new demands: routing, modulation and spectrum assignment (RSA) and QoT
// admission (GNPy or the ML surrogate). The service database, the configuration of
// the devices and the <qot-lightpath> evaluations are BaseController's.
//
simple RmsaController extends BaseController like IController
{
    parameters:
        @class(RmsaController);

        // Real time of the QoT check of each candidate lightpath, by GNPy or the ML surrogate,
        // without the logging of the QoT module. In us.
        @signal[qotDecisionTime](type=double);
        @statistic[qotDecisionTime](title="Decision latency of the QoT check (us)"; source=qotDecisionTime; record=count,mean,max,vector);
}
