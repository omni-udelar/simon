"""Run one OMNeT++ scenario of ``tests/`` in a sandbox and load its results.

A scenario is a directory holding an ``omnetpp.ini`` (``tests/scenario/<topic>/``,
``tests/validation/<topic>/``), next to the test module that asserts it.

The simulator writes much of its output relative to the working directory, not to
``--result-dir``: the GNPy QoT CSVs (``gnpyOutputDir``), ``demand_decisions_*.csv``,
``topology_events.csv`` and ``ml_dataset.h5``.

So each run gets a sandbox: a temporary directory holding symlinks to the repo's
``simulations/``, ``src/`` and ``tests/``. ``opp_run`` starts there, sees the same relative paths as
from the repo root, and everything it writes lands in the sandbox. Runs never touch the
source tree and can run in parallel.
"""

from __future__ import annotations

import glob
import os
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from functools import cached_property

import pandas as pd

from harness.sca import Scalars, parse_sca

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
INET_ROOT = os.environ.get("INET_ROOT") or os.path.abspath(os.path.join(REPO_ROOT, "..", "inet-4.7.0"))
SIM_LIB = os.path.join(REPO_ROOT, "src", "optical_network")

# What the sandbox links to; everything else it holds is output of the run.
_LINKED = ("simulations", "src", "tests")

# src/controller/BaseController.cc logTopologyEvent()
_TOPOLOGY_EVENT_COLUMNS = [
    "time", "node", "resource", "cause", "severity", "link", "span", "state", "affected_demands", "classification",
]


class SimulationUnavailable(Exception):
    """The toolchain needed to run a scenario is missing: tests skip on it."""


class SimulationFailed(Exception):
    """``opp_run`` exited non-zero: tests fail on it."""


def _check_toolchain() -> None:
    if shutil.which("opp_run") is None:
        raise SimulationUnavailable("opp_run not on PATH: run inside 'opp_env shell'")
    if not glob.glob(os.path.join(REPO_ROOT, "src", "liboptical_network*.so")):
        raise SimulationUnavailable("src/liboptical_network.so is not built: run 'make all'")
    if not os.path.isdir(os.path.join(INET_ROOT, "src")):
        raise SimulationUnavailable(f"INET not found at {INET_ROOT} (set INET_ROOT)")


def make_sandbox(parent: str | None = None) -> str:
    root = tempfile.mkdtemp(prefix="sim-", dir=parent)
    for entry in _LINKED:
        os.symlink(os.path.join(REPO_ROOT, entry), os.path.join(root, entry))
    # The controllers write their CSVs under results/ and fail silently when it is missing.
    os.mkdir(os.path.join(root, "results"))
    return root


@dataclass
class SimRun:
    """The results of one run, all read lazily from its sandbox."""

    scenario: str  # the scenario directory, relative to the repo root
    config: str
    run: int | None
    sandbox: str
    stdout: str

    @cached_property
    def scalars(self) -> Scalars:
        files = sorted(glob.glob(os.path.join(self.sandbox, "sca", "*.sca")))
        if len(files) != 1:
            raise AssertionError(f"expected one .sca in {self.sandbox}/sca, found {files}")
        return parse_sca(files[0])

    @property
    def network(self) -> str:
        """The network's simple name, which prefixes every module path in the results."""
        return self.scalars.attrs["network"].rsplit(".", 1)[-1]

    @property
    def itervars(self) -> dict[str, str]:
        return self.scalars.itervars

    @property
    def controller(self) -> dict[str, float]:
        """Every scalar the controller records, ``{name: value}``."""
        return self.scalars.module(f"{self.network}.controller")

    def scalar(self, module: str, name: str) -> float:
        """Scalar ``name`` of ``module``, given relative to the network."""
        return self.scalars.get(f"{self.network}.{module}", name)

    def scalars_of(self, module_glob: str, name: str) -> dict[str, float]:
        """``{relative module: value}`` for modules matching ``module_glob`` (relative to the network)."""
        prefix = self.network + "."
        found = self.scalars.match(prefix + module_glob, name)
        return {m[len(prefix):]: v for m, v in found.items()}

    def pings(self, app: str) -> tuple[int, int]:
        """``(sent, replies received)`` of the PingApp ``app``, relative to the network."""
        return int(self.scalar(app, "pingTxSeq:count")), int(self.scalar(app, "pingRxSeq:count"))

    def _csv(self, pattern: str) -> pd.DataFrame | None:
        files = sorted(glob.glob(os.path.join(self.sandbox, pattern)))
        return pd.read_csv(files[0]) if files else None

    @cached_property
    def decisions(self) -> pd.DataFrame:
        """One row per demand the RMSA decided on (``RmsaController``)."""
        df = self._csv("results/demand_decisions_*.csv")
        if df is None:
            raise AssertionError(f"no demand_decisions CSV in {self.sandbox}/results")
        return df

    def accepted(self) -> dict[int, bool]:
        """``{demand_id: accepted}`` from the decisions CSV."""
        d = self.decisions
        return {int(i): str(a).lower() in ("1", "true") for i, a in zip(d["demand_id"], d["accepted"])}

    @cached_property
    def topology_events(self) -> pd.DataFrame:
        """Alarms, state changes and restorations; the controller writes the file on the first event."""
        df = self._csv("results/topology_events.csv")
        if df is None:
            return pd.DataFrame(columns=_TOPOLOGY_EVENT_COLUMNS)
        return df

    @property
    def qot_dir(self) -> str:
        return os.path.join(self.sandbox, "results", "qot")

    @cached_property
    def qot_lightpaths(self) -> pd.DataFrame:
        df = self._csv("results/qot/qot_lightpath_history_*.csv")
        if df is None:
            raise AssertionError(f"no qot_lightpath_history CSV in {self.qot_dir}")
        return df

    @cached_property
    def qot_history(self) -> pd.DataFrame:
        df = self._csv("results/qot/qot_history_*.csv")
        if df is None:
            raise AssertionError(f"no qot_history CSV in {self.qot_dir}")
        return df


def run_scenario(
    scenario: str | os.PathLike,
    config: str,
    run: int | None = None,
    extra_args: tuple[str, ...] = (),
    parent_dir: str | None = None,
    timeout: float | None = None,
) -> SimRun:
    """Run config ``config`` (and run ``run``) of ``<scenario>/omnetpp.ini``.

    ``scenario`` is the scenario directory, absolute or relative to the repo root. Configs
    with iteration variables expand to several runs: pass ``run`` to pick one, so each run
    gets its own sandbox and its own ``.sca``.
    """
    _check_toolchain()
    scenario = os.path.relpath(os.path.join(REPO_ROOT, scenario), REPO_ROOT)
    if scenario.startswith(".."):
        raise ValueError(f"scenario {scenario} is outside the repo")
    ini = os.path.join(scenario, "omnetpp.ini")
    if not os.path.isfile(os.path.join(REPO_ROOT, ini)):
        raise FileNotFoundError(f"no scenario ini {ini}")
    sandbox = make_sandbox(parent_dir)
    ned_path = ":".join(
        [os.path.join(REPO_ROOT, d) for d in ("simulations", "src", "tests")] + [os.path.join(INET_ROOT, "src")]
    )
    argv = [
        "opp_run",
        "-u", "Cmdenv",
        "-f", ini,
        "-c", config,
        "-n", ned_path,
        "-l", SIM_LIB,
        "-l", os.path.join(INET_ROOT, "src", "INET"),
        "--cmdenv-express-mode=true",
        "--cmdenv-stop-batch-on-error=true",
        "--**.vector-recording=false",
        f"--result-dir={os.path.join(sandbox, 'sca')}",
        *extra_args,
    ]
    if run is not None:
        argv[5:5] = ["-r", str(run)]
    proc = subprocess.run(argv, cwd=sandbox, capture_output=True, text=True, timeout=timeout)
    if proc.returncode != 0:
        raise SimulationFailed(
            f"opp_run {scenario} -c {config}"
            + (f" -r {run}" if run is not None else "")
            + f" failed (rc={proc.returncode}), sandbox {sandbox}:\n"
            + proc.stdout[-3000:]
            + proc.stderr[-3000:]
        )
    return SimRun(scenario=scenario, config=config, run=run, sandbox=sandbox, stdout=proc.stdout)
