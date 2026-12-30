"""
The model package: the format in which any model reaches the simulator.

    <package>/
      model.onnx    the model, with its preprocessing inside
      model.json    the manifest

It does not matter what it was trained with (sklearn, XGBoost, PyTorch...): it runs on
onnxruntime. This module does not import sklearn, so the simulator does not load it either.

model.json:
    format_version   1
    features         those the model uses, in order; a subset of contract.FEATURES
    categories       {feature: [values seen in training]}, one per string feature
    output           name of the graph output that gives the probability
    source           where it came from, free text

Graph inputs, in either of two conventions:
  - one per feature, with its name and shape [N, 1] (what skl2onnx exports);
  - a single one, [N, k], with the features in the order of the manifest (the usual one when
    exporting from PyTorch or XGBoost). There each categorical goes as the index of its
    value in `categories`, and a value not seen as -1.
Output: [N, 2] with p(feasible) in column 1, or [N] / [N, 1] with p(feasible).
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Mapping

import numpy as np
import onnxruntime as ort

from lightpath_clf import contract

VERSION = 1
MODEL_FILE = "model.onnx"
MANIFEST_FILE = "model.json"

_DTYPES = {
    "tensor(float)": np.float32,
    "tensor(double)": np.float64,
    "tensor(int64)": np.int64,
    "tensor(int32)": np.int32,
    "tensor(string)": object,
}


def write_manifest(
    directory: Path,
    features: list[str],
    categories: dict[str, list[str]],
    output: str,
    source: str,
) -> None:
    contract.validate(features)
    manifest = {
        "format_version": VERSION,
        "features": features,
        "categories": categories,
        "output": output,
        "source": source,
    }
    (Path(directory) / MANIFEST_FILE).write_text(json.dumps(manifest, indent=2, ensure_ascii=False))


class Model:
    """
    An open package. Everything that can be checked is checked when opening it, including a
    test prediction: in the simulator, an error in each query does not stop the run, it
    declares the candidate infeasible.
    """

    def __init__(self, directory: str | Path):
        self.directory = Path(directory)
        path = self.directory / MANIFEST_FILE
        if not path.is_file():
            raise FileNotFoundError(f"{self.directory} is not a model package: {MANIFEST_FILE} is missing")

        m = json.loads(path.read_text())
        if m.get("format_version") != VERSION:
            raise ValueError(f"{path}: format_version {m.get('format_version')!r}, expected {VERSION}")

        self.features: list[str] = list(m["features"])
        contract.validate(self.features)
        self.categories: dict[str, list[str]] = {c: list(v) for c, v in m.get("categories", {}).items()}
        without_vocabulary = [
            f for f in self.features
            if contract.FEATURES[f].kind == "string" and f not in self.categories
        ]
        if without_vocabulary:
            raise ValueError(f"{path}: features {without_vocabulary} are missing in 'categories'")
        self.source: str = m.get("source", self.directory.name)

        self._session = ort.InferenceSession(str(self.directory / MODEL_FILE), providers=["CPUExecutionProvider"])
        self._output = m["output"]
        outputs = [o.name for o in self._session.get_outputs()]
        if self._output not in outputs:
            raise ValueError(f"The graph has no output '{self._output}'; it has {outputs}")

        inputs = self._session.get_inputs()
        names = [e.name for e in inputs]
        if sorted(names) == sorted(self.features):
            self._matrix = None
            self._dtypes = {e.name: _DTYPES[e.type] for e in inputs}
        elif len(inputs) == 1:
            width = inputs[0].shape[-1]
            if isinstance(width, int) and width != len(self.features):
                raise ValueError(
                    f"Input '{names[0]}' has {width} columns and the manifest "
                    f"declares {len(self.features)} features"
                )
            self._matrix = (names[0], _DTYPES[inputs[0].type])
            self._indices = {c: {v: i for i, v in enumerate(vals)} for c, vals in self.categories.items()}
        else:
            raise ValueError(f"The graph inputs {names} do not match the features {self.features}")

        probe = {f: self.categories[f][0] if f in self.categories else 0 for f in self.features}
        p = self.probability(probe)
        if not 0.0 <= p <= 1.0:
            raise ValueError(f"Output '{self._output}' gave {p}, which is not a probability")

    def probability(self, features: Mapping[str, Any]) -> float:
        """p(feasible) for a candidate, from the dict the simulator sends."""
        return float(self._run({f: [features[f]] for f in self.features})[0])

    def predict_proba(self, X) -> np.ndarray:
        """For a DataFrame, in sklearn's form: [[p(0), p(1)], ...]."""
        p = self._run({f: X[f] for f in self.features})
        return np.column_stack([1.0 - p, p])

    def _run(self, columns: dict[str, Any]) -> np.ndarray:
        if self._matrix is None:
            feeds = {f: np.asarray(v, dtype=self._dtypes[f]).reshape(-1, 1) for f, v in columns.items()}
        else:
            name, dtype = self._matrix
            feeds = {name: np.column_stack([self._numeric(f, v) for f, v in columns.items()]).astype(dtype)}
        output = np.asarray(self._session.run([self._output], feeds)[0])
        return output[:, 1] if output.ndim == 2 and output.shape[1] == 2 else output.reshape(-1)

    def _numeric(self, feature: str, values) -> np.ndarray:
        if feature not in self._indices:
            return np.asarray(values, dtype=np.float64)
        index = self._indices[feature]
        return np.array([index.get(v, -1) for v in values], dtype=np.float64)
