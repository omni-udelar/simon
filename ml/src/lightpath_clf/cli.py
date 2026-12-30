from __future__ import annotations

from datetime import datetime
from pathlib import Path
from typing import Annotated, Optional

import pandas as pd
import typer

app = typer.Typer(
    name="lightpath-clf",
    help="Feasibility classifier for lightpaths in optical networks.",
    add_completion=False,
)


def _parse_overrides(overrides: list[str]) -> dict:
    """Turns ['model.params.C=10', 'training.cv_folds=3'] into a dict."""
    result = {}
    for item in overrides:
        if "=" not in item:
            raise typer.BadParameter(f"Malformed override (expected KEY=VALUE): '{item}'")
        key, _, raw_value = item.partition("=")
        result[key.strip()] = _coerce(raw_value.strip())
    return result


def _coerce(value: str):
    """Tries to parse the value as int, float or bool before leaving it as str."""
    if value.lower() in ("true", "false"):
        return value.lower() == "true"
    for cast in (int, float):
        try:
            return cast(value)
        except ValueError:
            pass
    return value


@app.command()
def train(
    config: Annotated[Path, typer.Option("--config", "-c", help="Path to the model's YAML.")],
    run_name: Annotated[Optional[str], typer.Option("--run-name", help="Name of the run (automatic if omitted).")] = None,
    overrides: Annotated[Optional[list[str]], typer.Argument(help="Overrides KEY=VALUE.")] = None,
) -> None:
    """Trains a model, evaluates it on the test set and saves the artifact."""
    from lightpath_clf.config import apply_overrides, load_config
    from lightpath_clf.evaluation.metrics import evaluate
    from lightpath_clf.persistence import save_model
    from lightpath_clf.training.trainer import run_training

    cfg = load_config(config)
    if overrides:
        cfg = apply_overrides(cfg, _parse_overrides(overrides))

    typer.echo(f"Training model: {cfg.model.name}")
    typer.echo(f"Data: {cfg.data.path}")

    pipeline, results = run_training(cfg)

    # A single run_name for both outputs, so the artifact and its report share an id:
    # models/trained/<model>/<id>/ and reports/<model>/<id>/.
    # Local time, to match the RUN_ID of the simulator's datasets.
    if run_name is None:
        run_name = f"{cfg.model.name}/{datetime.now().strftime('%Y%m%d_%H%M%S')}"

    metrics = evaluate(
        pipeline,
        results["X_test"],
        results["y_test"],
        threshold=cfg.evaluation.threshold,
        reports_dir=cfg.reports_dir,
        run_name=run_name,
    )

    save_model(
        pipeline,
        cfg.data,
        {**results, **metrics},
        X_control=results["X_test"],
        output_dir=cfg.output_dir,
        run_name=run_name,
    )


@app.command()
def evaluate(
    model_dir: Annotated[Path, typer.Option("--model", "-m", help="Model package (folder with model.json).")],
    data: Annotated[Path, typer.Option("--data", "-d", help="CSV with features + target column.")],
    threshold: Annotated[float, typer.Option(help="Decision threshold.")] = 0.5,
) -> None:
    """Evaluates a model package, ours or external, on a CSV."""
    from lightpath_clf.data.omnet import TARGET
    from lightpath_clf.evaluation.metrics import evaluate as _evaluate
    from lightpath_clf.package import Model

    model = Model(model_dir)
    df = pd.read_csv(data)

    missing = [c for c in [*model.features, TARGET] if c not in df.columns]
    if missing:
        typer.echo(f"Error: columns {missing} are missing in {data}.", err=True)
        raise typer.Exit(1)

    _evaluate(
        model, df[model.features], df[TARGET],
        threshold=threshold,
        run_name=f"{model_dir.name}_eval",
    )


@app.command("import-omnet")
def import_omnet(
    run_dirs: Annotated[
        list[Path], typer.Argument(help="ml_dataset/ directories of each run or batch.")
    ],
    out: Annotated[
        Optional[Path],
        typer.Option("--out", "-o", help="Output CSV (default: dataset/<RUN_ID>/omnet_dataset.csv)."),
    ] = None,
    power_column: Annotated[
        Optional[str],
        typer.Option("--power-column", help="Name of the power column in the CSV."),
    ] = None,
    power_dbm: Annotated[
        Optional[float],
        typer.Option("--power-dbm", help="Fixed power to use if the CSV does not have it."),
    ] = None,
) -> None:
    """Flattens runs of the OMNeT++ simulator into a single CSV."""
    from lightpath_clf import paths
    from lightpath_clf.data.omnet import FEATURES, TARGET, convert_run

    if out is not None:
        destination = paths.resolve(out)
    elif len(run_dirs) == 1:
        # The version carries the batch's RUN_ID: that tells which simulation it came from.
        destination = paths.home() / paths.DATASETS / Path(run_dirs[0]).resolve().name / paths.DATASET_CSV
    else:
        typer.echo("With several batches there is no single RUN_ID to choose: pass --out.", err=True)
        raise typer.Exit(1)

    frames = []
    for d in run_dirs:
        one = convert_run(d, power_column=power_column, power_dbm=power_dbm)
        pct = one[TARGET].mean() * 100
        typer.echo(f"  {str(d):<48} {len(one):>6} rows   feasible {pct:>5.1f}%")
        frames.append(one)

    df = pd.concat(frames, ignore_index=True)

    destination.parent.mkdir(parents=True, exist_ok=True)
    df.to_csv(destination, index=False)

    typer.echo(f"\nDataset written: {destination}  ({len(df)} rows, {len(df.columns)} columns)")
    _report_dataset(df, FEATURES, TARGET)


def _report_dataset(df, features: list[str], target: str) -> None:
    """Class balance and ranges, with a warning if the dataset is no good for training."""
    n_pos = int(df[target].sum())
    n_neg = len(df) - n_pos
    typer.echo(
        f"\n  Balance      : 1 = {n_pos} ({n_pos / len(df) * 100:.1f}%)"
        f"  |  0 = {n_neg} ({n_neg / len(df) * 100:.1f}%)"
    )
    typer.echo(f"  Modulations  : {df.modulation_format.value_counts().to_dict()}")
    for col in ("length_km", "hops", "num_slots", "occ_max_net", "launch_power_dbm"):
        typer.echo(f"  {col:<13}: {df[col].min():g} — {df[col].max():g}")

    ignored = [c for c in df.columns if c not in features + [target]]
    typer.echo(f"\n  Diagnostics (not used by the model): {ignored}")

    if n_neg == 0 or n_pos == 0:
        typer.secho(
            "\n  ⚠ Only one class: there is nothing to train on. Lengthen the routes, raise the "
            "load or lower txPower to get negatives.",
            fg=typer.colors.RED,
        )
    elif min(n_pos, n_neg) < 5:
        typer.secho(
            f"\n  ⚠ Minority class with {min(n_pos, n_neg)} samples: StratifiedKFold(5) "
            "will fail.",
            fg=typer.colors.RED,
        )
    elif min(n_pos, n_neg) / len(df) < 0.05:
        typer.secho(
            f"\n  ⚠ Strong imbalance ({min(n_pos, n_neg) / len(df) * 100:.1f}% minority): "
            "the ROC-AUC will say little.",
            fg=typer.colors.YELLOW,
        )


@app.command()
def predict(
    model_dir: Annotated[Path, typer.Option("--model", "-m", help="Model package (folder with model.json).")],
    input_file: Annotated[Path, typer.Option("--input", "-i", help="CSV with features (without target column).")],
    output_file: Annotated[Path, typer.Option("--output", "-o", help="Output CSV with predictions.")],
    threshold: Annotated[float, typer.Option(help="Decision threshold.")] = 0.5,
) -> None:
    """Predicts the feasibility of new lightpaths."""
    from lightpath_clf.package import Model

    model = Model(model_dir)
    df = pd.read_csv(input_file)

    proba = model.predict_proba(df)[:, 1]
    predictions = (proba >= threshold).astype(int)

    out = df.copy()
    out["feasible_proba"] = proba.round(4)
    out["feasible_pred"] = predictions
    out.to_csv(output_file, index=False)

    n_feasible = predictions.sum()
    typer.echo(f"Predictions saved to: {output_file}")
    typer.echo(f"  Feasible: {n_feasible}/{len(predictions)} ({n_feasible/len(predictions)*100:.1f}%)")
