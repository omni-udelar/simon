from __future__ import annotations

import json
from pathlib import Path
from typing import Any

import matplotlib.pyplot as plt
import numpy as np
from sklearn.metrics import (
    ConfusionMatrixDisplay,
    accuracy_score,
    average_precision_score,
    classification_report,
    confusion_matrix,
    f1_score,
    precision_recall_curve,
    precision_score,
    recall_score,
    roc_auc_score,
    roc_curve,
)
from lightpath_clf import paths


def evaluate(
    model,
    X_test,
    y_test,
    threshold: float = 0.5,
    reports_dir: str | Path | None = None,
    run_name: str = "run",
) -> dict[str, Any]:
    """
    Evaluates the model on the test set and saves metrics + figures.

    Args:
        model: any object with predict_proba, be it a Pipeline or a package.Model.
        threshold: decision threshold for predict (adjustable without retraining).
        reports_dir: if None, `reports/` under the root of the ML block is used; a
            relative path is anchored to that root, not to the working directory.
    Returns:
        dict with all the metrics of the test set.
    """
    base = paths.resolve(reports_dir) if reports_dir is not None else paths.home() / "reports"
    out = base / run_name
    out.mkdir(parents=True, exist_ok=True)

    y_proba = model.predict_proba(X_test)[:, 1]
    y_pred = (y_proba >= threshold).astype(int)

    metrics = _compute_metrics(y_test, y_pred, y_proba, threshold)
    _save_metrics(metrics, out)
    _plot_confusion_matrix(y_test, y_pred, out)
    _plot_roc_pr(y_test, y_proba, out)

    print(_format_report(metrics))
    return metrics


def _compute_metrics(y_test, y_pred, y_proba, threshold: float) -> dict[str, Any]:
    return {
        "threshold": threshold,
        "accuracy": round(accuracy_score(y_test, y_pred), 4),
        "roc_auc": round(roc_auc_score(y_test, y_proba), 4),
        "pr_auc": round(average_precision_score(y_test, y_proba), 4),
        "f1": round(f1_score(y_test, y_pred), 4),
        "precision": round(precision_score(y_test, y_pred), 4),
        "recall": round(recall_score(y_test, y_pred), 4),
        "classification_report": classification_report(y_test, y_pred, output_dict=True),
    }


def _save_metrics(metrics: dict, out: Path) -> None:
    path = out / "metrics.json"
    serializable = {k: v for k, v in metrics.items() if k != "classification_report"}
    serializable["classification_report"] = metrics["classification_report"]
    path.write_text(json.dumps(serializable, indent=2))


def _plot_confusion_matrix(y_test, y_pred, out: Path) -> None:
    cm = confusion_matrix(y_test, y_pred)
    fig, ax = plt.subplots(figsize=(5, 4))
    disp = ConfusionMatrixDisplay(cm, display_labels=["Not feasible", "Feasible"])
    disp.plot(ax=ax, colorbar=False, cmap="Blues")
    ax.set_title("Confusion matrix — test set")
    fig.tight_layout()
    fig.savefig(out / "confusion_matrix.png", dpi=120)
    plt.close(fig)


def _plot_roc_pr(y_test, y_proba, out: Path) -> None:
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4))

    # ROC
    fpr, tpr, _ = roc_curve(y_test, y_proba)
    auc = roc_auc_score(y_test, y_proba)
    ax1.plot(fpr, tpr, lw=2, label=f"AUC = {auc:.3f}")
    ax1.plot([0, 1], [0, 1], "k--", lw=1)
    ax1.set_xlabel("False Positive Rate")
    ax1.set_ylabel("True Positive Rate")
    ax1.set_title("ROC curve")
    ax1.legend(loc="lower right")

    # Precision-Recall
    prec, rec, _ = precision_recall_curve(y_test, y_proba)
    pr_auc = average_precision_score(y_test, y_proba)
    ax2.plot(rec, prec, lw=2, label=f"PR-AUC = {pr_auc:.3f}")
    ax2.set_xlabel("Recall")
    ax2.set_ylabel("Precision")
    ax2.set_title("Precision-Recall curve")
    ax2.legend(loc="upper right")

    fig.tight_layout()
    fig.savefig(out / "roc_pr_curves.png", dpi=120)
    plt.close(fig)


def _format_report(metrics: dict) -> str:
    lines = [
        "",
        "── Test set metrics ──────────────────",
        f"  Accuracy  : {metrics['accuracy']:.4f}",
        f"  ROC-AUC   : {metrics['roc_auc']:.4f}",
        f"  PR-AUC    : {metrics['pr_auc']:.4f}",
        f"  F1        : {metrics['f1']:.4f}",
        f"  Precision : {metrics['precision']:.4f}",
        f"  Recall    : {metrics['recall']:.4f}",
        f"  Threshold : {metrics['threshold']}",
        "──────────────────────────────────────",
    ]
    return "\n".join(lines)
