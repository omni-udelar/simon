import numpy as np
import pandas as pd
import pytest

from lightpath_clf.config import load_config, apply_overrides
from lightpath_clf.data import CSVDataSource
from lightpath_clf.data.omnet import FEATURES, TARGET, convert, convert_run

N = 6


def make_run(tmp_path, name="run_1", *, power=True, n_links=4, extra=None, occ=None):
    """Builds a fake ml_dataset/ with the real header MLDataLogger::finish() writes."""
    d = tmp_path / name / "ml_dataset"
    d.mkdir(parents=True)

    df = pd.DataFrame({
        "sample_id": list(range(N)),
        "gnpy_label": [1, 0, 1, 1, 0, 1],
        "req_src": ["transponder_1"] * N,
        "req_dst": ["transponder_6"] * N,
        "req_rate_gbps": [200.0] * N,
        "req_num_slots": [4, 6, 8, 4, 6, 8],
        "req_start_slot": [0, 4, 10, 0, 4, 10],
        "req_path_hops": [2, 3, 4, 2, 3, 4],
        "req_path_length_km": [80.0, 160.0, 240.0, 320.0, 400.0, 480.0],
        "req_modulation": ["16QAM", "8QAM", "QPSK", "16QAM", "8QAM", "QPSK"],
        "active_lightpaths": [0, 1, 2, 3, 4, 5],
        # the first row has the sentinel: there were no active lightpaths yet
        "global_min_gsnr": [99.0, 15.2, 14.8, 16.1, 13.9, 15.5],
        "total_slots_used": [0, 4, 10, 18, 22, 30],
        "feasible_count": [0, 1, 2, 3, 4, 5],  # copy of active_lightpaths
    })
    if power:
        df["launch_power_dbm"] = 0.0
    if extra:
        for k, v in extra.items():
            df[k] = v
    df.to_csv(d / "requests_and_globals.csv", index=False)

    if occ is None:
        occ = np.arange(N * n_links, dtype=np.float32).reshape(N, n_links) / 100.0
    np.save(d / "link_occ.npy", occ)
    return d


def test_produces_all_the_features(tmp_path):
    out = convert_run(make_run(tmp_path))
    assert not [f for f in FEATURES if f not in out.columns]
    assert TARGET in out.columns
    assert len(out) == N


def test_renames_the_simulator_columns(tmp_path):
    out = convert_run(make_run(tmp_path))
    assert out.length_km.tolist() == [80.0, 160.0, 240.0, 320.0, 400.0, 480.0]
    assert out.hops.tolist() == [2, 3, 4, 2, 3, 4]
    assert out.slots_used_net.tolist() == [0, 4, 10, 18, 22, 30]
    assert out.modulation_format.iloc[0] == "16QAM"
    assert out[TARGET].tolist() == [1, 0, 1, 1, 0, 1]
    # the simulator's names are gone
    assert "gnpy_label" not in out.columns
    assert "req_path_length_km" not in out.columns


def test_occ_max_is_the_maximum_per_row(tmp_path):
    occ = np.array([[0.1, 0.9, 0.2, 0.3]] * N, dtype=np.float32)
    out = convert_run(make_run(tmp_path, occ=occ))
    assert np.allclose(out.occ_max_net, 0.9)


def test_drops_feasible_count(tmp_path):
    """It is an exact copy of active_lightpaths (// Simplification in the .cc)."""
    out = convert_run(make_run(tmp_path))
    assert "feasible_count" not in out.columns
    assert "active_lightpaths" in out.columns  # this one is kept for diagnostics


def test_global_min_gsnr_sentinel_becomes_nan(tmp_path):
    out = convert_run(make_run(tmp_path))
    assert pd.isna(out.global_min_gsnr.iloc[0])       # era 99.0
    assert out.global_min_gsnr.iloc[1] == pytest.approx(15.2)


def test_unknown_columns_are_carried_along(tmp_path):
    """Future diagnostics (margin, GSNR of the lightpath) must pass through untouched."""
    run = make_run(tmp_path, extra={"margin_db": [1.5] * N})
    out = convert_run(run)
    assert out.margin_db.iloc[0] == 1.5
    assert "margin_db" not in FEATURES


def test_missing_power_gives_an_actionable_error(tmp_path):
    run = make_run(tmp_path, power=False)
    with pytest.raises(ValueError, match="launch power"):
        convert_run(run)


def test_constant_power_as_a_workaround(tmp_path):
    out = convert_run(make_run(tmp_path, power=False), power_dbm=-2.5)
    assert (out.launch_power_dbm == -2.5).all()


def test_explicit_power_column(tmp_path):
    run = make_run(tmp_path, power=False, extra={"req_tx_power_dbm": [3.0] * N})
    assert (convert_run(run).launch_power_dbm == 3.0).all()


def test_misaligned_csv_and_npy(tmp_path):
    run = make_run(tmp_path, occ=np.zeros((N + 1, 4), dtype=np.float32))
    with pytest.raises(ValueError, match="Misaligned"):
        convert_run(run)


def test_missing_npy(tmp_path):
    run = make_run(tmp_path)
    (run / "link_occ.npy").unlink()
    with pytest.raises(FileNotFoundError, match="link_occ.npy"):
        convert_run(run)


def test_concatenates_several_runs(tmp_path):
    runs = [make_run(tmp_path, name=f"seed_{i}") for i in (1, 2, 3)]
    out = convert(runs)
    assert len(out) == 3 * N


def test_the_module_loads_the_converted_csv(tmp_path):
    """The whole contract: what comes out of the converter goes in through configs/omnet.yml."""
    csv = tmp_path / "omnet.csv"
    convert([make_run(tmp_path, name="r1"), make_run(tmp_path, name="r2")]).to_csv(csv, index=False)

    cfg = apply_overrides(load_config("configs/omnet_svm.yml"), {"data.path": str(csv)})
    X, y = CSVDataSource(cfg.data).load()

    assert X.shape == (2 * N, len(FEATURES))
    assert list(X.columns) == cfg.data.numeric_features + cfg.data.categorical_features
    assert set(y.unique()).issubset({0, 1})
    # the diagnostic columns travel in the CSV but do not reach the model
    assert "global_min_gsnr" not in X.columns
    assert "sample_id" not in X.columns
