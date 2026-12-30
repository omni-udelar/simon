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
}
