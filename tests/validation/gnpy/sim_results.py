"""Parse the OMNeT++ TestGnpyTransmissionExample QoT export into a compact result.

Consumes the two CSVs written by ``GnpyModule`` (``src/gnpy/GnpyModule.cc``):

* ``qot_history_<cfg>.csv``          -- per-element, per-channel snapshots.
* ``qot_lightpath_history_<cfg>.csv`` -- per-lightpath end-to-end GSNR/OSNR.

Only the fully-loaded forward snapshot is used: ``active_count == max`` (76 fwd +
76 rev = 152) and ``lp_direction == 0`` (transponderA -> transponderB). Element
order per lightpath is ``0 Transceiver -> 1 Fiber -> 2 Edfa -> 3 Transceiver``,
so the destination transceiver rows (order 3) carry the final, tx_osnr-inclusive
per-channel GSNR/OSNR keyed by ``freq_hz``.
"""

from __future__ import annotations

import glob
import os
from dataclasses import dataclass

import numpy as np
import pandas as pd


@dataclass
class SimResults:
    # Per-channel arrays, sorted by ascending frequency.
    freq_hz: np.ndarray
    gsnr_db: np.ndarray
    osnr_db: np.ndarray
    # Aggregate GSNR/OSNR stats over the channel comb.
    gsnr_mean: float
    gsnr_min: float
    gsnr_max: float
    gsnr_std: float
    osnr_mean: float
    # Per-element physical metrics (constant across the comb).
    cd_ps_nm: float
    pmd_ps: float
    edfa_gain_db: float
    edfa_delta_p_db: float
    # Lightpath-level summary.
    n_lightpaths: int
    all_feasible: bool
    lightpath_gsnr_mean: float
    lightpath_osnr_mean: float


def _find_one(qot_dir: str, pattern: str) -> str:
    matches = sorted(glob.glob(os.path.join(qot_dir, pattern)))
    if not matches:
        raise FileNotFoundError(f"no file matching {pattern!r} in {qot_dir}")
    return matches[0]


def load_sim_results(qot_dir: str) -> SimResults:
    """Load and reduce the simulator's QoT export from ``qot_dir``."""
    history = pd.read_csv(_find_one(qot_dir, "qot_history_*.csv"))
    lightpaths = pd.read_csv(_find_one(qot_dir, "qot_lightpath_history_*.csv"))

    # Fully-loaded forward snapshot.
    full = history["active_count"].max()
    snap = history[(history["active_count"] == full) & (history["lp_direction"] == 0)]
    if snap.empty:
        raise ValueError(
            f"no forward rows at active_count=={full} in the history CSV; "
            "was the scenario run to completion?"
        )

    # Destination transceiver = highest element_order (3) among Transceiver rows.
    tx = snap[snap["element_type"] == "Transceiver"]
    dst = tx[tx["element_order"] == tx["element_order"].max()]
    dst = dst.drop_duplicates(subset="freq_hz").sort_values("freq_hz")
    if dst.empty:
        raise ValueError("no destination-transceiver rows found in snapshot")

    freq_hz = dst["freq_hz"].to_numpy(dtype=float)
    gsnr = dst["gsnr_db"].to_numpy(dtype=float)
    osnr = dst["osnr_db"].to_numpy(dtype=float)

    fiber = snap[snap["element_type"] == "Fiber"]
    edfa = snap[snap["element_type"] == "Edfa"]

    lp = lightpaths[
        (lightpaths["active_count"] == lightpaths["active_count"].max())
        & (lightpaths["lp_direction"] == 0)
    ]

    return SimResults(
        freq_hz=freq_hz,
        gsnr_db=gsnr,
        osnr_db=osnr,
        gsnr_mean=float(np.mean(gsnr)),
        gsnr_min=float(np.min(gsnr)),
        gsnr_max=float(np.max(gsnr)),
        gsnr_std=float(np.std(gsnr)),
        osnr_mean=float(np.mean(osnr)),
        cd_ps_nm=float(np.median(fiber["cd_ps_nm"])),
        pmd_ps=float(np.median(fiber["pmd_ps"])),
        edfa_gain_db=float(np.median(edfa["effective_gain_db"])),
        edfa_delta_p_db=float(np.median(edfa["delta_p_db"])),
        n_lightpaths=int(len(lp)),
        all_feasible=bool(lp["feasible"].astype(str).str.lower().eq("true").all()),
        lightpath_gsnr_mean=float(lp["gsnr_db"].mean()),
        lightpath_osnr_mean=float(lp["osnr_db"].mean()),
    )
