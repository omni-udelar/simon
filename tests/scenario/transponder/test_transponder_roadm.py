"""What clients see of the lightpaths and ODUs that carry them."""

from __future__ import annotations

import pytest



@pytest.fixture(scope="module")
def teardown(sim):
    return sim("Teardown")


def test_each_client_gets_its_own_lightpath(teardown):
    assert teardown.accepted() == {1: True, 2: True}
    assert teardown.controller["successfulDemands"] == 2


def test_teardown_cuts_only_the_client_on_that_lightpath(teardown):
    """Lightpath 1 (hostA) goes at t=6s. Pings every 200 ms from 0.1s."""
    sent_a, replies_a = teardown.pings("hostA.app[0]")
    sent_b, replies_b = teardown.pings("hostB.app[0]")
    assert sent_b == replies_b == sent_a > 0, "hostB's lightpath stays up"
    assert replies_a == 30, "hostA's pings sent at 0.1 .. 5.9 s are answered, none after"


def test_overloaded_client_does_not_disturb_its_odu_neighbour(sim):
    run = sim("ClientIsolation")
    udp_sent = run.scalar("hostA.app[0]", "packetSent:count")
    udp_received = run.scalar("hostC.app[0]", "packetReceived:count")
    dropped_a = run.scalar("transponder[0].odu[0].queue", "droppedPacketsQueueOverflow:count")
    assert dropped_a > 0 and udp_sent == udp_received + dropped_a, "hostA's ODU0 drops its excess"
    sent_b, replies_b = run.pings("hostB.app[0]")
    assert sent_b == replies_b > 0, "hostB's ODU0 shares the OTU and loses nothing"
    assert run.scalar("transponder[0].odu[1].queue", "droppedPacketsQueueOverflow:count") == 0


def test_routers_reach_each_other_across_the_lightpath(sim):
    run = sim("IpRouted")
    assert run.accepted() == {1: True}
    sent, replies = run.pings("hostA.app[0]")
    assert sent == replies > 0
