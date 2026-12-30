from __future__ import annotations

from typing import Protocol

import numpy as np


class Classifier(Protocol):
    """
    Contract every classifier must fulfill.

    Any object with these three methods is valid: native sklearn, a PyTorch wrapper, etc.
    There is no need to inherit from this class.
    """

    def fit(self, X: np.ndarray, y: np.ndarray) -> "Classifier": ...

    def predict(self, X: np.ndarray) -> np.ndarray: ...

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        """Returns probabilities [[p_class0, p_class1], ...]. Needed for ROC/PR."""
        ...
