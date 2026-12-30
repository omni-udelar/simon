from __future__ import annotations

from sklearn.compose import ColumnTransformer
from sklearn.impute import SimpleImputer
from sklearn.pipeline import Pipeline
from sklearn.preprocessing import OneHotEncoder, StandardScaler

from lightpath_clf.config import DataConfig


def build_preprocessor(cfg: DataConfig) -> ColumnTransformer:
    """
    Builds the feature preprocessor.

    Numeric: median imputation + standardization (zero-mean, unit-std).
    Categorical: one-hot encoding. No imputer: skl2onnx cannot export it with NaN as the
    missing value, and the simulator always sends the modulation.
    """
    transformers = []
    if cfg.numeric_features:
        numeric_pipe = Pipeline([
            ("imputer", SimpleImputer(strategy="median")),
            ("scaler", StandardScaler()),
        ])
        transformers.append(("num", numeric_pipe, cfg.numeric_features))
    if cfg.categorical_features:
        categorical_pipe = Pipeline([
            ("encoder", OneHotEncoder(handle_unknown="ignore", sparse_output=False)),
        ])
        transformers.append(("cat", categorical_pipe, cfg.categorical_features))

    return ColumnTransformer(transformers=transformers, remainder="drop")
