"""
Inference adapter: serves one or several model packages to the simulator.

It fulfills the `MLBridge` contract: `load()` once when the simulation is initialized, and
`predict()`, `predict_model()` or `predict_all()` for each candidate the RSA evaluates.
It can load one or several models (separated by ';' or ',') for shadow evaluation (shadow mode).
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import Any

from lightpath_clf import contract
from lightpath_clf.package import Model

_model: Model | None = None
_models: dict[str, Model] = {}
_already_warned: set[str] = set()


def _warn(key: str, message: str) -> None:
    """
    Warns only once per cause, on stderr: the simulator runs with Cmdenv in express mode,
    which does not print the EV output, and stderr is all the user is sure to see.
    """
    if key in _already_warned:
        return
    _already_warned.add(key)
    print(f"[surrogate] WARNING: {message}", file=sys.stderr, flush=True)


def _model_key(text: str, model: Model) -> str:
    lowered = text.lower()
    if "logreg" in lowered or "logistic" in lowered:
        return "logreg"
    if "svm" in lowered:
        return "svm"
    source_lower = getattr(model, "source", "").lower()
    if "logreg" in source_lower:
        return "logreg"
    if "svm" in source_lower:
        return "svm"
    return text


def load(model_path: str) -> None:
    """
    Opens one or several model packages in `model_path`.
    Takes a single path or several separated by ';' or ','.
    Example: 'logreg=ml/models/...;svm=ml/models/...' or 'path1;path2'
    """
    global _model, _models
    _already_warned.clear()
    _models.clear()
    _model = None

    parts = [p.strip() for p in model_path.replace(",", ";").split(";") if p.strip()]
    if not parts:
        raise RuntimeError("load() got an empty model path.")

    for part in parts:
        if "=" in part:
            alias, path = part.split("=", 1)
            alias = alias.strip().lower()
            m = Model(path.strip())
            _models[alias] = m
            print(f"[surrogate] model '{alias}' ({m.source}) loaded from {path.strip()}", file=sys.stderr)
        else:
            m = Model(part)
            alias = _model_key(part, m)
            _models[alias] = m
            print(f"[surrogate] model '{alias}' ({m.source}) loaded from {part}", file=sys.stderr)

    # Choose the default model for predict()
    if "svm" in _models:
        _model = _models["svm"]
    elif "logreg" in _models:
        _model = _models["logreg"]
    elif _models:
        _model = next(iter(_models.values()))

    print(f"[surrogate] Models available: {list(_models.keys())}", file=sys.stderr, flush=True)


def predict(features: dict[str, Any]) -> float:
    """Probability from the default model, in [0, 1]."""
    if _model is None:
        raise RuntimeError("predict() without load(): set *.controller.mlModelPath in the .ini.")
    return _validate_and_predict(_model, features)


def predict_model(features: dict[str, Any], model_name: str) -> float:
    """Probability from a specific model ('logreg' or 'svm'), in [0, 1]."""
    key = model_name.strip().lower()
    if key not in _models:
        if len(_models) == 1:
            return _validate_and_predict(next(iter(_models.values())), features)
        raise KeyError(f"Model '{model_name}' not loaded. Available models: {list(_models.keys())}")
    return _validate_and_predict(_models[key], features)


def predict_all(features: dict[str, Any]) -> dict[str, float]:
    """Returns the probabilities predicted by all the loaded models."""
    return {name: _validate_and_predict(m, features) for name, m in _models.items()}


def _validate_and_predict(model: Model, features: dict[str, Any]) -> float:
    for column, seen in model.categories.items():
        value = features.get(column)
        if value not in seen:
            _warn(f"cat:{column}:{value}",
                  f"'{value}' was not in the training data for '{column}' "
                  f"(seen: {seen}); the prediction is not reliable.")

    for column in model.features:
        bounds = contract.FEATURES[column].bounds
        if bounds is not None and not bounds[0] <= float(features[column]) <= bounds[1]:
            _warn(f"range:{column}",
                  f"{column}={features[column]} outside {list(bounds)}: "
                  f"{contract.FEATURES[column].description}.")

    return model.probability(features)
