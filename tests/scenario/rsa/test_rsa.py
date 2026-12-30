"""Each config drives the RMSA into one outcome, at the boundary that decides it.

The decisions CSV gives each demand's outcome; the controller scalars must agree with it.
Limits are SimON's RSA heuristics (src/rsa/Modulation.cc), see the scenario's omnetpp.ini.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from harness.scenarios import demand_count

HERE = Path(__file__).parent


# config -> demand XML, {demand id: accepted}
EXPECTED = {
    "Base": ("base.xml", {1: True, 2: True}),
    # 499 km within 16QAM's 500 km; 501 km beyond it; 200G at 501 km falls back to QPSK
    "ReachFail": ("reach_fail.xml", {1: True, 2: False, 3: True}),
    "UnsupportedRate": ("unsupported_rate.xml", {1: False, 2: True}),
    "TransponderBusy": ("transponder_busy.xml", {1: True, 2: True, 3: False}),
    # 4 links within 16QAM's 4; 5 links beyond it; 200G over 5 links falls back to QPSK
    "HopLimitFail": ("hop_limit_fail.xml", {1: True, 2: False, 3: True}),
    # 49 x 7 slots = 343 of 344: the 50th 400G channel does not fit
    "SpectrumFail": ("spectrum_fail.xml", {**{i: True for i in range(1, 50)}, 50: False}),
    "SliceablePort": ("sliceable_port.xml", {1: True, 2: True, 3: True}),
}


@pytest.fixture(scope="module", params=sorted(EXPECTED))
def case(request, sim):
    config = request.param
    xml, accepted = EXPECTED[config]
    return sim(config), xml, accepted


def test_each_demand_has_the_expected_outcome(case):
    run, _, expected = case
    assert run.accepted() == expected


def test_rejections_are_rsa_rejections(case):
    run, _, expected = case
    rejected = run.decisions[run.decisions["accepted"] == 0]
    assert set(rejected["rejection_reason"]) <= {"RMSA"}
    # an RSA rejection means no option survived the filters
    assert (rejected["options_tried"] == 0).all()


def test_controller_counters_match_the_decisions(case):
    run, xml, expected = case
    c = run.controller
    n_rejected = sum(not a for a in expected.values())
    assert c["totalDemands"] == demand_count(HERE / xml) == len(expected)
    assert c["successfulDemands"] == len(expected) - n_rejected
    assert c["rejectedDemands_RMSA"] == c["rejectedDemands"] == n_rejected
    assert c["rejectedDemands_QoT"] == 0
    rejected_gbps = run.decisions.loc[run.decisions["accepted"] == 0, "rate_gbps"].sum()
    assert c["rejectedTrafficGbps"] == pytest.approx(rejected_gbps)


def test_teardown_stops_only_that_demands_client_traffic(sim):
    """Base: demand 1 is torn down at t=6s. host_i[0] pings every 200 ms from 0.1s."""
    run = sim("Base")
    sent0, replies0 = run.pings("host_i[0].app[0]")
    sent1, replies1 = run.pings("host_i[1].app[0]")
    assert sent1 == replies1 > 0, "demand 2 stays up: every ping is answered"
    # pings sent at 0.1 .. 5.9 s, before the teardown, are answered; later ones are lost
    assert replies0 == 30
    assert sent0 == sent1


def test_sliceable_port_raises_no_loss_of_light(sim):
    """SliceablePort: demand 2 moves a[0]'s laser off demand 1's channel, so b[0] sees no light."""
    run = sim("SliceablePort")
    ev = run.topology_events
    alarms = ev[ev["cause"] == "portLossOfLight"]
    assert alarms.empty, f"portLossOfLight raised:\n{alarms.to_string()}"
