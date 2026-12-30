"""GNPy-vs-simulator QoT validation for TestGnpyRoadmExample.

The span of TestGnpyTransmissionExample between two ROADMs, in gain mode, so the
comparison isolates the ROADM mapping: add and drop path types, per-channel
equalization (target_pch_out_db) and the add/drop OSNR penalty (add_drop_osnr).

The simulator applies the add/drop penalty at the receiver, as GNPy does, so it shows
in the lightpath result and not in the per-element rows. The gate therefore compares
the lightpath-level means against GNPy's receiver.

The hard gate runs in gain mode, so the power-mode design (QoTEngine::computePowerModeGains)
stays out of it. PowerMode is checked separately with a looser tolerance: its fixed
delta_P and gain_flatmax cap differ from GNPy around ROADMs (see the scenario's ini).
"""

from __future__ import annotations

# Hard gate (dB). The engine matches GNPy to <0.005 dB in practice.
GSNR_MEAN_TOL = 0.1
OSNR_MEAN_TOL = 0.1


def test_lightpath_gsnr_matches(roadm_sim_results, roadm_gnpy_reference):
    sim, ref = roadm_sim_results.lightpath_gsnr_mean, roadm_gnpy_reference.gsnr_mean
    assert abs(sim - ref) <= GSNR_MEAN_TOL, (
        f"lightpath GSNR sim={sim:.4f} dB vs GNPy={ref:.4f} dB, |Δ|={abs(sim - ref):.4f} > {GSNR_MEAN_TOL} dB"
    )


def test_lightpath_osnr_matches(roadm_sim_results, roadm_gnpy_reference):
    sim, ref = roadm_sim_results.lightpath_osnr_mean, roadm_gnpy_reference.osnr_ase_mean
    assert abs(sim - ref) <= OSNR_MEAN_TOL, (
        f"lightpath OSNR sim={sim:.4f} dB vs GNPy={ref:.4f} dB, |Δ|={abs(sim - ref):.4f} > {OSNR_MEAN_TOL} dB"
    )


# PowerMode: the simulator lands ~0.4 dB below GNPy (TestGnpyRoadmExample/omnetpp.ini)
POWER_MODE_GSNR_TOL = 0.5


def test_power_mode_lightpath_gsnr_is_close(roadm_power_sim_results, roadm_power_gnpy_reference):
    sim, ref = roadm_power_sim_results.lightpath_gsnr_mean, roadm_power_gnpy_reference.gsnr_mean
    assert abs(sim - ref) <= POWER_MODE_GSNR_TOL, (
        f"power-mode lightpath GSNR sim={sim:.4f} dB vs GNPy={ref:.4f} dB, "
        f"|Δ|={abs(sim - ref):.4f} > {POWER_MODE_GSNR_TOL} dB"
    )
