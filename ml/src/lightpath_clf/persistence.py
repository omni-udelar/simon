from __future__ import annotations

import json
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

import numpy as np
from skl2onnx import to_onnx
from skl2onnx.common.data_types import FloatTensorType, StringTensorType
from sklearn.pipeline import Pipeline

from lightpath_clf import paths, package
from lightpath_clf.config import DataConfig

# The ONNX and sklearn probabilities differ by ~1e-7 because of float32.
_TOLERANCE = 1e-4


def save_model(
    pipeline: Pipeline,
    data_cfg: DataConfig,
    metadata: dict[str, Any],
    X_control,
    output_dir: str | Path | None = None,
    run_name: str | None = None,
) -> Path:
    """
    Saves the run as a model package (see `package`) plus its metadata.json.

    If output_dir is None, `models/trained/` under the root of the ML block is used; a
    relative path is anchored to that same root, not to the working directory.
    If run_name is None, one is generated from the timestamp + the name of the model.
    `X_control` are rows used to check that the exported ONNX predicts the same as the
    pipeline. Returns the path to the run's directory.
    """
    if run_name is None:
        ts = datetime.now(tz=timezone.utc).strftime("%Y%m%d_%H%M%S")
        model_name = metadata.get("model_name", "model")
        run_name = f"{ts}_{model_name}"

    base = paths.resolve(output_dir) if output_dir is not None else paths.home() / "models" / "trained"
    run_dir = base / run_name
    run_dir.mkdir(parents=True, exist_ok=True)

    _export_onnx(pipeline, data_cfg, run_dir / package.MODEL_FILE)
    package.write_manifest(
        run_dir,
        features=data_cfg.numeric_features + data_cfg.categorical_features,
        categories=_categories(pipeline, data_cfg),
        output="probabilities",
        source=f"lightpath-clf {run_name}",
    )
    _verify(pipeline, package.Model(run_dir), X_control)

    # do not serialize the test dataframes (only numeric metadata)
    clean_meta = {k: v for k, v in metadata.items() if k not in ("X_test", "y_test")}
    clean_meta["saved_at"] = datetime.now(tz=timezone.utc).isoformat()
    clean_meta["run_name"] = run_name

    (run_dir / "metadata.json").write_text(json.dumps(clean_meta, indent=2, default=str))

    print(f"Model saved to: {run_dir}")
    return run_dir


def _export_onnx(pipeline: Pipeline, data_cfg: DataConfig, destination: Path) -> None:
    # One input per feature, with its name: the convention `package` reads.
    types = [(c, FloatTensorType([None, 1])) for c in data_cfg.numeric_features]
    types += [(c, StringTensorType([None, 1])) for c in data_cfg.categorical_features]
    # zipmap=False: the "probabilities" output stays a [N, 2] tensor, not a list of dicts.
    model = to_onnx(pipeline, initial_types=types, options={id(pipeline): {"zipmap": False}})
    destination.write_bytes(model.SerializeToString())


def _categories(pipeline: Pipeline, data_cfg: DataConfig) -> dict[str, list[str]]:
    if not data_cfg.categorical_features:
        return {}
    encoder = pipeline.named_steps["preprocessor"].named_transformers_["cat"].named_steps["encoder"]
    return {
        column: [str(v) for v in seen]
        for column, seen in zip(data_cfg.categorical_features, encoder.categories_)
    }


def _verify(pipeline: Pipeline, model: package.Model, X) -> None:
    difference = np.abs(model.predict_proba(X)[:, 1] - pipeline.predict_proba(X)[:, 1]).max()
    if difference > _TOLERANCE:
        raise RuntimeError(
            f"The exported ONNX does not match the pipeline: they differ by up to {difference:.2e} "
            f"in the probability. Check that every step has a converter in skl2onnx."
        )
