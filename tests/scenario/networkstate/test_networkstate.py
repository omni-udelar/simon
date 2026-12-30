"""Explicit network states: lightpaths deployed exactly as given, checked against the hardware only.

StateMesh: roadmA and roadmB joined by two parallel 80 km fibers and through roadmC (80 km
+ 80 km). A <demand> that gives a path, a G.694.1 spectrum (n, m) or an operational mode is
explicit: the controller deploys it as given, with no reach, latency or QoT check, and
rejects only what the hardware cannot carry. Once deployed it is an ordinary service.
"""

from __future__ import annotations

import pandas as pd
import pytest

pytestmark = pytest.mark.gnpy

MODE_100G = "OR-W-100G-oFEC-31.6Gbd"
FIBER_1 = "fiber (roadmA → edfaAB[0])"
FIBER_2 = "fiber (roadmA → edfaAB[1])"


def _feasible(df):
    return df["feasible"].astype(str).str.lower() == "true"


def _fibers(run, demand):
    """``{fiber uid: start slot}`` of a demand's forward direction, over the whole run."""
    h = run.qot_history
    f = h[(h["original_demand_id"] == demand) & (h["lp_direction"] == 0) & (h["element_type"] == "Fiber")]
    return {uid: set(slots) for uid, slots in f.groupby("element_uid")["slot"].unique().items()}


def _launch_power(run, demand, transceiver, timestamp):
    """The launch power GNPy last gave the demand's transmitter at a simulation time."""
    h = run.qot_history
    t = h[(h["original_demand_id"] == demand) & (h["lp_direction"] == 0) & (h["element_uid"] == transceiver)
          & (h["timestamp"] == timestamp)]
    return t["signal_dbm"].iloc[-1]


def _clients_through(run, pairs):
    for i in pairs:
        sent = run.scalar(f"hostA[{i}].cli", "packetSent:count")
        assert sent > 0
        assert run.scalar(f"hostA[{i}].cli", "packetReceived:count") == sent, f"pair {i} lost requests"


# --- State: a state at t=0, a dynamic demand on top, rejections, a replacement ---------


@pytest.fixture(scope="module")
def state(sim):
    return sim("State")


def test_explicit_lightpaths_are_deployed_as_given(state):
    d = state.decisions.set_index("demand_id")
    for demand in (1, 2, 4, 5):
        assert d.loc[demand, "accepted"] == 1
    assert d.loc[1, "detail"] == f"explicit trxA>roadmA>roadmB>trxB n=-236 m=4 {MODE_100G}"
    assert d.loc[2, "detail"] == "explicit trxA>roadmA>roadmC>roadmB>trxB n=-156 m=4 OR-W-200G-oFEC-31.6Gbd"
    # the path named the degree: fiber 1 for demand 1, fiber 2 for demand 5; slot s holds n = 2s + m - 240
    assert _fibers(state, 1)[FIBER_1] == {0}
    assert FIBER_2 not in _fibers(state, 1)
    assert _fibers(state, 5)[FIBER_2] == {60}
    assert {"fiber (roadmA → edfaAC)", "fiber (roadmC → edfaCB)"} <= set(_fibers(state, 2))


def test_infeasible_explicit_lightpath_is_deployed_despite_qot_aware_admission(state):
    """gnpyAffectsRouting is on, yet the 200G lightpath below its required OSNR is set up."""
    lp = state.qot_lightpaths
    demand2 = lp[lp["original_demand_id"] == 2]
    assert not _feasible(demand2).any()
    assert (demand2["margin_db"] < 0).all()
    assert state.decisions.set_index("demand_id").loc[2, "accepted"] == 1


def test_receivers_of_the_infeasible_lightpath_report_it(state):
    """Every frame is uncorrectable, and both OTSi interfaces go out of service (change-notifications).

    The client still receives them: the receiver's bitError is lost at the transponder's lineEth
    (tests/scenario/qot, test_client_of_the_infeasible_lightpath_gets_nothing).
    """
    sent = state.scalar("hostA[1].cli", "packetSent:count")
    assert state.scalar("trxB.transceiver[1].rx", "fecFailure:count") == sent
    for i in (0, 2, 3):
        assert state.scalar(f"trxB.transceiver[{i}].rx", "fecFailure:count") == 0
    ev = state.topology_events
    down = ev[(ev["classification"] == "interface") & (ev["state"] == "outOfService")]
    assert sorted(zip(down["node"], down["resource"])) == [("trxA", "OTSI-lineIn[1]"), ("trxB", "OTSI-lineIn[1]")]


def test_dynamic_demand_is_routed_around_the_explicit_spectrum(state):
    """Demand 3 goes through RSA and QoT admission; the explicit lightpaths' slots are taken."""
    d = state.decisions.set_index("demand_id")
    assert d.loc[3, "accepted"] == 1
    assert d.loc[3, "rejection_reason"] == "NONE"
    assert pd.isna(d.loc[3, "detail"]), "a dynamic demand is not explicit"
    fibers = _fibers(state, 3)
    assert fibers == {FIBER_1: {4}}, "first fit after demand 1's slots 0-3"


def test_partial_explicit_demand_is_completed(state):
    """Demand 4 gives its path only: the mode follows its rate, the spectrum is the first free."""
    d = state.decisions.set_index("demand_id")
    assert d.loc[4, "detail"] == f"explicit trxA>roadmA>roadmB>trxB n=-236 m=4 {MODE_100G}"
    assert _fibers(state, 4)[FIBER_2] == {0}


@pytest.mark.parametrize(
    "demand, reason, detail",
    [
        (10, "EXPLICIT_SLOT_BUSY", "slot 0 is in use on roadmA.out[0] -> roadmB.in[0]"),
        (11, "EXPLICIT_PATH", "hop roadmA -> roadmB is ambiguous: 2 parallel links"),
        (12, "EXPLICIT_PATH", "no link roadmC -> trxB"),
        (13, "EXPLICIT_PATH", "no node 'roadmX'"),
        (14, "EXPLICIT_MODE", "unknown operational mode 'OR-W-999G'"),
        (15, "EXPLICIT_MODE", "OR-W-400G-oFEC-63.1Gbd is not supported by both trxA and trxB"),
        (16, "EXPLICIT_MODE", "rateGbps=100, but operational mode OR-W-200G-oFEC-31.6Gbd carries 200"),
        (17, "EXPLICIT_SPECTRUM", "n=-235 m=4 does not start on a 12.5 GHz slot edge"),
        (18, "EXPLICIT_SPECTRUM", "n=500 m=4 is outside the band"),
        (19, "EXPLICIT_SPECTRUM", "m=3 (37.5 GHz) is narrower than the 50 GHz channel spacing"),
        (20, "EXPLICIT_SPECTRUM", "n and m go together"),
        (21, "EXPLICIT_PORT_BUSY", "line port trxA.lineOut[0] carries another lightpath"),
        (22, "EXPLICIT_NO_CHANNEL", "no free channel"),
        (23, "EXPLICIT_SPECTRUM", "targetWidthGHz=75 GHz conflicts with m=4 (50 GHz)"),
        (24, "EXPLICIT_ODU", "trxA: ODU 0 (ODU0): tributary slots 81 are taken or not in OTU4"),
        (25, "EXPLICIT_ODU", "trxA: ODU 0 (ODU2) needs 8 tributary slots of OTU4, 4 are given"),
    ],
)
def test_what_the_hardware_cannot_carry_is_rejected_with_its_cause(state, demand, reason, detail):
    d = state.decisions.set_index("demand_id")
    assert d.loc[demand, "accepted"] == 0
    assert d.loc[demand, "rejection_reason"] == reason
    assert detail in d.loc[demand, "detail"]


def test_rejections_are_counted_and_light_nothing(state):
    c = state.controller
    assert c["rejectedDemands_Explicit"] == 16
    assert (c["rejectedDemands_QoT"], c["rejectedDemands_RMSA"], c["rejectedDemands_Provisioning"]) == (0, 0, 0)
    assert state.scalar("trxB.transceiver[4].rx", "receivedPower:histogram:count") == 0


def test_launch_power_is_provisioned_with_the_service(state):
    """Demand 1 launches at -2 dBm; its line port returns to its own 0 dBm when it is deleted."""
    assert _launch_power(state, 1, "trx trxA:0", 0) == pytest.approx(-2.0)
    assert _launch_power(state, 3, "trx trxA:2", 0) == pytest.approx(0.0)
    assert _launch_power(state, 5, "trx trxA:0", 1) == pytest.approx(0.0)


def test_the_state_changes_at_one_second(state):
    """Demand 1 is torn down and demand 5 takes its line port on fiber 2."""
    lp = state.qot_lightpaths
    last = lp[lp["timestamp"] == lp["timestamp"].max()]
    assert set(last["original_demand_id"]) == {2, 3, 4, 5}
    _clients_through(state, (2, 3))


def _half(run, pair):
    """Requests of a pair answered, over those sent from 0.1s to 1.9s (one per 10 ms)"""
    sent = run.scalar(f"hostA[{pair}].cli", "packetSent:count")
    return run.scalar(f"hostA[{pair}].cli", "packetReceived:count") / sent


def test_demand_odus_carry_the_clients_they_name(state):
    """Demand 1's ODU0 carries client port 4 on line port 0, at both ends: pair 4 rides demand 1
    until it leaves at 1s; client port 0 has no ODU while it is up."""
    assert _half(state, 4) == pytest.approx(0.5, abs=0.02)


def test_deleting_the_odus_restores_the_ports_own(state):
    """With demand 1 gone, line port 0 derives its ODU again: pair 0 talks over demand 5 from 1s,
    and pair 4 is back on line port 4, which has no lightpath."""
    assert _half(state, 0) == pytest.approx(0.5, abs=0.02)
    for pair in (0, 4):
        assert state.scalar(f"hostA[{pair}].cli", "packetReceived:count") == 90


# --- Refused: a configuration a transponder refuses -----------------------------------


@pytest.fixture(scope="module")
def refused(sim):
    return sim("Refused")


def test_refused_configuration_rolls_the_service_back(refused):
    """The transponder answers the ODU with an rpc-error; the controller undoes the lightpath and
    records the device's reason."""
    d = refused.decisions.set_index("demand_id")
    rejected = d[d["rejection_reason"] == "PROVISIONING_FAILED"]
    assert list(rejected.index) == [1]
    detail = rejected.loc[1, "detail"]
    assert detail.startswith(("trxA: ", "trxB: "))
    assert "ODU 0: client port 0 runs at 0.1" in detail and "ODU2e CBR carries 10" in detail
    assert refused.controller["rejectedDemands_Provisioning"] == 1
    ev = refused.topology_events
    refusals = ev[ev["cause"] == "configuration-refused"]
    assert set(refusals["node"]) == {"trxA", "trxB"}, "both transponders refuse it"
    assert refusals["state"].str.contains("ODU2e CBR carries 10").all()


def test_rollback_frees_what_the_refused_service_held(refused):
    """Demand 2 takes the same line ports and spectrum, and pair 0 rides it on the ports' own ODU."""
    d = refused.decisions.set_index("demand_id")
    assert d.loc[2, "accepted"] == 1
    assert _fibers(refused, 2)[FIBER_1] == {0}
    _clients_through(refused, (0,))


# --- BrokenLink: a lightpath provisioned onto a cut fiber ------------------------------


@pytest.fixture(scope="module")
def broken(sim):
    return sim("BrokenLink")


def test_lightpath_onto_a_cut_fiber_is_provisioned(broken):
    d = broken.decisions.set_index("demand_id")
    assert d.loc[1, "accepted"] == 1
    assert _fibers(broken, 1)[FIBER_2] == {0}
    ev = broken.topology_events
    cut = ev[(ev["cause"] == "lossOfSignal") & (ev["severity"] == "critical")]
    assert set(cut["link"]) == {"roadmA.out[1]->roadmB.in[1]", "roadmB.out[1]->roadmA.in[1]"}
    assert (cut["time"] < 1.0).all(), "the fiber is cut before the lightpath is provisioned"


def test_it_starts_out_of_service_and_comes_up_with_the_repair(broken):
    ev = broken.topology_events
    service = ev[(ev["classification"] == "service") & (ev["resource"] == "demand 1")]
    assert list(service["state"]) == ["outOfService (link)", "inService"]
    assert list(service["time"]) == [pytest.approx(1.0), pytest.approx(1.5, abs=0.01)]
    # pair 0 talks from 1.1s: nothing until the 1.5s repair, everything after it
    sent = broken.scalar("hostA[0].cli", "packetSent:count")
    received = broken.scalar("hostA[0].cli", "packetReceived:count")
    assert 0 < received < sent
    assert received == pytest.approx(sent * 0.4 / 0.8, abs=2)


# --- Restoration: an explicit lightpath is an ordinary service -------------------------


@pytest.fixture(scope="module")
def restoration(sim):
    return sim("Restoration")


def test_explicit_lightpath_is_restored_round_a_cut(restoration):
    assert restoration.controller["demandRestored:count"] == 1
    ev = restoration.topology_events
    routed = ev[(ev["resource"] == "demand 1") & (ev["cause"] == "restoration")]
    assert list(routed["state"]) == ["routed trxA>roadmA>roadmB>trxB"]
    assert _fibers(restoration, 1) == {FIBER_1: {0}, FIBER_2: {0}}, "fiber 1, then fiber 2"
    sent = restoration.scalar("hostA[0].cli", "packetSent:count")
    assert sent - 10 < restoration.scalar("hostA[0].cli", "packetReceived:count") < sent


def test_restored_lightpath_drops_the_launch_power_it_was_given(restoration):
    """The -2 dBm belonged to the old path: the new one launches at the port's own 0 dBm."""
    t = float(restoration.topology_events.query("cause == 'restoration'")["time"].iloc[0])
    assert _launch_power(restoration, 1, "trx trxA:0", 0) == pytest.approx(-2.0)
    assert _launch_power(restoration, 1, "trx trxA:0", t) == pytest.approx(0.0)


# --- Degradation: tear-down-weakest takes a lightpath down as a whole ------------------


@pytest.fixture(scope="module")
def degradation(sim):
    return sim("Degradation")


def test_a_new_demand_degrades_the_lightpath_next_to_it(degradation):
    """At 9.5 dBm per channel, demand 2's channel costs demand 1 ~1.5 dB: from 0.8 dB of margin to -0.7."""
    lp = degradation.qot_lightpaths
    demand1 = lp[(lp["original_demand_id"] == 1) & (lp["lp_direction"] == 0)].set_index("timestamp")["margin_db"]
    assert demand1.loc[0] > 0
    assert demand1.loc[1] < 0
    d = degradation.decisions.set_index("demand_id")
    assert d.loc[2, "accepted"] == 1


def test_the_weakest_lightpath_is_torn_down_and_reported(degradation):
    assert degradation.controller["tornDownDemands"] == 1
    ev = degradation.topology_events
    policy = ev[ev["cause"] == "degradation-policy"]
    assert list(zip(policy["time"], policy["resource"])) == [(1.0, "demand 1")]
    service = ev[(ev["classification"] == "service") & (ev["resource"] == "demand 1")]
    assert list(service["state"])[-1] == "outOfService (policy)"


def test_the_torn_down_lightpath_goes_dark(degradation):
    """Its transponders are deprovisioned: pair 0 gets nothing from 1s until demand 3 takes the port at 1.5s."""
    # one request per 10 ms from 0.1s to 1.9s: 90 answered before 1s, 40 after 1.5s
    assert degradation.scalar("hostA[0].cli", "packetSent:count") == 180
    assert degradation.scalar("hostA[0].cli", "packetReceived:count") == 130
    sent = degradation.scalar("hostA[2].cli", "packetSent:count")
    assert degradation.scalar("hostA[2].cli", "packetReceived:count") == sent


def test_its_channel_is_dark_downstream_of_the_deleted_cross_connects(degradation):
    """Demand 3 reuses demand 1's frequency: no element downstream re-announces demand 1's laser,
    so its receivers go straight to in service (no QoT failure before the new light arrives)."""
    ev = degradation.topology_events
    assert ev[ev["classification"] == "interface"].empty
    service = ev[(ev["classification"] == "service") & (ev["resource"] == "demand 3")]
    assert list(service["state"]) == ["inService"]


def test_its_spectrum_port_and_qot_entries_are_released(degradation):
    """Demand 3 takes demand 1's line port and slots; GNPy then holds demands 2 and 3 only, both directions."""
    d = degradation.decisions.set_index("demand_id")
    assert d.loc[3, "accepted"] == 1
    assert d.loc[3, "detail"] == f"explicit trxA>roadmA>roadmB>trxB n=-236 m=4 {MODE_100G}"
    lp = degradation.qot_lightpaths
    last = lp[lp["timestamp"] == 1.5]
    assert sorted(zip(last["original_demand_id"], last["lp_direction"])) == [(2, 0), (2, 1), (3, 0), (3, 1)]
