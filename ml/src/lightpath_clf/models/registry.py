from __future__ import annotations

from typing import Any, Callable

from lightpath_clf.models.sklearn_models import build_logistic_regression, build_svm

# To add a new model: an entry here + its file in models/
REGISTRY: dict[str, Callable[[dict[str, Any]], Any]] = {
    "logreg": build_logistic_regression,
    "svm": build_svm,
    # "gradient_boosting": build_gradient_boosting,  # etapa 2
    # "nn": build_neural_network,                    # etapa 3
}


def build_model(name: str, params: dict[str, Any]) -> Any:
    if name not in REGISTRY:
        available = ", ".join(REGISTRY)
        raise ValueError(f"Model '{name}' not registered. Available: {available}")
    return REGISTRY[name](params)
