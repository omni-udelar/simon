import pytest
from lightpath_clf.models import build_model, REGISTRY


def test_registered_models():
    assert "logreg" in REGISTRY
    assert "svm" in REGISTRY


def test_build_logreg():
    model = build_model("logreg", {"C": 1.0, "max_iter": 500, "class_weight": "balanced", "solver": "lbfgs"})
    assert hasattr(model, "fit")
    assert hasattr(model, "predict")
    assert hasattr(model, "predict_proba")


def test_build_svm():
    model = build_model("svm", {"C": 1.0, "kernel": "rbf", "gamma": "scale", "class_weight": "balanced"})
    assert hasattr(model, "fit")
    assert hasattr(model, "predict_proba")


def test_unknown_model_raises():
    with pytest.raises(ValueError, match="not registered"):
        build_model("xgboost", {})
