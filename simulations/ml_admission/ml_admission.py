#!/usr/bin/env python3
r"""ML-assisted admission: dataset, training and evaluation, from the demands to the report.

    python simulations/ml_admission/ml_admission.py                      # the whole study
    python simulations/ml_admission/ml_admission.py --train-seeds 1,2 --test-seeds 101 --loads 1    # a short trial

On topologies/input/TestML.yml, where each degree carries at most four channels, with Poisson
demands of 100 to 400 Gb/s over 100 s:

1. GNPy labels the candidates of the training seeds (--jobs runs at a time).
2. LogReg and SVM are trained on them.
3. The test seeds run one at a time, because their decision latency is measured: in shadow
   mode (GNPy decides, both models score the same candidates), then with each model in place
   of GNPy, at --threshold.
4. report.md and summary.json gather the results.

Run it inside the SimON environment (an opp_env shell with simon, or source setenv), with the
simulator built from this code: it stops at once if 'ons doctor' finds a problem. Latencies
depend on the machine: compare them only with others measured on the same one, with nothing
else running.

Everything goes to results/ml_admission (or --out). Finished runs are kept: run it again to
continue an interrupted study, and delete the folder to start over.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import pandas as pd

from demand_generator import RATE_GBPS_VALUES, generate_events, read_transponders, write_config
from ons import environment
from ons.topology import generate_ned

DURATION_S = 100.0
HOLDING_S = 8.0
MODELS = ("logreg", "svm")
TAUS = np.round(np.arange(0.05, 0.951, 0.05), 2)
# The route and the operational mode of a candidate
ROUTE_MODE = ["req_src", "req_dst", "req_path_length_km", "req_path_hops",
              "req_rate_gbps", "req_modulation", "req_num_slots"]
VECTOR = re.compile(r"^vector (\d+) \S+ qotDecisionTime(?::vector)?\b")


def numbers(text: str) -> list[int]:
    """'1-3,7' -> [1, 2, 3, 7]"""
    out: list[int] = []
    for part in text.split(","):
        first, _, last = part.partition("-")
        out += range(int(first), int(last or first) + 1)
    return out


# ---- Simulation ---------------------------------------------------------------------------


class Study:
    def __init__(self, out: Path) -> None:
        self.out = out
        self.ned = generate_ned(environment.topology_yaml("TestML"))   # an old one may have other limits
        self.models: dict[str, Path] = {}

    def demands(self, seed: int, load: int) -> Path:
        path = self.out / "demands" / f"s{seed}_l{load}.xml"
        if not path.is_file():
            path.parent.mkdir(parents=True, exist_ok=True)
            write_config(generate_events(read_transponders(self.ned), DURATION_S, float(load), HOLDING_S, seed), path)
        return path

    def folder(self, mode: str, seed: int, load: int) -> Path:
        return self.out / mode / f"s{seed}_l{load}"

    def simulate(self, mode: str, seed: int, load: int, threshold: float) -> None:
        """One run, in its own folder: the simulator writes ml_dataset/ to the working directory."""
        folder = self.folder(mode, seed, load)
        if (folder / "wall_s").is_file():
            return
        shutil.rmtree(folder, ignore_errors=True)
        extra = [f"--sim-time-limit={DURATION_S:g}s", "--cmdenv-express-mode=true",
                 "--**.controller.qotDecisionTime:vector.vector-recording=true", "--**.vector-recording=false"]
        if mode == "train":
            config = "GNPy_Dataset_Generation"
        elif mode == "shadow":
            config = environment.CONFIG_SHADOW
            both = ";".join(f"{m}={self.models[m]}" for m in MODELS)
            extra += [f'--*.controller.mlModelPath="{both}"',
                      f'--*.controller.mlShadowCsvPath="{folder / "shadow_evaluation.csv"}"']
        else:
            config = environment.CONFIG_INFERENCE
            extra += [f'--*.controller.mlModelPath="{self.models[mode]}"',
                      f"--*.controller.mlSurrogateThreshold={threshold}"]
        argv, env = environment.command(config, self.ned, self.demands(seed, load), folder, tuple(extra))
        start = time.perf_counter()
        with (folder / "log.txt").open("w") as log:
            code = subprocess.run(argv, cwd=folder, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
        wall = time.perf_counter() - start
        if code:
            sys.exit(f"{mode} seed {seed} load {load} failed: see {folder / 'log.txt'}")
        shutil.rmtree(folder / "qot", ignore_errors=True)   # GNPy's own log, hundreds of MB per run
        (folder / "wall_s").write_text(f"{wall:.2f}\n")
        print(f"  {mode:6s} seed {seed:<3d} load {load}  {wall:6.1f} s", flush=True)


def lightpath_clf(home: Path, *args: str) -> None:
    env = {**os.environ, "LIGHTPATH_CLF_HOME": str(home)}
    # this Python's package, whether or not its command is on PATH
    subprocess.run([sys.executable, "-c", "from lightpath_clf.cli import app; app()", *args],
                   cwd=environment.ml_block(), env=env, check=True)


def train(study: Study, runs: list[Path]) -> None:
    """Both models, on the candidates of these runs, in <out>/clf."""
    home = study.out / "clf"
    csv = home / "dataset" / "train" / "omnet_dataset.csv"
    if not csv.is_file():
        lightpath_clf(home, "import-omnet", *(str(r / "ml_dataset") for r in runs), "--out", str(csv))
    for model in MODELS:
        package = home / "models" / "trained" / model / "study"
        if not (package / "model.json").is_file():
            lightpath_clf(home, "train", "--config", str(environment.ml_block() / "configs" / f"omnet_{model}.yml"),
                          "--run-name", f"{model}/study", f"data.path={csv}")
        if not (package / "model.json").is_file():
            sys.exit(f"Training left no model in {package}.")
        study.models[model] = package


# ---- Results ------------------------------------------------------------------------------


def decision_times_ms(folder: Path) -> list[float]:
    ids, values = set(), []
    for path in folder.glob("*.vec"):
        for line in path.read_text().splitlines():
            if m := VECTOR.match(line):
                ids.add(m[1])
            elif line[:1].isdigit() and (fields := line.split("\t"))[0] in ids:
                values.append(float(fields[-1]) / 1e3)
    if not values:
        sys.exit(f"{folder}: no qotDecisionTime. Rebuild the simulator with 'make all'.")
    return values


def candidates(folder: Path) -> tuple[pd.DataFrame, float]:
    """The run's candidates, and the largest occupancy of a fiber span (access links left out)."""
    data = folder / "ml_dataset"
    df = pd.read_csv(data / "requests_and_globals.csv")
    links = (data / "link_ids.txt").read_text().split()
    spans = ["transponder" not in link for link in links]
    return df, float(np.load(data / "link_occ.npy")[:, spans].max())


def decisions(folder: Path) -> pd.DataFrame:
    return pd.read_csv(next(folder.glob("demand_decisions_*.csv"))).set_index("demand_id")


def summarize(study: Study, train_keys: list[tuple[int, int]], test_keys: list[tuple[int, int]], threshold: float) -> dict:
    labels = pd.concat([candidates(study.folder("train", *k))[0].gnpy_label for k in train_keys])
    test, occupancy, blocking, shadow = [], {}, [], []
    for seed, load in test_keys:
        folder = study.folder("shadow", seed, load)
        df, busiest = candidates(folder)
        test.append(df)
        occupancy[load] = max(occupancy.get(load, 0.0), busiest)
        d = decisions(folder)
        blocking.append(pd.DataFrame({"load": load, "seed": seed, "rate": d.rate_gbps, "RMSA": d.rejection_reason == "RMSA",
                                      "QoT": d.rejection_reason.astype(str).str.startswith("QOT")}))
        shadow.append(pd.read_csv(folder / "shadow_evaluation.csv"))
    test, blocking, shadow = (pd.concat(x, ignore_index=True) for x in (test, blocking, shadow))

    # How much the state of the network adds to the route and the mode
    test["margin"] = test.lp_osnr01nm_db - test.lp_required_osnr_db
    groups = test.groupby(ROUTE_MODE)
    spread = groups.margin.agg(lambda m: m.max() - m.min())[groups.size() > 1]
    majority = groups.gnpy_label.agg(lambda x: max(x.sum(), len(x) - x.sum())).sum() / len(test)

    # Mean over the seeds, as each is an independent run
    mean = lambda by: blocking.groupby([*by, "seed"])[["RMSA", "QoT"]].mean().groupby(by).mean()  # noqa: E731
    feasible = shadow.gnpy_feasible == 1
    models = {}
    for model in MODELS:
        p = shadow[f"{model}_prob"]
        differ = sum(int((decisions(study.folder(model, *k)).accepted != decisions(study.folder("shadow", *k)).accepted).sum())
                     for k in test_keys)
        models[model] = {
            "accuracy": float(((p >= threshold) == feasible).mean()),
            "false_accept_rate": float((p[~feasible] >= threshold).mean()),
            "false_reject_rate": float((p[feasible] < threshold).mean()),
            "false_accept_rate_max_over_tau": max(float((p[~feasible] >= t).mean()) for t in TAUS),
            "by_tau": {f"{t:.2f}": {"false_accept": float((p[~feasible] >= t).mean()),
                                    "false_reject": float((p[feasible] < t).mean())} for t in TAUS},
            "demands_decided_differently": differ,
        }
    latency = {}
    for name, mode in (("gnpy", "shadow"), *((m, m) for m in MODELS)):
        ms = np.concatenate([decision_times_ms(study.folder(mode, *k)) for k in test_keys])
        latency[name] = {"checks": len(ms), "mean_ms": float(ms.mean()), "p95_ms": float(np.percentile(ms, 95))}
    return {
        "train": {"candidates": len(labels), "feasible": float(labels.mean()), "runs": len(train_keys)},
        "test": {"candidates": len(test), "feasible": float(test.gnpy_label.mean()), "runs": len(test_keys),
                 "demands": len(blocking)},
        "blocking": {f"{load}": {f"{rate:g}": {k: float(v) for k, v in row.items()} for rate, row in t.droplevel("load").iterrows()}
                     for load, t in mean(["load", "rate"]).groupby("load")},
        "blocking_all_rates": {f"{load}": {k: float(v) for k, v in row.items()} for load, row in mean(["load"]).iterrows()},
        "max_span_occupancy": {f"{k}": v for k, v in sorted(occupancy.items())},
        "margin_spread_same_route_and_mode_db": {"max": float(spread.max()), "median": float(spread.median())},
        "label_given_by_route_and_mode": float(majority),
        "threshold": threshold,
        "models": models,
        "latency": latency,
    }


def machine() -> str:
    cpu = next((line.split(":")[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                if line.startswith("model name")), platform.processor())
    gib = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 2**30
    return f"{cpu}, {gib:.0f} GiB of memory"


def report(s: dict, commit: str) -> str:
    rates = list(next(iter(s["blocking"].values())))
    lines = [
        "# ML-assisted admission", "", f"Commit {commit}. {machine()}.", "",
        "| Set | Runs | Candidates | Feasible |", "|---|---|---|---|",
        *(f"| {k} | {s[k]['runs']} | {s[k]['candidates']} | {s[k]['feasible']:.1%} |" for k in ("train", "test")),
        "", f"Test demands: {s['test']['demands']}.", "", "## Blocking with GNPy, by cause (RMSA / QoT, mean of the test seeds)", "",
        "| Load λ [1/s] | " + " | ".join(f"{r}G" for r in rates) + " | All |", "|---" * (len(rates) + 2) + "|",
    ]
    for load, by_rate in s["blocking"].items():
        cells = [*by_rate.values(), s["blocking_all_rates"][load]]
        lines.append(f"| {load} | " + " | ".join(f"{c['RMSA']:.1%} / {c['QoT']:.1%}" for c in cells) + " |")
    spread = s["margin_spread_same_route_and_mode_db"]
    lines += [
        "", "## What feasibility depends on", "",
        "- Largest occupancy of a span: " + ", ".join(f"{v:.1%} (λ={k})" for k, v in s["max_span_occupancy"].items()),
        f"- OSNR margin of the same route and mode varies by at most {spread['max']:.3f} dB (median {spread['median']:.3f} dB)",
        f"- Route and mode alone give the label of {s['label_given_by_route_and_mode']:.2%} of the test candidates",
        "", f"## Models at τ = {s['threshold']:g}", "",
        "| Model | Accuracy | Infeasible accepted | Feasible rejected | Infeasible accepted, worst τ in 0.05–0.95 | Demands decided differently in place of GNPy |",
        "|---|---|---|---|---|---|",
        *(f"| {m} | {v['accuracy']:.2%} | {v['false_accept_rate']:.2%} | {v['false_reject_rate']:.2%} | "
          f"{v['false_accept_rate_max_over_tau']:.2%} | {v['demands_decided_differently']} of {s['test']['demands']} |"
          for m, v in s["models"].items()),
        "", "## Latency of the QoT check", "", "| Evaluator | Checks | Mean | p95 |", "|---|---|---|---|",
        *(f"| {m} | {v['checks']} | {v['mean_ms']:.3f} ms | {v['p95_ms']:.3f} ms |" for m, v in s["latency"].items()), "",
    ]
    return "\n".join(lines)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--train-seeds", type=numbers, default=numbers("1-10"))
    ap.add_argument("--test-seeds", type=numbers, default=numbers("101-105"))
    ap.add_argument("--loads", type=numbers, default=numbers("1-4"), help="arrival rates λ, in demands per second")
    ap.add_argument("--threshold", type=float, default=0.5, help="τ of the models in place of GNPy")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2), help="training runs at a time")
    ap.add_argument("--out", type=Path, default=environment.root() / "results" / "ml_admission")
    a = ap.parse_args()
    if set(a.train_seeds) & set(a.test_seeds):
        ap.error("a seed is in both the training and the test set")
    if set(RATE_GBPS_VALUES) != {100, 200, 300, 400}:
        sys.exit("The installed demand_generator is out of date: run 'sh tools/env/bootstrap.sh'.")

    # An old library runs without a warning, and its runs have no latencies
    if problems := [c for c in environment.diagnose() if not c.ok]:
        sys.exit("\n".join(f"{c.name}: {c.detail}. Fix: {c.fix}" for c in problems))

    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    options = {"train_seeds": a.train_seeds, "test_seeds": a.test_seeds, "loads": a.loads, "threshold": a.threshold,
               "topology": hashlib.sha256(environment.topology_yaml("TestML").read_bytes()).hexdigest()[:12]}
    saved = out / "options.json"
    if saved.is_file() and json.loads(saved.read_text()) != options:
        sys.exit(f"{out} holds a study with other options or another topology: choose another --out, or delete it.")
    saved.write_text(json.dumps(options) + "\n")

    study = Study(out)
    # the longest runs first, so that they do not trail alone
    train_keys = [(s, load) for load in sorted(a.loads, reverse=True) for s in a.train_seeds]
    test_keys = [(s, load) for load in a.loads for s in a.test_seeds]

    print(f"Training set: {len(train_keys)} runs, {a.jobs} at a time", flush=True)
    with ThreadPoolExecutor(a.jobs) as pool:
        list(pool.map(lambda k: study.simulate("train", *k, a.threshold), train_keys))
    train(study, [study.folder("train", *k) for k in sorted(train_keys)])
    print(f"Test set: {3 * len(test_keys)} runs, one at a time", flush=True)
    for key in test_keys:
        for mode in ("shadow", *MODELS):
            study.simulate(mode, *key, a.threshold)

    summary = summarize(study, train_keys, test_keys, a.threshold)
    commit = subprocess.run(["git", "describe", "--always", "--dirty"], cwd=environment.root(),
                            capture_output=True, text=True).stdout.strip()
    (out / "summary.json").write_text(json.dumps(summary, indent=1) + "\n")
    (out / "report.md").write_text(report(summary, commit))
    print(f"\n{(out / 'report.md').read_text()}\n{out / 'report.md'}")


if __name__ == "__main__":
    main()
