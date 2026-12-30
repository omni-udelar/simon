from __future__ import annotations

import time
from typing import Any

import numpy as np
from sklearn.model_selection import (
    GridSearchCV,
    RandomizedSearchCV,
    StratifiedKFold,
    cross_validate,
    train_test_split,
)
from sklearn.pipeline import Pipeline

from lightpath_clf import contract
from lightpath_clf.config import Config
from lightpath_clf.data import CSVDataSource
from lightpath_clf.models import build_model
from lightpath_clf.preprocessing.pipeline import build_preprocessor

CV_SCORING = ["accuracy", "roc_auc", "f1", "precision", "recall"]


def run_training(cfg: Config) -> tuple[Pipeline, dict[str, Any]]:
    """
    Runs the full training pipeline.

    Returns:
        pipeline: trained Pipeline (preprocessor + model), ready for predict.
        results:  dict with the CV metrics, the test set and metadata.
    """
    # Before training: a model with features the simulator does not send could not be used,
    # and the error would only show up when exporting it.
    contract.validate(cfg.data.numeric_features + cfg.data.categorical_features)
    X, y = CSVDataSource(cfg.data).load()

    X_train, X_test, y_train, y_test = train_test_split(
        X, y,
        test_size=cfg.training.test_size,
        random_state=cfg.seed,
        stratify=y,
    )

    preprocessor = build_preprocessor(cfg.data)
    model = build_model(cfg.model.name, cfg.model.params)

    pipeline = Pipeline([
        ("preprocessor", preprocessor),
        ("model", model),
    ])

    cv = StratifiedKFold(n_splits=cfg.training.cv_folds, shuffle=True, random_state=cfg.seed)

    if cfg.training.search and cfg.model.param_grid:
        pipeline, cv_results = _search_hyperparams(pipeline, X_train, y_train, cfg, cv)
    else:
        cv_results = _cross_validate(pipeline, X_train, y_train, cv)
        t0 = time.perf_counter()
        pipeline.fit(X_train, y_train)
        cv_results["fit_time_s"] = round(time.perf_counter() - t0, 3)

    results = {
        "data_path": cfg.data.path,
        "seed": cfg.seed,
        "model_name": cfg.model.name,
        "model_params": cfg.model.params,
        "n_train": len(X_train),
        "n_test": len(X_test),
        "cv_folds": cfg.training.cv_folds,
        "cv": cv_results,
        "X_test": X_test,
        "y_test": y_test,
    }

    return pipeline, results


def _cross_validate(
    pipeline: Pipeline,
    X_train,
    y_train,
    cv: StratifiedKFold,
) -> dict[str, Any]:
    scores = cross_validate(
        pipeline, X_train, y_train,
        cv=cv,
        scoring=CV_SCORING,
        return_train_score=False,
        n_jobs=-1,
    )
    summary: dict[str, Any] = {}
    for metric in CV_SCORING:
        vals = scores[f"test_{metric}"]
        summary[metric] = {
            "mean": round(float(np.mean(vals)), 4),
            "std": round(float(np.std(vals)), 4),
            "folds": [round(float(v), 4) for v in vals],
        }
    return summary


def _search_hyperparams(
    pipeline: Pipeline,
    X_train,
    y_train,
    cfg: Config,
    cv: StratifiedKFold,
) -> tuple[Pipeline, dict[str, Any]]:
    SearchClass = GridSearchCV if cfg.training.search_type == "grid" else RandomizedSearchCV

    kwargs: dict[str, Any] = dict(
        estimator=pipeline,
        param_grid=cfg.model.param_grid,
        cv=cv,
        scoring="roc_auc",
        refit=True,
        n_jobs=-1,
        verbose=1,
    )
    if cfg.training.search_type == "random":
        kwargs["n_iter"] = 20
        kwargs["random_state"] = cfg.seed
        del kwargs["param_grid"]
        kwargs["param_distributions"] = cfg.model.param_grid

    searcher = SearchClass(**kwargs)
    t0 = time.perf_counter()
    searcher.fit(X_train, y_train)

    best_pipeline: Pipeline = searcher.best_estimator_
    cv_results = {
        "search_type": cfg.training.search_type,
        "best_params": searcher.best_params_,
        "best_roc_auc": round(float(searcher.best_score_), 4),
        "fit_time_s": round(time.perf_counter() - t0, 3),
    }
    return best_pipeline, cv_results
