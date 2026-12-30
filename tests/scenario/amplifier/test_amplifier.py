"""A span and its preamplifier between two ROADMs (AmplifiedLine), GNPy in power mode."""

from __future__ import annotations

import pytest

pytestmark = pytest.mark.gnpy

DROP_PCH_OUT_DBM = -10.0  # simulations/shared/gnpy_test.ini
RX_FLOOR_DBM = -20.0  # minimum receive power of the OpenROADM 100G mode


def _edfa(run, uid):
    h = run.qot_history
    rows = h[(h["element_type"] == "Edfa") & (h["element_uid"] == uid)]
    assert not rows.empty, f"no GNPy rows for {uid}"
    return rows.iloc[-1]


@pytest.fixture(scope="module")
def amplified(sim):
    return sim("Amplified")


@pytest.fixture(scope="module")
def too_long(sim):
    return sim("SpanTooLong")


def test_amplified_lightpath_is_feasible_both_ways(amplified):
    assert amplified.accepted() == {1: True}
    lp = amplified.qot_lightpaths
    assert set(lp["lp_direction"]) == {0, 1}
    assert (lp["feasible"].astype(str).str.lower() == "true").all()


def test_amplified_receivers_sit_at_the_roadm_drop_power(amplified):
    for side in ("transponderA", "transponderB"):
        rx = f"{side}.transceiver[0].rx"
        assert amplified.scalar(rx, "receivedPower:min") == pytest.approx(DROP_PCH_OUT_DBM, abs=0.5)
        assert amplified.scalar(rx, "osnrMargin:min") > 0
        assert amplified.scalar(rx, "rxRejected:count") == 0
        assert amplified.scalar(rx, "fecFailure:count") == 0


def test_amplifier_reports_its_gsnr(amplified):
    for amp in ("edfaAB[0].core", "edfaBA[0].core"):
        assert amplified.scalar(amp, "gsnr:mean") > 0


def test_amplified_client_gets_through(amplified):
    sent = amplified.scalar("hostA[0].cli", "packetSent:count")
    assert sent > 0
    assert amplified.scalar("hostA[0].cli", "packetReceived:count") == sent


def test_span_beyond_the_edfa_gain_leaves_the_receiver_below_its_floor(too_long, amplified):
    """200 km is 40 dB of loss; the EDFA gives the same gain as for 80 km, its maximum."""
    edfa_long, edfa_short = _edfa(too_long, "edfa edfaAB[0]"), _edfa(amplified, "edfa edfaAB[0]")
    assert edfa_long["effective_gain_db"] == pytest.approx(edfa_short["effective_gain_db"])
    # 120 km more fiber at 0.2 dB/km, none of it made up
    assert edfa_long["signal_dbm"] == pytest.approx(edfa_short["signal_dbm"] - 24, abs=0.1)
    assert too_long.scalar("transponderB.transceiver[0].rx", "receivedPower:min") < RX_FLOOR_DBM


def test_span_too_long_is_infeasible_and_the_client_gets_nothing(too_long):
    assert too_long.accepted() == {1: True}, "QoT does not gate admission here (gnpyAffectsRouting=false)"
    lp = too_long.qot_lightpaths
    assert (lp["feasible"].astype(str).str.lower() == "false").all()
    sent = too_long.scalar("hostA[0].cli", "packetSent:count")
    assert too_long.scalar("transponderB.transceiver[0].rx", "rxRejected:count") == sent > 0
    assert too_long.scalar("hostA[0].cli", "packetReceived:count") == 0


# --- GainChange: a gain set at runtime reaches GNPy and the receiver --------------------


@pytest.fixture(scope="module")
def gain_change(sim):
    return sim("GainChange")


def test_a_gain_set_on_the_amplifier_is_kept_by_power_mode(gain_change):
    """Power mode computes the EDFA's gain from the span; once the device is set to 6 dB, GNPy keeps 6 dB."""
    h = gain_change.qot_history
    edfa = h[(h["element_type"] == "Edfa") & (h["element_uid"] == "edfa edfaAB[0]")].set_index("timestamp")
    assert edfa.loc[0, "effective_gain_db"] > 6
    assert edfa.loc[1, "trigger"] == "edfaGain:edfa edfaAB[0]"
    assert edfa.loc[1, "effective_gain_db"] == pytest.approx(6.0)


def test_the_lowered_gain_leaves_only_its_direction_infeasible(gain_change):
    lp = gain_change.qot_lightpaths
    after = lp[lp["timestamp"] == 1].set_index("lp_direction")
    feasible = after["feasible"].astype(str).str.lower() == "true"
    assert not feasible.loc[0], "A -> B crosses edfaAB[0]"
    assert feasible.loc[1], "B -> A does not"


def test_the_receiver_measures_the_new_power_without_client_traffic(gain_change, amplified):
    """The amplifier re-announces its channels: the receiver goes out of service at 1s (change-notification)."""
    rx = "transponderB.transceiver[0].rx"
    assert gain_change.scalar(rx, "receivedPower:max") == pytest.approx(amplified.scalar(rx, "receivedPower:max"))
    assert gain_change.scalar(rx, "receivedPower:min") < RX_FLOOR_DBM
    ev = gain_change.topology_events
    down = ev[(ev["classification"] == "interface") & (ev["state"] == "outOfService")]
    assert list(zip(down["node"], down["resource"])) == [("transponderB", "OTSI-lineIn[0]")]
    assert down["time"].iloc[0] == pytest.approx(1.0, abs=1e-6)  # the 1 m patch to roadmB: 5 ns


def test_the_client_loses_what_crosses_the_amplifier_after_the_change(gain_change):
    # one request per 10 ms from 0.1s to 1.9s: answered until 1s, none after
    assert gain_change.scalar("hostA[0].cli", "packetSent:count") == 180
    assert gain_change.scalar("hostA[0].cli", "packetReceived:count") == 90
    assert gain_change.scalar("transponderB.transceiver[0].rx", "rxRejected:count") == 90
