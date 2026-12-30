import pandas as pd
import pytest
from lightpath_clf.config import load_config
from lightpath_clf.data import CSVDataSource


def test_load_returns_correct_shapes():
    cfg = load_config("configs/omnet_logreg.yml")
    X, y = CSVDataSource(cfg.data).load()
    assert X.shape[0] == y.shape[0]
    assert X.shape[1] == len(cfg.data.numeric_features) + len(cfg.data.categorical_features)


def test_target_is_binary():
    cfg = load_config("configs/omnet_logreg.yml")
    _, y = CSVDataSource(cfg.data).load()
    assert set(y.unique()).issubset({0, 1})


def test_missing_file_raises():
    cfg = load_config("configs/omnet_logreg.yml")
    cfg.data.path = "data/nonexistent.csv"
    with pytest.raises(FileNotFoundError):
        CSVDataSource(cfg.data).load()


def test_missing_feature_raises(tmp_path):
    cfg = load_config("configs/omnet_logreg.yml")
    # CSV without the length_km column
    bad_csv = tmp_path / "bad.csv"
    bad_csv.write_text("nonexistent_column,feasible\n5,1\n10,0\n")
    cfg.data.path = str(bad_csv)
    with pytest.raises(ValueError, match="missing in the CSV"):
        CSVDataSource(cfg.data).load()
