from __future__ import annotations

from abc import ABC, abstractmethod

import pandas as pd


class DataSource(ABC):
    """Interface every data source must implement."""

    @abstractmethod
    def load(self) -> tuple[pd.DataFrame, pd.Series]:
        """Returns (X, y): features and vector of binary labels (0/1)."""
