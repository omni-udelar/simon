from __future__ import annotations

from typing import Any

from sklearn.calibration import CalibratedClassifierCV
from sklearn.linear_model import LogisticRegression
from sklearn.svm import SVC


def build_logistic_regression(params: dict[str, Any]) -> LogisticRegression:
    return LogisticRegression(**params)


def build_svm(params: dict[str, Any]) -> CalibratedClassifierCV:
    # CalibratedClassifierCV adds predict_proba to the SVC (needed for ROC/PR)
    # ensemble=False calibrates a single classifier, fitted on all the data
    svc = SVC(**params)
    return CalibratedClassifierCV(svc, ensemble=False)
