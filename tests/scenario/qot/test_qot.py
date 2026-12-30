"""The QoT GNPy gives each lightpath, and what its client sees of it.

AmplifiedLine with a transit OXC: roadmA - 80 km - OXC - 80 km - roadmB, one channel per
client pair. The ROADMs launch at -20 dBm per channel and have no booster, so a 100G
lightpath gets a GSNR of 8.8 dB here, 0.8 dB above the OpenROADM 100G mode's requirement:
enough for 100G, not for 200G.
"""

from __future__ import annotations

import math
from pathlib import Path

import pytest

from harness.scenarios import demand_count

pytestmark = pytest.mark.gnpy

HERE = Path(__file__).parent
DROP_PCH_OUT_DBM = -10.0  # simulations/shared/gnpy_test.ini
# operational-mode baud rates: mode_catalog.json, and src/rsa/OperationalMode.cc for 100G
BAUD_RATE = {12.5: 3.95e9, 50: 15.79e9, 100: 31.57e9}


def _feasible(df):
    return df["feasible"].astype(str).str.lower() == "true"


def _last_run(run):
    """Rows of the last GNPy run: each run writes one row per lightpath it evaluates."""
    lp = run.qot_lightpaths
    return lp.tail(int(lp["active_count"].iloc[-1]))


def _clients_through(run, pairs):
    for i in pairs:
        sent = run.scalar(f"hostA[{i}].cli", "packetSent:count")
        assert sent > 0
        assert run.scalar(f"hostA[{i}].cli", "packetReceived:count") == sent, f"pair {i} lost requests"


# --- Channels: four pairs, four channels ----------------------------------------------


@pytest.fixture(scope="module")
def channels(sim):
    return sim("Channels")


def test_every_pair_gets_its_channel(channels):
    n = demand_count(HERE / "channels.xml")
    assert channels.accepted() == {i: True for i in range(1, n + 1)}
    last = _last_run(channels)
    assert len(last) == 2 * n  # both directions
    assert _feasible(last).all()


def test_channel_frequency_changes_the_gsnr(channels):
    """Same path, mode and power: only the channel differs, and GNPy's GSNR with it."""
    gsnr = _last_run(channels).groupby("original_demand_id")["gsnr_db"].mean()
    assert gsnr.nunique() == len(gsnr)
    assert gsnr.max() - gsnr.min() < 0.1


def test_receivers_see_the_lightpath_qot(channels):
    rx = "transponder*.transceiver[*].rx"
    assert all(p == pytest.approx(DROP_PCH_OUT_DBM, abs=1) for p in channels.scalars_of(rx, "receivedPower:min").values())
    assert all(m > 0 for m in channels.scalars_of(rx, "osnrMargin:min").values())
    assert set(channels.scalars_of(rx, "fecFailure:count").values()) == {0}


def test_every_client_gets_through(channels):
    _clients_through(channels, range(4))


# --- Lifecycle: a channel joins, another leaves ---------------------------------------


@pytest.fixture(scope="module")
def lifecycle(sim):
    return sim("Lifecycle")


def test_gnpy_reruns_on_every_set_up_and_teardown(lifecycle):
    lp = lifecycle.qot_lightpaths
    runs = lp.groupby(["timestamp", "active_count"], sort=False)["trigger"].first().reset_index()
    assert list(runs["trigger"]) == ["allocation"] * 4 + ["teardown"]
    assert list(runs["timestamp"]) == [0, 0, 0, 0.5, 1.0]
    assert list(runs["active_count"]) == [2, 4, 6, 8, 6]


def test_last_gnpy_run_holds_the_demands_still_up(lifecycle):
    last = _last_run(lifecycle)
    assert set(last["original_demand_id"]) == {1, 3, 4}
    assert (last.groupby("original_demand_id")["lp_direction"].nunique() == 2).all()


def test_teardown_cuts_its_client_only(lifecycle):
    """Pair 1 sends every 10 ms from 0.1 s: the 90 requests before the 1 s teardown get through."""
    assert lifecycle.scalar("hostA[1].cli", "packetReceived:count") == 90
    _clients_through(lifecycle, (0, 2, 3))


# --- MixedRates: each rate's mode ----------------------------------------------------


@pytest.fixture(scope="module")
def mixed(sim):
    return sim("MixedRates")


def test_every_rate_is_set_up_and_feasible(mixed):
    assert mixed.accepted() == {1: True, 2: True, 3: True}
    assert _feasible(_last_run(mixed)).all()
    _clients_through(mixed, range(3))


def test_gnpy_gets_each_modes_baud_rate(mixed):
    """Same channel conditions: the GSNR in the signal bandwidth scales with 1/baud rate."""
    gsnr = _last_run(mixed).groupby("original_demand_id")["gsnr_db"].mean()
    for demand, rate in ((1, 12.5), (2, 50)):
        expected = 10 * math.log10(BAUD_RATE[100] / BAUD_RATE[rate])
        assert gsnr[demand] - gsnr[3] == pytest.approx(expected, abs=0.2)


def test_lower_rate_modes_leave_more_margin(mixed):
    margins = [mixed.scalar(f"transponderB.transceiver[{i}].rx", "osnrMargin:min") for i in range(3)]
    assert margins == sorted(margins, reverse=True)
    assert margins[-1] > 0


# --- QotBlind / QotAdmission: a 200G demand the line cannot carry ---------------------


@pytest.fixture(scope="module")
def blind(sim):
    return sim("QotBlind")


@pytest.fixture(scope="module")
def admission(sim):
    return sim("QotAdmission")


def test_qot_blind_admission_lights_an_infeasible_lightpath(blind):
    assert blind.accepted() == {1: True, 2: True}
    last = _last_run(blind).set_index("original_demand_id")
    assert _feasible(last.loc[[1]]).all()
    assert not _feasible(last.loc[[2]]).any()
    assert (last.loc[2, "margin_db"] < 0).all()


def test_receivers_of_the_infeasible_lightpath_report_it(blind):
    """Every frame is uncorrectable, and both OTSi interfaces go out of service."""
    sent = blind.scalar("hostA[1].cli", "packetSent:count")
    assert blind.scalar("transponderB.transceiver[1].rx", "fecFailure:count") == sent
    assert blind.scalar("transponderB.transceiver[0].rx", "fecFailure:count") == 0
    ev = blind.topology_events
    down = ev[(ev["classification"] == "interface") & (ev["state"] == "outOfService")]
    assert sorted(zip(down["node"], down["resource"])) == [
        ("transponderA", "OTSI-lineIn[1]"),
        ("transponderB", "OTSI-lineIn[1]"),
    ]


@pytest.mark.xfail(
    strict=True,
    reason="The receiver marks uncorrectable frames with bitError, but the transponder's lineEth "
    "re-sends them in a new Ethernet signal and INET's EthernetMacPhy checks only the signal's "
    "bitError: the client receives every frame of an infeasible lightpath.",
)
def test_client_of_the_infeasible_lightpath_gets_nothing(blind):
    assert blind.scalar("hostA[1].cli", "packetReceived:count") == 0


def test_qot_aware_admission_rejects_the_demand_gnpy_finds_infeasible(admission):
    d = admission.decisions.set_index("demand_id")
    assert admission.accepted() == {1: True, 2: False}
    assert admission.controller["qotDecisionTime:count"] >= 2, "every candidate GNPy checks is timed"
    assert d.loc[2, "rejection_reason"] == "QOT_GNPY"
    assert d.loc[2, "options_tried"] == 2, "both 200G modes are tried"
    c = admission.controller
    assert (c["rejectedDemands_QoT"], c["rejectedDemands_RMSA"]) == (1, 0)


def test_rejected_demand_lights_nothing_and_its_client_gets_nothing(admission):
    assert admission.scalar("hostA[1].cli", "packetReceived:count") == 0
    assert admission.scalar("transponderB.transceiver[1].rx", "receivedPower:histogram:count") == 0
    ev = admission.topology_events
    assert ev[ev["classification"] == "interface"].empty
    _clients_through(admission, (0,))
