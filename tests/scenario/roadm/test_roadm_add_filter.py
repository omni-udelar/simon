"""The WSS behind a ROADM add port passes only the provisioned channel.

Lightpath X is restored onto the degree that carries lightpath V, while X's transponder is
still lit on its old channel. If that channel reached the degree, V's far-end receiver
would raise portLossOfLight and restoration would take V down.
"""

from __future__ import annotations

import pytest



@pytest.fixture(scope="module")
def run(sim):
    return sim()


def test_both_lightpaths_set_up(run):
    assert run.accepted() == {1: True, 2: True}
    assert run.controller["successfulDemands"] == 2


def test_cut_lightpath_is_restored(run):
    assert run.controller["demandRestored:count"] == 1
    assert run.controller["restorationFailed:count"] == 0


def test_only_the_cut_link_changes_state(run):
    assert run.controller["linkStateChanged:count"] == 1


def test_other_lightpath_never_sees_the_stale_channel(run):
    ev = run.topology_events
    v_alarms = ev[(ev["node"] == "tpVfar") & (ev["cause"] == "portLossOfLight")]
    assert v_alarms.empty, f"tpVfar raised portLossOfLight:\n{v_alarms.to_string()}"
    assert run.scalar("tpVfar.transceiver[0].rx", "rxRejected:count") == 0


def test_restored_lightpath_goes_through_roadmB(run):
    ev = run.topology_events
    restored = ev[(ev["resource"] == "demand 1") & (ev["cause"] == "restoration")]
    assert len(restored) == 1
    assert "roadmB" in restored.iloc[0]["state"]
