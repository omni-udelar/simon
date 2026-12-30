//
// OMNeT Optical Network Simulator
//

package optical_network.controller;

//
// A network controller: networks declare `controller: <default("RmsaController")> like IController`
// and the ini selects another one with **.controller.typename.
//
moduleinterface IController
{
    parameters:
        int numDevices;
    gates:
        inout control[numDevices];
        input trafficIn;
}
