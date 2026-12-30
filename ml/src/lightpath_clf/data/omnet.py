"""
Conversion of the OMNeT++ simulator's runs to the flat CSV this package reads.

The simulator writes six files per run (`MLDataLogger::finish()`), but only two are used
here:

    requests_and_globals.csv   one row per ATTEMPT of the fallback loop
    link_occ.npy               (N, L) float32, spectral occupancy per link

`link_gsnr`/`link_ase`/`link_nli` come from GNPy and do not exist if the model replaces it
in inference, so they are not used as features. `link_ids.txt` would only be needed to
project the matrices onto the route, which the simulator does not emit yet.

Unknown columns are carried along untouched: `CSVDataSource` ignores what the YAML does not
declare, so they serve as diagnostics (margin, GSNR of the lightpath, threshold).
"""

from __future__ import annotations

from pathlib import Path
from typing import Iterable

import numpy as np
import pandas as pd

from lightpath_clf import contract

REQUESTS_CSV = "requests_and_globals.csv"
LINK_OCC_NPY = "link_occ.npy"

# Simulator column -> our column.
RENAME = {
    "gnpy_label": "feasible",
    "req_path_length_km": "length_km",
    "req_path_hops": "hops",
    "req_rate_gbps": "rate_gbps",
    "req_num_slots": "num_slots",
    "req_start_slot": "start_slot",
    "req_modulation": "modulation_format",
    "total_slots_used": "slots_used_net",
}

# Names the launch power may come under. The simulator does not emit it yet; when it does,
# add its real name here or pass --power-column.
POWER_CANDIDATES = (
    "launch_power_dbm",
    "req_launch_power_dbm",
    "req_tx_power_dbm",
    "tx_power_dbm",
)

# Exact copy of active_lightpaths (`// Simplification` in MLDataLogger.cc).
DROP = ("feasible_count",)

# global_min_gsnr starts at this value and is only updated if there are active lightpaths.
GLOBAL_MIN_GSNR_SENTINEL = 99.0

FEATURES = list(contract.FEATURES)
TARGET = "feasible"


def convert_run(
    run_dir: str | Path,
    *,
    power_column: str | None = None,
    power_dbm: float | None = None,
) -> pd.DataFrame:
    """
    Converts a run to a DataFrame with the schema of configs/omnet.yml.

    power_column: name of the power column in the simulator's CSV.
                  If omitted, the names in POWER_CANDIDATES are searched.
    power_dbm:    constant value to use if the CSV does not have the power. It is a
                  workaround until the simulator emits it; the value comes from the
                  scenario's .ini and stops being valid once the power varies within a run.
    """
    run_dir = Path(run_dir)
    csv_path = run_dir / REQUESTS_CSV
    occ_path = run_dir / LINK_OCC_NPY

    if not csv_path.exists():
        raise FileNotFoundError(f"{REQUESTS_CSV} not found in: {run_dir}")
    if not occ_path.exists():
        raise FileNotFoundError(f"{LINK_OCC_NPY} not found in: {run_dir}")

    df = pd.read_csv(csv_path)

    missing = [c for c in RENAME if c not in df.columns]
    if missing:
        raise ValueError(f"Simulator columns missing in {csv_path}: {missing}")

    occ = np.load(occ_path)
    if occ.ndim != 2:
        raise ValueError(f"{occ_path} should be (N, L); its shape is {occ.shape}")
    if occ.shape[0] != len(df):
        raise ValueError(
            f"Misaligned: {csv_path} has {len(df)} rows and {occ_path} has "
            f"{occ.shape[0]}. They belong to different runs."
        )

    out = df.drop(columns=[c for c in DROP if c in df.columns]).rename(columns=RENAME)

    # Occupancy of the most loaded link. The mean is NOT used: with NUM_SPECTRAL_SLOTS equal
    # for every link and L fixed, mean(link_occ) is slots_used_net / (344·L).
    out["occ_max_net"] = occ.max(axis=1)

    out["launch_power_dbm"] = _launch_power(df, power_column, power_dbm, csv_path)

    if "global_min_gsnr" in out.columns:
        out["global_min_gsnr"] = out["global_min_gsnr"].mask(
            np.isclose(out["global_min_gsnr"], GLOBAL_MIN_GSNR_SENTINEL)
        )

    labels = set(out[TARGET].dropna().unique())
    if not labels.issubset({0, 1}):
        raise ValueError(f"'{TARGET}' must be binary in {csv_path}. Found: {labels}")

    return out[_column_order(out)]


def convert(
    run_dirs: Iterable[str | Path],
    *,
    power_column: str | None = None,
    power_dbm: float | None = None,
) -> pd.DataFrame:
    """
    Converts and concatenates several runs.

    The rows keep no mark of their origin: the resulting CSV does not tell which run each one
    came from. That is enough while training uses a single one.
    """
    run_dirs = list(run_dirs)
    if not run_dirs:
        raise ValueError("No run was given.")
    return pd.concat(
        (convert_run(d, power_column=power_column, power_dbm=power_dbm) for d in run_dirs),
        ignore_index=True,
    )


def _launch_power(
    df: pd.DataFrame,
    power_column: str | None,
    power_dbm: float | None,
    csv_path: Path,
) -> pd.Series:
    if power_column is not None:
        if power_column not in df.columns:
            raise ValueError(f"Power column '{power_column}' missing in {csv_path}")
        return df[power_column]

    for candidate in POWER_CANDIDATES:
        if candidate in df.columns:
            return df[candidate]

    if power_dbm is not None:
        return pd.Series(float(power_dbm), index=df.index)

    raise ValueError(
        f"{csv_path} does not have the launch power (tried {list(POWER_CANDIDATES)}).\n"
        "Without it CSVDataSource._validate fails. Options: pass --power-column with the "
        "real name, or --power-dbm with the value in the scenario's .ini."
    )


def _column_order(df: pd.DataFrame) -> list[str]:
    """Features, target, and the rest as diagnostics."""
    head = [*FEATURES, TARGET]
    return head + [c for c in df.columns if c not in head]
