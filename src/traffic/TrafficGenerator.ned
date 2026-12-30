package optical_network.traffic;

simple TrafficGenerator
{
    parameters:
        xml configuration;
        @class(optical_network::traffic::TrafficGenerator);
        @display("i=block/source");
    gates:
        output trafficOut;
}