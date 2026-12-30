"""The GN model the scenarios run against GNPy's per-channel GGN model (``nlimodel/``).

The test scenarios use ``gn_model_analytic`` for speed (simulations/shared/gnpy_test.ini).
Here six channels launched at 2 dBm make NLI a sizeable part of the GSNR; there the GN model
must stay close to GGN and on the safe side of it, so the scenarios' verdicts hold.
"""

from __future__ import annotations

import os

import pytest

pytestmark = pytest.mark.gnpy

SCENARIO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "nlimodel")
MAX_GN_PESSIMISM_DB = 0.3  # GN below GGN by 0.17 to 0.20 dB on this load


def _last_run(run):
    lp = run.qot_lightpaths
    return lp.tail(int(lp["active_count"].iloc[-1])).set_index(["original_demand_id", "lp_direction"])


@pytest.fixture(scope="module")
def runs(sim):
    return {c: _last_run(sim(c, scenario=SCENARIO)) for c in ("Gn", "Ggn")}


def test_both_models_see_the_same_lightpaths_and_ase(runs):
    gn, ggn = runs["Gn"], runs["Ggn"]
    assert list(gn.index) == list(ggn.index)
    assert len(gn) == 12  # six demands, both directions
    assert (gn["osnr_db"] - ggn["osnr_db"]).abs().max() < 0.01


def test_nli_matters_on_this_load(runs):
    gn = runs["Gn"]
    assert (gn["osnr_db"] - gn["gsnr_db"]).min() > 3


def test_gn_model_is_close_to_ggn_and_conservative(runs):
    delta = runs["Ggn"]["gsnr_db"] - runs["Gn"]["gsnr_db"]
    assert (delta >= 0).all(), "GN must not promise a GSNR that GGN does not"
    assert delta.max() <= MAX_GN_PESSIMISM_DB, f"GN below GGN by up to {delta.max():.3f} dB"
    feasible = {c: list(r["feasible"].astype(str).str.lower() == "true") for c, r in runs.items()}
    assert feasible["Gn"] == feasible["Ggn"]
