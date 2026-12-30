"""
Simulates a group of demand sets with GNPy and gathers a batch.

In two phases. First the demand sets are collected: either they are generated, one per
combination of (seed, arrival-rate, holding-time, duration), in
demand_generator/demands/<topology>/datasets/<RUN_ID>/, or existing ones are taken. Then
each one is simulated and its rows are stacked. The result is a single
ml_dataset/<RUN_ID>/ shaped like one giant run, plus a metadata.json with where it came
from.

Each row carries five extra columns (seed, holding_time, arrival_rate, duration and
demand, the folder of the demand set relative to its topology) that identify the run that
produced it. The ML block's converter carries them along untouched and training ignores
them, so they serve for diagnostics without polluting the model.

The network load (concurrent lightpaths in steady state) is arrival-rate x holding-time,
and it is only reached after 3-5 times holding-time: with a shorter duration, the run
ends before the network reaches its nominal load.

Used from `ons dataset`.
"""

from __future__ import annotations

import itertools
import json
import re
import shutil
import subprocess
import sys
from datetime import datetime
from pathlib import Path

import numpy as np

from demand_generator import DEMANDS_XML, generate, read_parameters

from ons import environment

CONFIG = "GNPy_Dataset_Generation"

MATRICES = ("link_occ", "link_gsnr", "link_ase", "link_nli")
EXTRA = ("seed", "holding_time", "arrival_rate", "duration", "demand")


def new_run_id() -> str:
    return datetime.now().strftime("%Y%m%d_%H%M%S")


def generate_grid(ned: Path, run_id: str, seeds: list[int], arrival_rates: list[float],
                  holding_times: list[float], durations: list[float]) -> list[Path]:
    """One demand set per combination, grouped in <topology>/datasets/<run_id>/."""
    group = environment.demands() / ned.stem / "datasets" / run_id
    combos = itertools.product(durations, arrival_rates, holding_times, seeds)
    return [generate(ned, d, rate, h, seed, parent=group) for d, rate, h, seed in combos]


def select(ned: Path, requested: str) -> list[Path]:
    """
    The existing demand sets named by --demands, relative to the topology's folder: single
    ids (003), ranges (001-012) or a whole group (datasets/<RUN_ID>). If any is missing, it
    fails before simulating anything.
    """
    base = environment.demands() / ned.stem
    folders, missing = [], []
    for entry in (p.strip() for p in requested.split(",") if p.strip()):
        bounds = re.fullmatch(r"(\d+)-(\d+)", entry)
        names = [f"{i:03d}" for i in range(int(bounds[1]), int(bounds[2]) + 1)] if bounds else [entry]
        for name in names:
            folder = base / name
            if (folder / DEMANDS_XML).is_file():
                folders.append(folder)
            elif folder.is_dir() and (
                group := sorted(c for c in folder.iterdir() if (c / DEMANDS_XML).is_file())
            ):
                folders += group
            else:
                missing.append(name)
    if missing:
        sys.exit(f"Not found in {base.relative_to(environment.root())}/: {', '.join(missing)}")
    return folders


def run_simulation(log: Path, duration: float, ned: Path, demands: Path, output: Path) -> bool:
    # sim-time-limit is overridden here: the .ini sets it to 100s, and if the demand set
    # lasted longer, the simulation would stop before running all of it.
    cmd, env = environment.command(CONFIG, ned, demands, output, (f"--sim-time-limit={duration:g}s",))
    with log.open("a") as f:
        f.write(f"\n{'=' * 70}\n{' '.join(cmd)}\n{'=' * 70}\n")
        f.flush()
        done = subprocess.run(
            cmd, cwd=environment.root(), env=env, stdout=f, stderr=subprocess.STDOUT
        )
    return done.returncode == 0


def git_commit() -> str:
    try:
        out = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=environment.root(),
            capture_output=True,
            text=True,
            check=True,
        )
        return out.stdout.strip()
    except Exception:
        return "unknown"


class Accumulator:
    """Collects the runs in memory and writes them as a single one."""

    def __init__(self) -> None:
        self.header: str | None = None
        self.rows: list[str] = []
        self.matrices: dict[str, list[np.ndarray]] = {m: [] for m in MATRICES}
        self.link_ids: str | None = None
        self.grid: list[dict] = []

    def add(self, run_dir: Path, params: dict) -> int:
        lines = (run_dir / "requests_and_globals.csv").read_text().splitlines()
        head, body = lines[0], lines[1:]

        if self.header is None:
            self.header = head + "," + ",".join(EXTRA)
            self.link_ids = (run_dir / "link_ids.txt").read_text()

        # sample_id is renumbered over the total: it is the index that aligns the CSV with
        # the .npy files, and if each run started at 0 the column would lie.
        suffix = "," + ",".join(str(params[k]) for k in EXTRA)
        for line in body:
            _, rest = line.split(",", 1)
            self.rows.append(f"{len(self.rows)},{rest}{suffix}")

        for name in MATRICES:
            matrix = np.load(run_dir / f"{name}.npy")
            if matrix.shape[0] != len(body):
                sys.exit(
                    f"Misaligned: {name}.npy has {matrix.shape[0]} rows "
                    f"and the CSV {len(body)}."
                )
            self.matrices[name].append(matrix)

        self.grid.append({**params, "rows": len(body)})
        return len(body)

    def write(self, dest: Path, run_id: str, topology_ned: Path, network_name: str,
              interrupted: bool = False) -> bool:
        """Writes the dataset. Returns False if there was nothing to write."""
        if not self.rows:
            return False

        dest.mkdir(parents=True, exist_ok=True)
        (dest / "requests_and_globals.csv").write_text(
            "\n".join([self.header, *self.rows]) + "\n"
        )
        for name in MATRICES:
            np.save(dest / f"{name}.npy", np.vstack(self.matrices[name]))
        (dest / "link_ids.txt").write_text(self.link_ids)

        labels = [r.split(",")[1] for r in self.rows]
        pos, neg = labels.count("1"), labels.count("0")

        (dest / "metadata.json").write_text(
            json.dumps(
                {
                    "run_id": run_id,
                    "created": datetime.now().isoformat(timespec="seconds"),
                    "git_commit": git_commit(),
                    "scenario": str(environment.SCENARIO),
                    "config": CONFIG,
                    # The topology it was generated with: without this, two batches from different
                    # topologies cannot be told apart once joined.
                    "topology": str(
                        topology_ned.relative_to(environment.root())
                        if topology_ned.is_relative_to(environment.root())
                        else topology_ned
                    ),
                    "network": network_name,
                    # True if it was stopped with Ctrl-C: the batch has fewer runs than requested, and
                    # nothing else would tell it from a complete one.
                    "interrupted": interrupted,
                    "runs": len(self.grid),
                    "rows": len(self.rows),
                    "balance": {"feasible": pos, "infeasible": neg},
                    "parameters": self.grid,
                },
                indent=2,
            )
            + "\n"
        )

        total = len(self.rows)
        print(f"\n  {total} rows from {len(self.grid)} runs")
        print(
            f"  balance: 1 = {pos} ({pos / total * 100:.1f}%)  |  "
            f"0 = {neg} ({neg / total * 100:.1f}%)"
        )
        return True


def discard_empty(dest: Path, run_id: str) -> None:
    """
    Deletes the folder of a batch that produced no data, keeping the log.

    Without this, a directory named after a RUN_ID remains that looks like a dataset and
    holds only the log: you could not tell it from a good one until you opened it.
    """
    log = dest / "simulation.log"
    if log.is_file():
        destination = dest.parent / f"{run_id}_incomplete.log"
        log.rename(destination)
        print(f"\nNo run produced data. The log is in {destination}")
    else:
        print("\nNo run produced data.")
    shutil.rmtree(dest, ignore_errors=True)


def run_batch(ned: Path, demands: list[Path], run_id: str) -> None:
    """Simulates each demand set and leaves the batch in ml_dataset/<run_id>/."""
    ini = environment.root() / environment.SCENARIO
    if not ini.is_file():
        sys.exit(f"Cannot find {ini}.")

    raw = environment.datasets()
    dest = raw / run_id
    dest.mkdir(parents=True, exist_ok=True)
    log = dest / "simulation.log"
    base = environment.demands() / ned.stem

    parameters = [read_parameters(d) for d in demands]
    # Each demand goes through GNPy; ~0.4 s measured on the TestML topology.
    estimate = sum(p["demands"] for p in parameters) * 0.4 / 60
    print(
        f"RUN_ID {run_id}  ·  topology {ned.stem}  ·  {len(demands)} demand sets  "
        f"·  ~{estimate:.0f} min estimated\n"
    )

    acc = Accumulator()
    interrupted = False

    try:
        for i, (folder, p) in enumerate(zip(demands, parameters), start=1):
            name = str(folder.relative_to(base))
            # The load (concurrent lightpaths in steady state) is rate*holding, but it is only
            # reached after 3-5 times holding: if duration is shorter, the run ends before the
            # network gets to that level.
            print(
                f"[{i:2d}/{len(demands):2d}] {name:<28} d={p['duration']:<5g} "
                f"λ={p['arrival_rate']:<5g} h={p['holding_time']:<5g} seed={p['seed']:<3} ",
                end="",
                flush=True,
            )

            environment.clear_raw_output()
            # Those from this batch's grid are already under its RUN_ID: it is not repeated.
            own = folder.parent == base / "datasets" / run_id
            output = environment.results() / "dataset" / run_id / (folder.name if own else name)
            if not run_simulation(log, p["duration"], ned, folder / DEMANDS_XML, output):
                print(f"FAILED — see {log}")
                continue
            if not (raw / "requests_and_globals.csv").is_file():
                print("no output — skipped")
                continue

            row = {k: p[k] for k in ("seed", "holding_time", "arrival_rate", "duration")}
            print(f"{p['demands']} demands → {acc.add(raw, {**row, 'demand': name})} rows")
            environment.clear_raw_output()

    except KeyboardInterrupt:
        interrupted = True
        print("\n\nInterrupted — saving what was generated so far.")

    finally:
        if acc.write(dest, run_id, ned, environment.network(ned), interrupted):
            print(f"\nDone: {dest}")
            print("\nTo convert and train:  ons import  &&  ons train")
        else:
            discard_empty(dest, run_id)
