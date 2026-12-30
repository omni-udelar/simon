"""Autonomous GNPy-vs-simulator QoT validation for TestGnpyTransmissionExample.

Hard pass/fail gate: per-channel and mean GSNR, and mean OSNR-ASE (GNPy's headline
QoT). CD, PMD, EDFA effective gain, Delta_P and lightpath feasibility are computed and
printed (``pytest -s``), and written to ``gnpy_validation_report.txt`` in the run's
sandbox, for information: they never fail the run.

Per-channel GSNR is compared by interpolating GNPy's smooth GSNR(frequency) curve
onto the simulator's channel frequencies: the two combs sit on grids offset by a
fixed 25 GHz (a grid-definition detail, not a physics difference), so index/nearest
matching would misalign them while interpolation isolates the physical agreement.
"""

from __future__ import annotations

import os

import numpy as np

# --- Tolerances (dB unless noted) -----------------------------------------------
# Hard gate. The engine matches GNPy to <0.005 dB in practice; these leave margin.
GSNR_MEAN_TOL = 0.1
GSNR_CH_TOL = 0.15
OSNR_MEAN_TOL = 0.1
# Informational only (reported, never fail the run).
CD_TOL = 2.0      # ps/nm
PMD_TOL = 0.05    # ps
GAIN_TOL = 0.1    # dB
DELTAP_TOL = 0.1  # dB



def _interp_gnpy_to_sim(sim, ref) -> np.ndarray:
    """GNPy per-channel GSNR sampled at the simulator's channel frequencies."""
    return np.interp(sim.freq_hz, ref.freq_hz, ref.gsnr_db)


# --- Hard gate ------------------------------------------------------------------

def test_mean_gsnr_matches(sim_results, gnpy_reference):
    delta = abs(sim_results.gsnr_mean - gnpy_reference.gsnr_mean)
    assert delta <= GSNR_MEAN_TOL, (
        f"mean GSNR sim={sim_results.gsnr_mean:.4f} dB vs "
        f"GNPy={gnpy_reference.gsnr_mean:.4f} dB, |Δ|={delta:.4f} > {GSNR_MEAN_TOL} dB"
    )


def test_per_channel_gsnr_matches(sim_results, gnpy_reference):
    ref_at_sim = _interp_gnpy_to_sim(sim_results, gnpy_reference)
    resid = np.abs(sim_results.gsnr_db - ref_at_sim)
    max_resid = float(resid.max())
    worst = int(np.argmax(resid))
    assert max_resid <= GSNR_CH_TOL, (
        f"worst per-channel GSNR mismatch {max_resid:.4f} dB at "
        f"{sim_results.freq_hz[worst] / 1e12:.5f} THz "
        f"(sim={sim_results.gsnr_db[worst]:.4f}, GNPy≈{ref_at_sim[worst]:.4f}) "
        f"> {GSNR_CH_TOL} dB"
    )


def test_mean_osnr_ase_matches(sim_results, gnpy_reference):
    delta = abs(sim_results.osnr_mean - gnpy_reference.osnr_ase_mean)
    assert delta <= OSNR_MEAN_TOL, (
        f"mean OSNR-ASE sim={sim_results.osnr_mean:.4f} dB vs "
        f"GNPy={gnpy_reference.osnr_ase_mean:.4f} dB, |Δ|={delta:.4f} > {OSNR_MEAN_TOL} dB"
    )


# --- Every demand set up and feasible -------------------------------------------

def test_every_demand_is_set_up_and_feasible(transmission_run, sim_results):
    from harness.scenarios import demand_count

    n = demand_count(os.path.join(os.path.dirname(__file__), "transmission", "config.xml"))
    assert transmission_run.controller["successfulDemands"] == n
    lp = transmission_run.qot_lightpaths
    last = lp[lp["active_count"] == lp["active_count"].max()]
    assert len(last) == 2 * n
    assert (last["feasible"].astype(str).str.lower() == "true").all()


# --- Informational report (always passes) ---------------------------------------

def test_report_metrics(sim_results, gnpy_reference, transmission_run):
    s, r = sim_results, gnpy_reference
    ref_at_sim = _interp_gnpy_to_sim(s, r)
    max_ch_resid = float(np.abs(s.gsnr_db - ref_at_sim).max())

    def row(name, sim_v, ref_v, tol, unit=""):
        d = sim_v - ref_v
        flag = "ok" if abs(d) <= tol else "OUT"
        return f"  {name:<26} {sim_v:>12.4f} {ref_v:>12.4f} {d:>+10.4f}  {flag:<4} {unit}"

    lines = [
        "GNPy vs OMNeT++ QoT validation -- TestGnpyTransmissionExample",
        "=" * 72,
        f"GNPy version : {r.version}",
        f"GNPy command : {r.command}",
        f"Sim source   : {transmission_run.qot_dir}",
        f"Channels     : sim {len(s.freq_hz)}  |  GNPy {len(r.freq_hz)}"
        f"   (grids offset ~25 GHz; per-channel GSNR compared by interpolation)",
        "",
        f"  {'metric':<26} {'simulator':>12} {'GNPy':>12} {'delta':>10}  {'':4}",
        "-" * 72,
        "  [HARD GATE]",
        row("GSNR mean (signal bw)", s.gsnr_mean, r.gsnr_mean, GSNR_MEAN_TOL, "dB"),
        f"  {'GSNR per-channel max|Δ|':<26} {max_ch_resid:>12.4f} {'-':>12} "
        f"{'-':>10}  {'ok' if max_ch_resid <= GSNR_CH_TOL else 'OUT':<4} dB (tol {GSNR_CH_TOL})",
        row("OSNR-ASE mean (signal bw)", s.osnr_mean, r.osnr_ase_mean, OSNR_MEAN_TOL, "dB"),
        "  [INFORMATIONAL]",
        row("GSNR min", s.gsnr_min, r.gsnr_min, GSNR_CH_TOL, "dB"),
        row("GSNR max", s.gsnr_max, r.gsnr_max, GSNR_CH_TOL, "dB"),
        row("CD", s.cd_ps_nm, r.cd_ps_nm, CD_TOL, "ps/nm"),
        row("PMD", s.pmd_ps, r.pmd_ps, PMD_TOL, "ps"),
        row("EDFA effective gain", s.edfa_gain_db, r.edfa_gain_db, GAIN_TOL, "dB"),
        row("EDFA Delta_P", s.edfa_delta_p_db, r.edfa_delta_p_db, DELTAP_TOL, "dB"),
        "",
        f"  Lightpaths (fwd): {s.n_lightpaths}, all feasible: {s.all_feasible}",
        f"  Lightpath mean GSNR/OSNR: {s.lightpath_gsnr_mean:.4f} / "
        f"{s.lightpath_osnr_mean:.4f} dB",
        "",
    ]
    report = "\n".join(lines)
    print("\n" + report)
    with open(os.path.join(transmission_run.sandbox, "gnpy_validation_report.txt"), "w") as f:
        f.write(report)
