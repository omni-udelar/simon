"""AdaptiveController: restoration after fiber cuts, and the degradation chain after a span loss.

The network is AdaptiveMesh.ned: four ROADMs, every amplifier reporting to the controller.
"""

from __future__ import annotations

import pytest

pytestmark = pytest.mark.gnpy


def _rows(events, **match):
    mask = True
    for column, value in match.items():
        mask = mask & (events[column] == value)
    return events[mask]


# --- Restoration ---------------------------------------------------------------------
# 0.5s cut A -> B (demand 1), 0.7s cut C -> D (demand 2), 1.2s repair C -> D,
# 1.5s repair A -> B.


@pytest.fixture(scope="module")
def restoration(sim):
    return sim("Restoration")


def test_both_demands_set_up(restoration):
    assert restoration.accepted() == {1: True, 2: True}


def test_controller_counts_cuts_and_restorations(restoration):
    c = restoration.controller
    # two cuts, two repairs, and the drop roadmA -> trxA down and up again for 0.4 ms: restoring
    # demand 1 moves its healthy B -> A direction too, and the drop switches to the new degree
    # (break before make) before the light round roadmC reaches it
    assert c["linkStateChanged:count"] == 6
    assert c["demandRestored:count"] == 2  # demand 1 at once, demand 2 after its repair
    assert c["restorationFailed:count"] == 1  # demand 2 while C -> D is down
    assert c["alarmsRaised"] == c["alarmsCleared"]


def test_restoration_breaks_the_healthy_direction_until_the_new_light_arrives(restoration):
    ev = restoration.topology_events
    drop = _rows(ev, link="roadmA.drop[0]->trxA.lineIn[0]", cause="portLossOfLight")
    assert list(drop["severity"]) == ["critical", "clear"]
    raised, cleared = drop["time"]
    assert raised == pytest.approx(0.5502, abs=1e-4)
    assert cleared - raised == pytest.approx(0.0004, abs=5e-5)  # 80 km more round roadmC


def test_cut_demand_is_rerouted_round_the_cut(restoration):
    ev = restoration.topology_events
    routed = _rows(ev, resource="demand 1", cause="restoration")
    assert len(routed) == 1
    assert routed.iloc[0]["state"] == "routed trxA>roadmA>roadmC>roadmB>trxB"
    assert 0.5 < routed.iloc[0]["time"] < 0.6


def test_demand_without_a_path_within_its_latency_bound_waits_for_the_repair(restoration):
    ev = restoration.topology_events
    attempts = _rows(ev, resource="demand 2", cause="restoration")
    assert list(attempts["state"]) == [
        "noPathWithinBound",  # the other paths (800 us, 1000 us) exceed maxDelayUs=500
        "routed trxC>roadmC>roadmD>trxD",  # after the 1.2s repair
    ]
    assert attempts.iloc[0]["time"] < 1.2 < attempts.iloc[1]["time"]


def test_cut_is_visible_to_the_client_until_restoration(restoration):
    """hostA -> hostB rides demand 1 every 5 ms; restoration takes ~50 ms."""
    sent = restoration.scalar("hostA.cli", "packetSent:count")
    replies = restoration.scalar("hostA.cli", "packetReceived:count")
    lost = sent - replies
    assert 5 <= lost <= 20, f"{lost} of {sent} requests lost: expected the ~50 ms outage only"


def test_both_demands_start_in_service(restoration):
    ev = restoration.topology_events
    early = ev[(ev["time"] < 0.5) & (ev["classification"] == "service")]
    assert set(early["state"]) == {"inService"}


# --- MarginAlarm ---------------------------------------------------------------------
# 0.5s: A -> B span loss 0.2 -> 0.3 dB/km; 1.0s: back to 0.2 dB/km.
# The OSNR margin falls from 11.6 dB to 7.8 dB, below the 9 dB minimum, still above 0.


@pytest.fixture(scope="module")
def margin(sim):
    return sim("MarginAlarm")


def test_degradation_chain_is_raised_and_cleared_in_order(margin):
    ev = margin.topology_events
    chain = [
        ("exceeded-attenuation-crossing-warning", "raised"),  # the span reports its loss
        ("TCA preFECbitErrorRate", "raised"),  # the receiver's pre-FEC BER crosses its threshold
        ("operational-state", "degraded"),  # the controller degrades the service
        ("exceeded-attenuation-crossing-warning", "cleared"),
        ("TCA preFECbitErrorRate", "cleared"),
        ("operational-state", "inService"),
    ]
    seen = [(c, s) for c, s in zip(ev["cause"], ev["state"]) if (c, s) in chain]
    # the t=0 inService comes before the chain
    assert seen[0] == ("operational-state", "inService")
    assert seen[1:] == chain


def test_degradation_follows_the_span_loss_in_time(margin):
    ev = margin.topology_events
    degraded = _rows(ev, cause="operational-state", state="degraded")
    restored = _rows(ev, cause="operational-state", state="inService")
    assert len(degraded) == 1
    assert 0.5 <= degraded.iloc[0]["time"] < 0.51
    assert 1.0 <= restored.iloc[-1]["time"] < 1.01
    assert margin.controller["serviceStateChange:count"] == 3


def test_receiver_measures_the_margin_drop(margin):
    assert margin.scalar("trxB.transceiver[0].rx", "osnrMargin:min") == pytest.approx(7.8, abs=0.1)


def test_degraded_but_correctable_service_loses_no_frames(margin):
    """A positive margin still decodes: degradation is an alarm, not an outage."""
    fec = margin.scalars_of("*.rx", "fecFailure:count")
    assert fec and not any(fec.values())
