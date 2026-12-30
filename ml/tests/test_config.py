import pytest
from lightpath_clf.config import load_config, apply_overrides


def test_load_logreg():
    cfg = load_config("configs/omnet_logreg.yml")
    assert cfg.model.name == "logreg"
    assert cfg.data.target_column == "feasible"
    assert cfg.seed == 42
    assert "length_km" in cfg.data.numeric_features


def test_load_svm():
    cfg = load_config("configs/omnet_svm.yml")
    assert cfg.model.name == "svm"
    assert cfg.model.params["kernel"] == "rbf"


def test_apply_overrides():
    cfg = load_config("configs/omnet_svm.yml")
    cfg2 = apply_overrides(cfg, {"model.params.C": 99.0, "training.cv_folds": 3})
    assert cfg2.model.params["C"] == 99.0
    assert cfg2.training.cv_folds == 3
    assert cfg.model.params["C"] == 1.0  # original not modified


def test_missing_config_raises():
    with pytest.raises(FileNotFoundError):
        load_config("configs/nonexistent.yml")
