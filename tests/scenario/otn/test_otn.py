"""The transponder's OTN layer (G.709) shapes what clients get through one 100G lightpath."""

from __future__ import annotations

import pytest

ODU0_PAYLOAD_BPS = 1.238954e9  # OPU0 payload rate (src/xponder/otn/OtnTypes.cc)
GFP_F_HEADER_B = 8  # GFP core + payload header per client frame


def _udp(run, i=0):
    sent = int(run.scalar(f"hostA[{i}].app[0]", "packetSent:count"))
    received = int(run.scalar(f"hostB[{i}].app[0]", "packetReceived:count"))
    dropped = int(run.scalar(f"transponder[0].odu[{i}].queue", "droppedPacketsQueueOverflow:count"))
    return sent, received, dropped


def test_overloaded_odu_drops_the_excess_and_delivers_its_capacity(sim):
    """1.43 Gbit/s of 1250 B datagrams into one ODU0 for 0.14 s."""
    run = sim("ClientOverBitrate")
    sent, received, dropped = _udp(run)
    assert dropped > 0
    assert sent == received + dropped, "every datagram is delivered or dropped at the ODU queue"
    # 1250 B UDP payload + 28 B UDP/IP + 18 B Ethernet = 1296 B per frame, plus the GFP-F header
    delivered_bps = received * (1296 + GFP_F_HEADER_B) * 8 / 0.14
    assert delivered_bps == pytest.approx(ODU0_PAYLOAD_BPS, rel=0.02)


def test_two_odus_share_one_otu_without_loss(sim):
    run = sim("ODUMultiplexing")
    assert run.accepted() == {1: True}
    for i in range(2):
        sent, received, dropped = _udp(run, i)
        assert sent == received > 0 and dropped == 0, f"client {i}"


@pytest.mark.parametrize("run_number, n, drops", [(0, "4", True), (1, "5", False)])
def test_oduflex_is_sized_by_its_tributary_slots(sim, run_number, n, drops):
    """5.22 Gbit/s offered: ODUflex-gfp of 4 slots carries 4.98 Gbit/s, of 5 slots 6.22 Gbit/s."""
    run = sim("ODUflexSizing", run_number)
    assert run.itervars["n"] == n
    sent, received, dropped = _udp(run)
    assert sent == received + dropped
    assert (dropped > 0) is drops


def test_tributary_slot_mismatch_delivers_nothing(sim):
    """The far end expects the ODU0 in slot 2, the near end sends it in slot 1."""
    run = sim("TributarySlotMismatch")
    sent, received, dropped = _udp(run)
    assert sent > 0 and dropped == 0
    assert received == 0


def test_an_overload_above_the_lightpath_rate_stays_in_its_odu(sim):
    """125 Gbit/s into one ODU0 of a 100G lightpath for 5 ms, next to a client within its own ODU0."""
    run = sim("ClientOverLightpathRate")
    sent, received, dropped = _udp(run, 0)
    assert sent == received > 0 and dropped == 0, "the other client loses nothing"

    sent, received, dropped = _udp(run, 1)
    assert sent * 1250 * 8 / 0.005 > 100e9, "offered above the lightpath's rate"
    assert sent == received + dropped, "the excess is dropped at the ODU, not before it"
    # the ODU0's capacity over the burst, and the queue (50 frames) it still holds at the end
    assert received == pytest.approx(ODU0_PAYLOAD_BPS * 0.005 / ((1296 + GFP_F_HEADER_B) * 8) + 50, abs=3)
