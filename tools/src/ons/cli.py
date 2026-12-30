"""
Single command-line interface for the project.

`ons` joins the two halves: it runs the simulator and calls the ML block. It adds no ML
features of its own: whatever `ons train` does, `lightpath-clf train` does. Here we only
resolve paths and chain steps, and that rule is what keeps the ML block usable on its own.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path
from typing import Annotated, Optional

import typer
from typer.main import get_command

from ons import environment

app = typer.Typer(
    name="ons",
    add_completion=False,
    help="OMNeT++ optical simulator + lightpath feasibility classifier.",
)


def _numbers(value: Optional[str], kind, default: list):
    """
    Turns "1,2,3" (or "1 2 3", quoted) into a list of numbers.

    typer does not support `--seeds 1 2 3`: click would take the 2 and the 3 as separate
    arguments. The native alternative is to repeat the flag, which is worse to type for
    a grid.
    """
    if not value:
        return default
    try:
        return [kind(p) for p in value.replace(",", " ").split()]
    except ValueError:
        raise typer.BadParameter(f"expected numbers separated by commas: '{value}'")


def _display(path: Path) -> Path:
    """Path relative to the repository when possible; absolute if it lies outside."""
    try:
        return path.relative_to(environment.root())
    except ValueError:
        return path


def _invoke(application: typer.Typer, argv: list[str]) -> int:
    """Runs a subcommand of a typer app in process and returns its exit code."""
    code = get_command(application).main(args=argv, standalone_mode=False)
    return int(code or 0)


def _run_ml(argv: list[str]) -> None:
    """
    Forwards to the ML block's CLI, through its own app and not its internal functions,
    so that `ons train` and `lightpath-clf train` follow the same path.
    """
    from lightpath_clf.cli import app as ml_app

    # These calls are in process, so they do not inherit the environment built for the
    # subprocesses: the ML block needs this variable to anchor its paths.
    os.environ["LIGHTPATH_CLF_HOME"] = str(environment.ml_block())
    code = _invoke(ml_app, argv)
    if code:
        raise typer.Exit(code)


@app.command()
def doctor() -> None:
    """Checks that the environment is ready to run both workflows."""
    failures = 0
    for check in environment.diagnose():
        typer.echo(f"  {'✓' if check.ok else '✗'} {check.name:26} {check.detail}")
        if not check.ok:
            failures += 1
            if check.fix:
                typer.echo(f"      → {check.fix}")

    typer.echo()
    if failures:
        typer.secho(f"{failures} problem(s).", fg=typer.colors.RED)
        raise typer.Exit(1)
    typer.secho("Everything is in order.", fg=typer.colors.GREEN)


@app.command()
def topology(
    name: Annotated[str, typer.Argument(
        help="Name of a topology in topologies/input/, or path to its .yml.")],
) -> None:
    """Generates a topology's .ned from its YAML."""
    from ons.topology import generate_ned

    source = environment.topology_yaml(name)
    try:
        ned = generate_ned(source)
    except ValueError as error:
        typer.secho(str(error), fg=typer.colors.RED)
        raise typer.Exit(1)

    typer.echo(f"{_display(source)} → {_display(ned)}")
    typer.echo(f"Use it with --topology {ned.stem}")


@app.command()
def demands(
    topology: Annotated[str, typer.Option(
        "--topology", help="Name of a topology in topologies/ned/.")],
    seed: Annotated[int, typer.Option("--seed", "-s")] = 42,
    duration: Annotated[float, typer.Option("--duration", "-d")] = 100.0,
    arrival_rate: Annotated[float, typer.Option("--arrival-rate", "-a")] = 2.0,
    holding_time: Annotated[float, typer.Option("--holding-time", "-t")] = 8.0,
) -> None:
    """Generates a new set of demands: demand_generator/demands/<topology>/<id>/."""
    from demand_generator import generate, read_parameters

    ned = environment.topology_ned(topology)
    folder = generate(ned, duration, arrival_rate, holding_time, seed,
                      parent=environment.demands() / ned.stem)

    parameters = read_parameters(folder)
    typer.echo(f"{ned.stem}: demand set {folder.name} → {parameters['demands']} demands "
               f"(seed={seed}, {duration:g}s)")
    typer.echo(f"Written to {_display(folder)}")


# The options of `dataset`, which `run` also accepts.
_Seeds = Annotated[Optional[str], typer.Option(
    "--seeds", help="Seeds, separated by commas. Default: 1,2,3")]
_ArrivalRates = Annotated[Optional[str], typer.Option(
    "--arrival-rates", help="Poisson lambdas, separated by commas. Default: 2")]
_HoldingTimes = Annotated[Optional[str], typer.Option(
    "--holding-times", help="Holding times, separated by commas. Default: 8")]
_Durations = Annotated[Optional[str], typer.Option(
    "--durations", help="Durations, separated by commas. Default: 100")]
_Demands = Annotated[Optional[str], typer.Option(
    "--demands", help="Existing demand sets instead of the grid: 003, 001-012, "
                      "001,003,008 or datasets/<RUN_ID>.")]


@app.command()
def dataset(
    topology: Annotated[str, typer.Option(
        "--topology", help="Name of a topology in topologies/ned/.")],
    seeds: _Seeds = None,
    arrival_rates: _ArrivalRates = None,
    holding_times: _HoldingTimes = None,
    durations: _Durations = None,
    demands: _Demands = None,
) -> None:
    """
    Simulates demand sets with GNPy and gathers a batch in ml_dataset/<RUN_ID>/. The
    demand sets are generated from the grid, or existing ones are taken with --demands.
    """
    _simulate(topology, seeds, arrival_rates, holding_times, durations, demands)


def _simulate(topology: str, seeds: Optional[str], arrival_rates: Optional[str],
              holding_times: Optional[str], durations: Optional[str],
              demands: Optional[str]) -> str:
    """What `ons dataset` does. Returns the batch's RUN_ID."""
    # The module is imported under another name: `dataset` is also the name of a command,
    # and importing it as is would shadow it.
    from ons import dataset as batches

    if demands and any((seeds, arrival_rates, holding_times, durations)):
        typer.secho("--demands uses demand sets that already exist: it cannot be combined with "
                    "the grid parameters.", fg=typer.colors.RED)
        raise typer.Exit(1)

    ned = environment.topology_ned(topology)
    run_id = batches.new_run_id()
    if demands:
        folders = batches.select(ned, demands)
    else:
        folders = batches.generate_grid(
            ned, run_id,
            seeds=_numbers(seeds, int, [1, 2, 3]),
            arrival_rates=_numbers(arrival_rates, float, [2.0]),
            holding_times=_numbers(holding_times, float, [8.0]),
            durations=_numbers(durations, float, [100.0]),
        )
        typer.echo(f"{len(folders)} demand sets generated in "
                   f"{_display(folders[0].parent)}\n")
    batches.run_batch(ned, folders, run_id)
    return run_id


@app.command("import")
def import_batch(
    batch: Annotated[Optional[str], typer.Argument(
        help="RUN_ID of a batch in ml_dataset/ (default: the most recent).")] = None,
) -> None:
    """Converts a simulator batch to the CSV the ML block reads."""
    if batch is None:
        source = environment.latest_batch()
        if source is None:
            typer.secho("There is no batch in ml_dataset/. Run 'ons dataset' first.",
                        fg=typer.colors.RED)
            raise typer.Exit(1)
    else:
        source = environment.datasets() / batch
        if not (source / "metadata.json").is_file():
            available = ", ".join(sorted(d.name for d in environment.datasets().glob("*")
                                         if (d / "metadata.json").is_file())) or "none"
            typer.secho(f"Batch '{batch}' does not exist in ml_dataset/ (available: {available}).",
                        fg=typer.colors.RED)
            raise typer.Exit(1)

    typer.echo(f"Batch: {source.name}")
    _run_ml(["import-omnet", str(source)])


@app.command()
def train(
    model: Annotated[str, typer.Option("--model", "-m", help="svm | logreg")] = "svm",
    dataset: Annotated[Optional[str], typer.Option(
        "--dataset", help="RUN_ID of a version in ml/dataset/ (default: the most recent).")] = None,
    overrides: Annotated[Optional[list[str]], typer.Argument(help="Overrides KEY=VALUE.")] = None,
) -> None:
    """Trains a model on a version of the converted dataset."""
    config = environment.ml_block() / "configs" / f"omnet_{model}.yml"
    if not config.is_file():
        typer.secho(f"{config} does not exist", fg=typer.colors.RED)
        raise typer.Exit(1)

    extra = []
    if dataset is not None:
        version = environment.dataset_versions() / dataset
        if not version.is_dir():
            typer.secho(f"Version {_display(version)} does not exist. Convert its batch with "
                        f"'ons import {dataset}'.", fg=typer.colors.RED)
            raise typer.Exit(1)
        extra = [f"data.path={version}"]
    _run_ml(["train", "--config", str(config), *extra, *(overrides or [])])


@app.command()
def infer(
    topology: Annotated[str, typer.Option(
        "--topology", help="Name of a topology in topologies/ned/.")],
    demands: Annotated[str, typer.Option(
        "--demands", help="The demand set to simulate: 002 or datasets/<RUN_ID>/003.")],
    model: Annotated[
        Optional[Path], typer.Option(
            "--model", "-m", help="Model package, a folder with model.json (default: the last one trained).")
    ] = None,
    threshold: Annotated[Optional[float], typer.Option("--threshold")] = None,
) -> None:
    """Runs the simulation with the model as the QoT evaluator, instead of GNPy."""
    from demand_generator import DEMANDS_XML, read_parameters

    from ons import dataset as batches

    run = model or environment.latest_model()
    if run is None:
        typer.secho("There is no trained model. Run 'ons train' first.",
                    fg=typer.colors.RED)
        raise typer.Exit(1)
    run = _model_package(run)

    ned = environment.topology_ned(topology)
    folders = batches.select(ned, demands)
    if len(folders) != 1:
        typer.secho(f"infer simulates a single demand set, and '{demands}' names {len(folders)}.",
                    fg=typer.colors.RED)
        raise typer.Exit(1)
    demand = folders[0]
    parameters = read_parameters(demand)
    name = str(demand.relative_to(environment.demands() / ned.stem))

    seen_in = _seen_in_training(run, parameters)
    if seen_in:
        typer.secho(f"WARNING: demand set {name} (seed={parameters['seed']}, "
                    f"λ={parameters['arrival_rate']:g}, h={parameters['holding_time']:g}, "
                    f"d={parameters['duration']:g}) was used to train this model "
                    f"(batch {seen_in}): the result will be optimistic.", fg=typer.colors.YELLOW)
    elif seen_in is None:
        typer.echo("Cannot check whether the demand set was used for training: the model does not "
                   "record its dataset, or the batch is gone.")

    run_id = batches.new_run_id()
    output = environment.results() / "infer" / run_id
    # mlModelPath is a NED `string` parameter: the quotes are part of the value.
    extra = [f'--*.controller.mlModelPath="{run}"',
             f"--sim-time-limit={parameters['duration']:g}s"]
    if threshold is not None:
        extra.append(f"--*.controller.mlSurrogateThreshold={threshold}")

    argv, variables = environment.command(environment.CONFIG_INFERENCE, ned, demand / DEMANDS_XML,
                                          output, tuple(extra))

    typer.echo(f"Topology: {ned.stem}    demand set: {name}    model: {_display(run)}")

    # The run writes its own raw output, which is not a training dataset.
    environment.clear_raw_output()
    result = subprocess.run(argv, cwd=environment.root(), env=variables)
    environment.clear_raw_output()

    (output / "metadata.json").write_text(json.dumps({
        "run_id": run_id,
        "git_commit": batches.git_commit(),
        "topology": ned.stem,
        "network": environment.network(ned),
        "demand": name,
        "demand_parameters": parameters,
        "model": str(_display(run)),
        "model_source": json.loads((run / "model.json").read_text()).get("source"),
        "threshold": threshold if threshold is not None else "the one in the .ini",
        # The training batch that already simulated this demand set, "" if none, None if unknown.
        "seen_in_training": seen_in,
        "exit_code": result.returncode,
    }, indent=2, ensure_ascii=False) + "\n")
    typer.echo(f"Results: {_display(output)}")
    raise typer.Exit(result.returncode)


@app.command()
def shadow(
    topology: Annotated[str, typer.Option(
        "--topology", help="Name of a topology in topologies/ned/.")],
    demands: Annotated[str, typer.Option(
        "--demands", help="The demand set to simulate: 001 or datasets/<RUN_ID>/001.")],
    threshold: Annotated[Optional[float], typer.Option("--threshold")] = None,
    csv_output: Annotated[Optional[str], typer.Option("--csv")] = None,
    logreg: Annotated[Optional[Path], typer.Option(
        "--logreg", help="LogReg model package (default: the last one trained).")] = None,
    svm: Annotated[Optional[Path], typer.Option(
        "--svm", help="SVM model package (default: the last one trained).")] = None,
) -> None:
    """Runs the simulation in shadow mode: GNPy, LogReg and SVM evaluated side by side."""
    from demand_generator import DEMANDS_XML, read_parameters
    from ons import dataset as batches

    # The simulator logs one model of each kind, so both are needed.
    models = {}
    for kind, chosen in (("logreg", logreg), ("svm", svm)):
        run = chosen or environment.latest_model(kind)
        if run is None:
            typer.secho(f"There is no trained {kind} model. Run 'ons train --model {kind}' first, "
                        f"or choose one with --{kind}.", fg=typer.colors.RED)
            raise typer.Exit(1)
        models[kind] = _model_package(run)

    ned = environment.topology_ned(topology)
    folders = batches.select(ned, demands)
    if len(folders) != 1:
        typer.secho(f"shadow simulates a single demand set, and '{demands}' names {len(folders)}.",
                    fg=typer.colors.RED)
        raise typer.Exit(1)
    demand = folders[0]
    parameters = read_parameters(demand)
    name = str(demand.relative_to(environment.demands() / ned.stem))

    run_id = batches.new_run_id()
    output = environment.results() / "shadow" / run_id
    csv_path = Path(csv_output) if csv_output else output / "shadow_evaluation.csv"

    model_paths = ";".join(f"{kind}={run}" for kind, run in models.items())
    extra = [
        f'--*.controller.mlModelPath="{model_paths}"',
        f"--sim-time-limit={parameters['duration']:g}s",
        f'--*.controller.mlShadowCsvPath="{csv_path}"',
    ]
    if threshold is not None:
        extra.append(f"--*.controller.mlSurrogateThreshold={threshold}")

    argv, variables = environment.command(environment.CONFIG_SHADOW, ned, demand / DEMANDS_XML,
                                          output, tuple(extra))

    typer.echo(f"Shadow mode: topology {ned.stem} | demand set {name} (seed={parameters['seed']})")
    for kind, run in models.items():
        typer.echo(f"  {kind}: {_display(run)}")
    typer.echo("Evaluating GNPy, LogReg and SVM side by side...")

    environment.clear_raw_output()
    result = subprocess.run(argv, cwd=environment.root(), env=variables)
    environment.clear_raw_output()

    if csv_path.is_file():
        typer.secho(f"Shadow evaluation finished. CSV written to: {_display(csv_path)}", fg=typer.colors.GREEN)
    raise typer.Exit(result.returncode)


def _model_package(folder: Path) -> Path:
    """The folder of a model package, absolute. Ends the command if it is not one."""
    folder = folder.resolve()
    if not (folder / "model.json").is_file():
        typer.secho(f"{_display(folder)} is not a model package: model.json is missing.",
                    fg=typer.colors.RED)
        raise typer.Exit(1)
    return folder


def _seen_in_training(model: Path, parameters: dict) -> str | None:
    """
    The RUN_ID of the batch the model was trained on if that batch simulated a demand set
    with these parameters, "" if it did not, and None if there is no way to know (an external
    model, one trained before datasets were recorded, or a deleted batch). Comparing
    parameters is enough: the generator is deterministic, so equal parameters give equal
    traffic.
    """
    try:
        data_path = json.loads((model / "metadata.json").read_text())["data_path"]
        run_id = Path(data_path).parent.name
        batch_meta = json.loads((environment.datasets() / run_id / "metadata.json").read_text())
    except (OSError, KeyError, ValueError):
        return None

    def key(p: dict) -> tuple:
        return (p["seed"], float(p["arrival_rate"]), float(p["holding_time"]), float(p["duration"]))

    # "parametros": the key in batches written before the metadata was in English.
    simulated = batch_meta.get("parameters") or batch_meta["parametros"]
    return run_id if any(key(q) == key(parameters) for q in simulated) else ""


@app.command()
def run(
    topology: Annotated[str, typer.Option(
        "--topology", help="Name of a topology in topologies/ned/.")],
    seeds: _Seeds = None,
    arrival_rates: _ArrivalRates = None,
    holding_times: _HoldingTimes = None,
    durations: _Durations = None,
    demands: _Demands = None,
    model: Annotated[str, typer.Option("--model", "-m", help="svm | logreg")] = "svm",
) -> None:
    """
    The full cycle: dataset → import → train. The three steps use the same RUN_ID, that
    of the batch just simulated, and not "the most recent".
    """
    typer.secho("\n── Simulating ──", fg=typer.colors.CYAN)
    run_id = _simulate(topology, seeds, arrival_rates, holding_times, durations, demands)
    if not (environment.datasets() / run_id / "metadata.json").is_file():
        typer.secho("The simulation produced no data: there is nothing to convert or train on.",
                    fg=typer.colors.RED)
        raise typer.Exit(1)

    for step, argv in (("Converting", ["import", run_id]),
                       ("Training", ["train", "--model", model, "--dataset", run_id])):
        typer.secho(f"\n── {step} ──", fg=typer.colors.CYAN)
        code = _invoke(app, argv)
        if code:
            raise typer.Exit(code)


# Each menu option: label, command, and the arguments to ask for.
# An argument is (flag, label, default); with None as the flag, the value is passed as
# a positional. Enter keeps the command's default and adds nothing to argv; an argument
# with default None is required and is asked for again.
_MENU = (
    ("Check the environment", "doctor", ()),
    ("Generate a topology's .ned", "topology", (
        (None, "Topology (name or path to the .yml)", None),
    )),
    ("Generate demands", "demands", (
        ("--topology", "Topology", None),
        ("--seed", "Seed", "42"),
        ("--duration", "Simulated duration, in seconds", "100"),
        ("--arrival-rate", "Arrival rate (Poisson lambda)", "2"),
        ("--holding-time", "Mean holding time", "8"),
    )),
    ("Generate a dataset", "dataset", (
        ("--topology", "Topology", None),
        ("--seeds", "Seeds, separated by commas", "1,2,3"),
        ("--arrival-rates", "Arrival rates, separated by commas", "2"),
        ("--holding-times", "Holding times, separated by commas", "8"),
        ("--durations", "Durations, separated by commas", "100"),
    )),
    ("Generate a dataset from existing demand sets", "dataset", (
        ("--topology", "Topology", None),
        ("--demands", "Demand sets (003, 001-012, 001,003 or datasets/<RUN_ID>)", None),
    )),
    ("Convert a batch", "import", (
        (None, "Batch to convert (RUN_ID)", "the most recent"),
    )),
    ("Train", "train", (
        ("--model", "Model (svm | logreg)", "svm"),
        ("--dataset", "Dataset version (RUN_ID)", "the most recent"),
        (None, "Overrides KEY=VALUE, separated by spaces", "none"),
    )),
    ("Full cycle: dataset → import → train", "run", (
        ("--topology", "Topology", None),
        ("--seeds", "Seeds, separated by commas", "1,2,3"),
        ("--arrival-rates", "Arrival rates, separated by commas", "2"),
        ("--holding-times", "Holding times, separated by commas", "8"),
        ("--durations", "Durations, separated by commas", "100"),
        ("--model", "Model (svm | logreg)", "svm"),
    )),
    ("Full cycle with existing demand sets", "run", (
        ("--topology", "Topology", None),
        ("--demands", "Demand sets (003, 001-012, 001,003 or datasets/<RUN_ID>)", None),
        ("--model", "Model (svm | logreg)", "svm"),
    )),
    ("Inference with the model", "infer", (
        ("--topology", "Topology", None),
        ("--demands", "Demand set (002 or datasets/<RUN_ID>/003)", None),
        ("--model", "Model package", "the last one trained"),
        ("--threshold", "Decision threshold", "the one in the .ini"),
    )),
)


def _ask(arguments) -> list[str]:
    """Asks for each argument, showing its default. Enter leaves it as is."""
    argv: list[str] = []
    for flag, label, default in arguments:
        prompt = f"    {label}: " if default is None else f"    {label} [{default}]: "
        value = input(prompt).strip()
        while not value and default is None:
            value = input(prompt).strip()
        if not value:
            continue
        argv += [flag, value] if flag else value.split()
    return argv


@app.command()
def menu() -> None:
    """Interactive menu. Shows the equivalent command before running it."""
    while True:
        typer.echo("\n  Optical simulator + ML block\n")
        for i, (label, _, _) in enumerate(_MENU, 1):
            typer.echo(f"    {i}. {label}")
        typer.echo("    q. Quit\n")

        try:
            chosen = input("  Option: ").strip()
        except EOFError:
            return
        if chosen in ("q", "Q", ""):
            return
        if not chosen.isdigit() or not 1 <= int(chosen) <= len(_MENU):
            continue

        _, command, arguments = _MENU[int(chosen) - 1]
        if arguments:
            typer.echo()
        try:
            argv = [command, *_ask(arguments)]
        except EOFError:
            return

        typer.secho(f"\n  $ ons {' '.join(argv)}\n", fg=typer.colors.CYAN)
        _invoke(app, argv)
