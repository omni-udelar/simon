"""EDFA gain control under load: AGC saturation, NF-optimized AGC and the GA optimizer.

AmplifiedLine with three 80 km spans per direction, each ending in a std_medium_gain EDFA
(gain 15 to 26 dB, p_max 23 dBm), and 80 demands in 4 phases of 20 at 5 dBm per channel.

Not asserted: that NF-optimized AGC or the GA raise the GSNR. At this load NF-optimized
AGC holds the gains at p_max - p_in, floored at gain_min, which saturates the cascade
earlier than plain AGC and lowers the mean GSNR; the GA's light search (4 x 2) does not
make it up. The tests check that each mechanism acts, not that it pays off here.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from harness.scenarios import demand_count

pytestmark = pytest.mark.gnpy

HERE = Path(__file__).parent
AGC_MAX_ITERATIONS = 10  # omnetpp.ini
GA_GENERATIONS = 2  # omnetpp.ini, GaOptimizer: GA runs write it in agc_iterations (GnpyModule.cc)
PHASE_SIZE = 40  # lightpaths per phase: 20 demands, both directions
GAIN_MIN_DB, GAIN_FLATMAX_DB = 15, 26  # std_medium_gain, simulations/shared/eqpt_config.json


def _saturated(run):
    h = run.qot_history
    edfa = h[h["element_type"] == "Edfa"]
    return edfa[edfa["saturated"].astype(str).str.lower() == "true"]


def _final_gains(run):
    h = run.qot_history
    edfa = h[(h["element_type"] == "Edfa") & (h["active_count"] == h["active_count"].max())]
    return edfa.groupby("element_uid")["effective_gain_db"].last()


@pytest.fixture(scope="module")
def agc(sim):
    return sim("Agc")


@pytest.fixture(scope="module")
def nfopt(sim):
    return sim("NfOptimized")


@pytest.fixture(scope="module")
def ga(sim):
    return sim("GaOptimizer")


@pytest.fixture(scope="module", params=["Agc", "NfOptimized", "GaOptimizer"])
def every(request, sim):
    return sim(request.param)


def test_every_demand_is_set_up_and_feasible(every):
    n = demand_count(HERE / "demands.xml")
    assert every.controller["successfulDemands"] == n
    lp = every.qot_lightpaths
    assert lp["active_count"].max() == 2 * n
    last = lp.tail(2 * n)
    assert (last["feasible"].astype(str).str.lower() == "true").all()


# --- Agc ------------------------------------------------------------------------------


def test_edfas_saturate_only_in_the_last_phase(agc):
    saturated = _saturated(agc)
    assert not saturated.empty, "phase 4 drives the cascade past p_max"
    assert saturated["active_count"].min() > 3 * PHASE_SIZE, "phases 1-3 stay below p_max"


def test_agc_converges_within_its_iteration_budget(agc):
    assert agc.qot_lightpaths["agc_iterations"].max() <= AGC_MAX_ITERATIONS


def test_agc_needs_more_iterations_under_load(agc):
    lp = agc.qot_lightpaths
    first_phase = lp[lp["active_count"] <= PHASE_SIZE]["agc_iterations"].max()
    last_phase = lp[lp["active_count"] > 3 * PHASE_SIZE]["agc_iterations"].max()
    assert last_phase > first_phase


# --- NfOptimized ----------------------------------------------------------------------


def test_nf_optimized_agc_sets_other_gains_within_the_flat_range(agc, nfopt):
    base, opt = _final_gains(agc), _final_gains(nfopt)
    assert list(base.index) == list(opt.index)
    assert (base - opt).abs().max() > 0.1
    # the first EDFA's gain follows the ROADM's launch; the cascaded ones are NF-optimized
    cascaded = opt[~opt.index.str.endswith("[0]")]
    assert ((cascaded >= GAIN_MIN_DB) & (cascaded <= GAIN_FLATMAX_DB)).all(), cascaded.to_dict()


# --- GaOptimizer ----------------------------------------------------------------------


def test_ga_optimizer_runs_on_every_evaluation(ga):
    lp = ga.qot_lightpaths
    assert (lp["trigger"] == "allocation_ga").all()
    assert set(lp["agc_iterations"]) == {GA_GENERATIONS}


def test_ga_optimizer_retunes_the_gains(nfopt, ga):
    base, opt = _final_gains(nfopt), _final_gains(ga)
    assert list(base.index) == list(opt.index)
    assert (base - opt).abs().max() > 0.1
    assert _saturated(ga).empty, "the GA's gains keep the cascade below p_max"
