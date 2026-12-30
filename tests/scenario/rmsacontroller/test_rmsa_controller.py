"""ROADM -> pass-through OXC -> ROADM, numFlows client flows end to end."""

from __future__ import annotations

import pytest



@pytest.fixture(scope="module")
def three_flows(sim):
    return sim("General")


@pytest.fixture(scope="module")
def five_flows(sim):
    return sim("DegreeChannelLimit")


def test_every_flow_is_set_up(three_flows):
    assert three_flows.accepted() == {1: True, 2: True, 3: True}
    assert three_flows.controller["blockingProbability"] == 0


@pytest.mark.parametrize("flow", range(3))
def test_every_client_gets_through(three_flows, flow):
    sent, replies = three_flows.pings(f"gen[{flow}].app[0]")
    assert sent == replies > 0


def test_fifth_flow_finds_no_free_channel(five_flows):
    """Degrees have 4 channels (numChannelsPerDegree): the RMSA turns the fifth flow away."""
    assert five_flows.accepted() == {1: True, 2: True, 3: True, 4: True, 5: False}
    c = five_flows.controller
    assert c["successfulDemands"] == 4
    assert c["rejectedDemands_RMSA"] == 1


def test_rejected_flow_is_visible_to_its_client(five_flows):
    for flow in range(4):
        sent, replies = five_flows.pings(f"gen[{flow}].app[0]")
        assert sent == replies > 0, f"flow {flow} has a lightpath"
    sent, replies = five_flows.pings("gen[4].app[0]")
    assert sent > 0 and replies == 0, "flow 4 has no lightpath: none of its pings is answered"
