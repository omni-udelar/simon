import pytest
from lightpath_clf.config import load_config
from lightpath_clf.training.trainer import run_training


@pytest.mark.parametrize("config_path", [
    "configs/omnet_logreg.yml",
    "configs/omnet_svm.yml",
])
def test_train_end_to_end(config_path):
    cfg = load_config(config_path)
    pipeline, results = run_training(cfg)

    assert hasattr(pipeline, "predict")
    assert hasattr(pipeline, "predict_proba")
    assert results["n_train"] > 0
    assert results["n_test"] > 0

    cv = results["cv"]
    assert cv["roc_auc"]["mean"] > 0.80, "ROC-AUC unexpectedly low"
    assert cv["accuracy"]["mean"] > 0.80


def test_train_produces_correct_split_size():
    cfg = load_config("configs/omnet_logreg.yml")
    _, results = run_training(cfg)
    total = results["n_train"] + results["n_test"]
    expected_test = round(total * cfg.training.test_size)
    assert abs(results["n_test"] - expected_test) <= 1


def test_predictions_are_binary():
    import numpy as np
    cfg = load_config("configs/omnet_logreg.yml")
    pipeline, results = run_training(cfg)
    preds = pipeline.predict(results["X_test"])
    assert set(np.unique(preds)).issubset({0, 1})
