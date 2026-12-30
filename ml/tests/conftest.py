"""
Sets the cwd to the root of the ML block, so the tests can use relative paths such as
"configs/omnet_logreg.yml" from any directory. `test_paths.py` overrides this fixture
because the cwd is exactly what it tests.

The tests do not depend on a simulator dataset: `dataset/` is not versioned, and exists
only after a run and an `import-omnet`. Each session builds a temporary workspace with a
synthetic dataset and points `LIGHTPATH_CLF_HOME` at it, so the datasets, models and
reports of the tests never touch the block.
"""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from lightpath_clf import paths
from lightpath_clf.data.omnet import FEATURES, TARGET

ML_HOME = Path(__file__).resolve().parent.parent

# Approximate reach per format, in km: it sets the feasibility boundary.
_REACH_KM = {"BPSK": 4000.0, "QPSK": 2500.0, "8QAM": 1500.0, "16QAM": 800.0}
_SLOTS = {100.0: 3, 200.0: 4, 300.0: 6, 400.0: 8}


def synthetic_dataset(n: int = 400, seed: int = 0) -> pd.DataFrame:
    """
    Rows with the columns `import-omnet` produces. The label follows a simple physical
    rule (length against the reach of the format, shortened by the occupancy) with noise,
    so the models have something learnable but not trivial.
    """
    rng = np.random.default_rng(seed)
    mod = rng.choice(list(_REACH_KM), n)
    rate = rng.choice(list(_SLOTS), n)
    hops = rng.integers(1, 8, n)
    length = hops * rng.uniform(80.0, 500.0, n)
    occ = rng.uniform(0.0, 1.0, n)
    reach = np.array([_REACH_KM[m] for m in mod]) * (1.0 - 0.2 * occ)
    feasible = (length + rng.normal(0.0, 150.0, n) < reach).astype(int)

    df = pd.DataFrame({
        "length_km": length,
        "hops": hops,
        "rate_gbps": rate,
        "num_slots": [_SLOTS[r] for r in rate],
        "start_slot": rng.integers(0, 300, n),
        "launch_power_dbm": rng.uniform(-2.0, 3.0, n),
        "occ_max_net": occ,
        "slots_used_net": (occ * 344 * rng.uniform(1.0, 10.0, n)).astype(int),
        "modulation_format": mod,
        TARGET: feasible,
    })
    return df[[*FEATURES, TARGET]]


@pytest.fixture(scope="session", autouse=True)
def workspace(tmp_path_factory):
    """
    A disposable LIGHTPATH_CLF_HOME with a version of the synthetic dataset. It overrides
    the environment's, so the tests read no real data. It is session-scoped because the
    module fixtures (`logreg` in test_package.py) already load configs.
    """
    home = tmp_path_factory.mktemp("lightpath_clf_home")
    csv = home / paths.DATASETS / "synthetic" / paths.DATASET_CSV
    csv.parent.mkdir(parents=True)
    synthetic_dataset().to_csv(csv, index=False)
    with pytest.MonkeyPatch.context() as mp:
        mp.setenv(paths.ENV_HOME, str(home))
        yield home


@pytest.fixture(autouse=True)
def _cwd_at_root(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.chdir(ML_HOME)
