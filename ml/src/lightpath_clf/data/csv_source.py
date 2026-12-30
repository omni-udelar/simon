from __future__ import annotations

from pathlib import Path

import pandas as pd

from lightpath_clf.config import DataConfig
from lightpath_clf.data.base import DataSource


class CSVDataSource(DataSource):
    """Loads a CSV with features and a target column."""

    def __init__(self, cfg: DataConfig) -> None:
        self._cfg = cfg

    def load(self) -> tuple[pd.DataFrame, pd.Series]:
        path = Path(self._cfg.path)
        if not path.exists():
            raise FileNotFoundError(f"Dataset not found: {path}")

        df = pd.read_csv(path)

        self._validate(df)

        feature_cols = self._cfg.numeric_features + self._cfg.categorical_features
        X = df[feature_cols].copy()
        y = df[self._cfg.target_column].copy()

        return X, y

    def _validate(self, df: pd.DataFrame) -> None:
        target = self._cfg.target_column
        if target not in df.columns:
            raise ValueError(f"Target column '{target}' not found in the CSV.")

        unique = set(df[target].dropna().unique())
        if not unique.issubset({0, 1}):
            raise ValueError(
                f"Target '{target}' must be binary (0/1). Values found: {unique}"
            )

        all_features = self._cfg.numeric_features + self._cfg.categorical_features
        missing = [f for f in all_features if f not in df.columns]
        if missing:
            raise ValueError(f"Features declared in the config but missing in the CSV: {missing}")
