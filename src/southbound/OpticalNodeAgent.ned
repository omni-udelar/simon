//
// OMNeT Optical Network Simulator
//
// OpticalNodeAgent.ned — Etapa 3
//
// Módulo simple que actúa como front-end del plano de control de cada nodo.
// Se ubica entre la gate 'control' del nodo y la cola interna del cpcontroller.
//
// Gates:
//   controlIn  — recibe mensajes del controlador (OpticalCtrlMsg o ControlPlaneMessage)
//   controlOut — envía mensajes al controlador (ACKs)
//   toQueue    — reenvía ControlPlaneMessage procesado hacia la PacketQueue del cpcontroller
//   fromCpCtrl — recibe ACK del cpcontroller para reenviar al controlador
//

package optical_network.southbound;

simple OpticalNodeAgent
{
    parameters:
        @class(OpticalNodeAgent);
        @display("i=block/routing;bgb=150,50");

    gates:
        input  controlIn;    // desde el controlador (via control$i del nodo padre)
        output controlOut;   // hacia el controlador (ACK)
        output toQueue;      // hacia la PacketQueue interna
        input  fromCpCtrl;   // ACK desde el cpcontroller
}
