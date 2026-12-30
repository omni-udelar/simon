"""
Where everything in the project is, and whether it is ready to use.

This is the only module of `ons` that knows the layout of the repository.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
from dataclasses import dataclass
from importlib.metadata import PackageNotFoundError, version
from pathlib import Path

# Files that exist only at the root of the project, used to recognize it.
MARKERS = (".oppfeatures", "makemakefiles.base")

SCENARIO = Path("simulations/shared/omnetpp.ini")
TOPOLOGIES_YML = Path("topologies/input")
TOPOLOGIES = Path("topologies/ned")
CONFIG_INFERENCE = "ML_Surrogate_Inference"
CONFIG_SHADOW = "Shadow_Dual_Evaluation"


def root() -> Path:
    """
    Root of the repository: the variable `setenv` or the opp_env project exports, or the
    markers searched upwards from the cwd. It is not derived from `__file__` because the
    package is installed non-editable, so that points to site-packages, not to the repo.
    """
    # OPTICAL_NETWORK_SIMULATOR_ROOT: name of the opp_env project before it was called simon.
    variable = os.environ.get("SIMON_ROOT") or os.environ.get("OPTICAL_NETWORK_SIMULATOR_ROOT")
    if variable:
        return Path(variable).resolve()

    current = Path.cwd().resolve()
    for candidate in (current, *current.parents):
        if all((candidate / marker).exists() for marker in MARKERS):
            return candidate

    raise SystemExit(
        "Cannot find the root of the project.\n"
        "  Fix: run 'source setenv', or move inside the repository."
    )


def ml_block() -> Path:
    return root() / "ml"


def topology_ned(name: str) -> Path:
    """
    The `.ned` of a topology in `topologies/ned/`, the ones `ons topology` generates. The
    scenarios in `tests/` are for testing the simulator, not for training: they cannot be
    chosen from here.
    """
    available = ", ".join(topologies()) or "none"
    if "/" in name or name.endswith(".ned"):
        raise SystemExit(
            f"--topology takes the name of a topology in {TOPOLOGIES}/, not a path "
            f"(available: {available})."
        )
    ned = generated_ned(name)
    if ned.is_file():
        return ned
    raise SystemExit(
        f"Topology '{name}' does not exist in {TOPOLOGIES}/ (available: {available}).\n"
        f"  Fix: generate its .ned from {TOPOLOGIES_YML}/{name}.yml with 'ons topology {name}'."
    )


def topologies() -> list[str]:
    base = root() / TOPOLOGIES
    if not base.is_dir():
        return []
    return sorted(n.stem for n in base.glob("*.ned") if n.name != "package.ned")


def network(ned: Path) -> str:
    """
    Full name of the network declared in the `.ned`, with its package. The short name is not
    enough: passed through `--network`, OMNeT++ resolves it without the package context the
    `.ini` gives it, and does not find it.
    """
    text = ned.read_text(encoding="utf-8")
    name = re.search(r"^\s*network\s+(\w+)", text, re.M)
    if not name:
        raise SystemExit(f"{ned} does not declare any network.")
    package = re.search(r"^\s*package\s+([\w.]+)\s*;", text, re.M)
    return f"{package.group(1)}.{name.group(1)}" if package else name.group(1)


def topology_yaml(chosen: str | Path) -> Path:
    """The YAML of a network: a path, or the name of one in topologies/input/."""
    path = Path(chosen)
    if path.is_file():
        return path.resolve()

    by_name = root() / TOPOLOGIES_YML / f"{chosen}.yml"
    if by_name.is_file():
        return by_name

    raise SystemExit(
        f"Cannot find the YAML of topology '{chosen}'.\n"
        f"  Fix: pass the path to a .yml, or the name of one in {TOPOLOGIES_YML}/."
    )


def generated_ned(name: str) -> Path:
    """Where the .ned `ons topology` generates goes. `topologies/ned/` is in the NED_PATH."""
    return root() / TOPOLOGIES / f"{name}.ned"


def datasets() -> Path:
    return root() / "ml_dataset"


def dataset_versions() -> Path:
    """The CSVs `ons import` converts, one per batch: ml/dataset/<RUN_ID>/."""
    return ml_block() / "dataset"


def results() -> Path:
    """What each simulation writes: dataset/<RUN_ID>/<demand set>/ or infer/<RUN_ID>/."""
    return root() / "results"


def demands() -> Path:
    """Where `demand_generator` keeps each demand set: <topology>/<id>/."""
    return root() / "demand_generator" / "demands"


def latest_batch() -> Path | None:
    if not datasets().is_dir():
        return None
    candidates = [d for d in datasets().iterdir() if (d / "metadata.json").is_file()]
    return max(candidates, key=lambda d: d.name) if candidates else None


def latest_model(kind: str = "*") -> Path | None:
    """
    The last one trained by us, of one kind (logreg, svm) or of any. An external one is
    always chosen by hand, with the command's option.
    """
    trained = ml_block() / "models" / "trained"
    runs = [d for d in trained.glob(f"{kind}/*") if (d / "model.json").is_file()]
    return max(runs, key=lambda d: d.stat().st_mtime) if runs else None


def clear_raw_output() -> None:
    """
    Deletes the loose files in ml_dataset/, without touching the batch folders.

    `MLDataLogger` writes there in both modes, and in inference the `gnpy_label` is the
    model's own prediction: it is not a training dataset.
    """
    if datasets().is_dir():
        for item in datasets().iterdir():
            if item.is_file():
                item.unlink()


def library() -> Path | None:
    """The release build, or the debug one if it is the only one: opp_env's build_simon makes both."""
    found = sorted((root() / "out").glob("*/src/liboptical_network*.so"), key=lambda p: p.stem.endswith("_dbg"))
    return found[0] if found else None


def variables() -> tuple[str, dict[str, str]]:
    """
    OMNeT++ runner and environment variables to run a simulation.
    """
    inet = os.environ.get("INET_ROOT")
    if not inet:
        raise SystemExit("INET_ROOT is not set.\n  Fix: enter with 'opp_env shell'.")

    lib = library()
    if lib is None:
        raise SystemExit("There is no compiled library.\n  Fix: make -f makemakefiles && make all")

    environment = os.environ.copy()
    environment["LD_LIBRARY_PATH"] = ":".join(
        p for p in (str(lib.parent), f"{inet}/src", environment.get("LD_LIBRARY_PATH", "")) if p
    )
    environment["NED_PATH"] = ":".join(
        (str(root() / "src"), str(root() / "simulations"), str(root() / TOPOLOGIES), f"{inet}/src")
    )
    environment["LIGHTPATH_CLF_HOME"] = str(ml_block())

    runner = "opp_run_dbg" if lib.name.endswith("_dbg.so") else "opp_run"
    return runner, environment


def command(config: str, ned: Path, demands_xml: Path, output: Path,
            extra: tuple[str, ...] = ()) -> tuple[list[str], dict[str, str]]:
    """
    The argv of a simulation and the environment to launch it with.

    This is the only place that knows how to build it. `ons infer` and the dataset
    generator used to do it separately, so every new flag had to be added twice, and one
    of the two was forgotten.
    """
    runner, env = variables()
    # Everything the simulation writes goes to `output`, so no run overwrites another.
    # The controller takes the full path of its CSV, not a folder: the name is built here
    # with the same mode suffix it would use, and so is the folder, because it does not
    # create it.
    mode = "ml" if config == CONFIG_INFERENCE else "gnpy"
    output.mkdir(parents=True, exist_ok=True)
    env["DEMAND_DECISIONS_CSV"] = str(output / f"demand_decisions_{mode}.csv")
    argv = [
        runner, "-u", "Cmdenv", "-n", env["NED_PATH"],
        "-l", "optical_network", "-l", "INET",
        "-f", str(root() / SCENARIO), "-c", config,
        # The .ini names neither network nor traffic: whoever launches the run chooses them.
        f"--network={network(ned)}",
        f'--*.trafficGenerator.configuration=xmldoc("{demands_xml}")',
        f"--result-dir={output}",
        f'--*.gnpyModule.gnpyOutputDir="{output / "qot"}"',
        *extra,
    ]
    return argv, env


@dataclass
class Check:
    name: str
    ok: bool
    detail: str
    fix: str = ""


# The import name does not always match the distribution's.
_DISTRIBUTION = {"sklearn": "scikit-learn", "demand_generator": "demand-generator"}


def _version(module, name: str) -> str:
    try:
        return version(_DISTRIBUTION.get(name, name))
    except PackageNotFoundError:
        return getattr(module, "__version__", "?")


def _source(module) -> str:
    """Inside opp_env shell, nix and venv packages coexist; the sys.path order decides."""
    return "venv" if "/.venv/" in (getattr(module, "__file__", "") or "") else "nix"


# Import name → folder of the distribution that provides it.
_DISTRIBUTIONS = (("demand_generator", "demand_generator"), ("lightpath_clf", "ml"), ("ons", "tools"))

_CPP_SOURCES = (".cc", ".h", ".ned", ".msg")


def _newest(directory: Path, suffixes: tuple[str, ...] = (".py",)) -> float:
    """Date of the newest file in the tree, or 0 if there is none."""
    return max(
        (f.stat().st_mtime for f in directory.rglob("*") if f.suffix in suffixes),
        default=0.0,
    )


def diagnose() -> list[Check]:
    """Each check stands for a problem that has already cost time."""
    results: list[Check] = []

    def add(name, ok, detail, fix=""):
        results.append(Check(name, ok, detail, fix))

    inside = bool(os.environ.get("OMNETPP_ROOT") and os.environ.get("INET_ROOT"))
    add("opp_env shell", inside,
        "OMNETPP_ROOT and INET_ROOT are set" if inside else "the variables are missing",
        "enter with 'opp_env shell'")

    py = f"{sys.version_info.major}.{sys.version_info.minor}"
    add("Python 3.12+", py in ("3.12", "3.13"), py,
        "tools/env/install.sh patches GNPy 2.14 for numpy 2.x on 3.13")

    for name in ("numpy", "scipy", "pandas", "gnpy", "sklearn", "onnxruntime", "demand_generator"):
        try:
            module = __import__(name)
        except ImportError:
            add(name, False, "cannot be imported", "sh tools/env/bootstrap.sh")
            continue
        add(name, True, f"{_version(module, name)} [{_source(module)}]")

    try:
        import lightpath_clf
        editable = "/site-packages/" not in (lightpath_clf.__file__ or "")
        add("lightpath_clf not editable", not editable,
            "editable" if editable else "installed in site-packages",
            "an editable install is invisible to the inference workflow: "
            "reinstall with 'sh tools/env/bootstrap.sh'")
    except ImportError:
        add("lightpath_clf", False, "cannot be imported", "sh tools/env/bootstrap.sh")

    # The three packages are installed non-editable, so editing the code does not change
    # what runs until they are reinstalled. It is the most common mistake in the project and
    # it gives no sign: you run the old version, and your change seems to have done nothing.
    outdated = []
    for module, folder in _DISTRIBUTIONS:
        try:
            installed = Path(__import__(module).__file__).parent
        except (ImportError, AttributeError, TypeError):
            continue
        source_dir = root() / folder / "src" / module
        if source_dir.is_dir() and _newest(source_dir) > _newest(installed):
            outdated.append(f"{folder}/")
    add("packages up to date", not outdated,
        "the installed copy matches the code" if not outdated
        else f"{', '.join(outdated)} changed since the last install",
        "sh tools/env/bootstrap.sh")

    header = root() / "src" / "oos_features.h"
    has_define = header.is_file() and "GNPY_INTEGRATION" in header.read_text()
    add("GNPY_INTEGRATION", has_define,
        "defined in src/oos_features.h" if has_define else "missing",
        "without it GNPy and MLDataLogger are silently compiled out: make all")

    lib = library()
    add("compiled library", lib is not None,
        str(lib.relative_to(root())) if lib else "not there",
        "make -f makemakefiles && make all")

    if lib is not None:
        # A .so older than the sources still loads and simulates with the previous code,
        # without any warning.
        newest_source = _newest(root() / "src", _CPP_SOURCES)
        up_to_date = lib.stat().st_mtime >= newest_source
        add("library up to date", up_to_date,
            "newer than src/" if up_to_date else "there are C++ sources not compiled",
            "make all")

        try:
            output = subprocess.run(["ldd", str(lib)], capture_output=True, text=True).stdout
            linked = next(
                (t for line in output.splitlines() for t in line.split()
                 if t.startswith("libpython")), "none",
            )
            add("libpython of the .so", linked.startswith(f"libpython{py}"),
                f"{linked} vs interpreter {py}",
                "rebuild: make -f makemakefiles && make all")
        except FileNotFoundError:
            pass

    return results
