#!/usr/bin/env python3
r"""Benchmark the simulator: what a run costs as the network and its traffic grow.

    python simulations/benchmark/benchmark.py                          # the default sweep
    python simulations/benchmark/benchmark.py --sizes 3x3x8,4x4x8 --intervals 1ms,100us --configs Gnpy --sim-time 1s
    python simulations/benchmark/benchmark.py --intervals 10ms --sim-time 1s --repeat 5 \
        --models logreg=ml/models/trained/logreg/<id>,svm=ml/models/trained/svm/<id>   # latency of the QoT check

Runs BenchmarkGrid, a grid of ROADMs, for every size (rows x columns x ports per node), client
send interval and config of omnetpp.ini, one at a time so that runs do not compete for the
machine. Each run simulates
--sim-time, 60 s by default: the default sweep takes hours, since a run costs real time in
proportion to its frames (--sim-time, --intervals and --sizes make it shorter). The QoT checks
all happen at t=0, so their latency needs no long run. --models adds runs with ML surrogates in
place of GNPy; models are not versioned: train them with `ons train`. Writes to
results/benchmark/<date>/ (or --out):

    summary.csv    one row per run, in the units of its column names
    report.md      the same as tables, with the machine and commit they were measured on
    samples/       the PerformanceMonitor's time series of each run
    decisions/     its QoT checks of each run: latency, active lightpaths, memory
    demands/       the demands of each size
"""

from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
from datetime import datetime
from pathlib import Path

import pandas as pd

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tests"))

from harness import SimulationFailed, run_scenario  # noqa: E402

TRAFFIC_START_S = 0.1  # omnetpp.ini: demands at t=0, clients from here on


def demands_xml(nodes: int, ports: int) -> str:
    """One 100G demand per pair of ports that BenchmarkGrid.ned joins, all at t=0."""
    half = ports // 2
    lines = ["<config>", '    <timeConfig startTime="0">']
    for i in range(nodes):
        for k in range(half):
            peer = (i + 1 + k * (nodes // 2) // half) % nodes
            lines.append(f'        <demand id="{i * half + k + 1}" src="transponder[{i}].{k}" '
                         f'dst="transponder[{peer}].{half + k}" rateGbps="100" />')
    return "\n".join([*lines, "    </timeConfig>", "</config>"]) + "\n"


def summarize(samples: pd.DataFrame, decisions: pd.DataFrame, process_s: float) -> dict:
    """The run's row, from its samples, its QoT checks and the duration of its whole process."""
    first, last = samples.iloc[0], samples.iloc[-1]
    # Provisioning happens at t=0, after the first sample; the rest up to here is idle
    traffic = samples[samples.sim_time_s <= TRAFFIC_START_S + 1e-9].iloc[-1]
    window_s = last.sim_time_s - traffic.sim_time_s
    window_wall_s = last.wall_s - traffic.wall_s
    tx_frames = last.tx_frames - traffic.tx_frames
    return {
        "active_lightpaths": int(samples.active_lightpaths.max()),
        "sim_time_s": last.sim_time_s,
        "real_time_s": process_s,
        # everything outside the event loop: loading, building the network, writing results
        "startup_s": process_s - (last.wall_s - first.wall_s),
        "provisioning_s": traffic.wall_s - first.wall_s,
        "traffic_s": window_wall_s,
        "cpu_s": last.cpu_s,
        "line_frames": int(tx_frames),
        "delivered_frames": int(last.rx_frames - traffic.rx_frames),
        # below 100 by the frames in flight at the end; much below, lightpaths are failing
        "delivered_pct": 100 * (last.rx_frames - traffic.rx_frames) / tx_frames if tx_frames else float("nan"),
        "line_kfps": tx_frames / window_s / 1e3,
        "line_gbps": (last.tx_bits - traffic.tx_bits) / window_s / 1e9,
        # real seconds per simulated second with traffic: up to 1 keeps pace in emulation
        "slowdown": window_wall_s / window_s,
        "frames_per_real_s": tx_frames / window_wall_s,
        "events_per_real_s": (last.events - traffic.events) / window_wall_s,
        "network_rss_mb": first.rss_mb,
        # what the traffic adds as it runs; it keeps growing with the simulated time if something accumulates
        "traffic_rss_growth_mb": last.rss_mb - traffic.rss_mb,
        "peak_rss_mb": last.peak_rss_mb,
        # one QoT check per candidate lightpath; nan with no evaluator
        "qot_checks": len(decisions),
        "decision_mean_ms": decisions.decision_us.mean() / 1e3,
        "decision_p95_ms": decisions.decision_us.quantile(0.95) / 1e3,
    }


def run_case(rows: int, cols: int, ports: int, interval: str, config: str, sim_time: str, out: Path, repetition: int,
             timeout: float | None, model: Path | None = None) -> dict:
    """Runs a config of omnetpp.ini or, given a model, the Surrogate config with it (config is then its name)."""
    nodes, grid = rows * cols, f"{rows}x{cols}"
    demands = out / "demands" / f"{grid}x{ports}.xml"
    demands.write_text(demands_xml(nodes, ports))
    case = {"config": config, "grid": grid, "nodes": nodes, "ports_per_node": ports, "lightpaths": nodes * (ports // 2),
            "send_interval": interval, "repetition": repetition}
    with tempfile.TemporaryDirectory() as sandboxes:
        start = time.perf_counter()
        run = run_scenario(HERE, "Surrogate" if model else config, parent_dir=sandboxes, timeout=timeout, extra_args=(
            f"--sim-time-limit={sim_time}",
            "--*.performanceMonitor.sampleInterval=100ms",
            f"--*.rows={rows}",
            f"--*.cols={cols}",
            f"--*.portsPerNode={ports}",
            f"--**.host[*].cli.sendInterval={interval}",
            f'--*.trafficGenerator.configuration=xmldoc("{demands}")',
            *([f'--*.controller.mlModelPath="{model}"'] if model else []),
        ))
        process_s = time.perf_counter() - start
        name = f"{config}_{grid}x{ports}_{interval}_{repetition}.csv"
        results = Path(run.sandbox) / "results"
        samples_file = shutil.copy(results / "performance.csv", out / "samples" / name)
        decisions_file = shutil.copy(results / "qot_decisions.csv", out / "decisions" / name)
    return {**case, **summarize(pd.read_csv(samples_file), pd.read_csv(decisions_file), process_s)}


def machine() -> str:
    cpu = platform.processor() or platform.machine()
    memory = ""
    try:
        cpu = next(l.split(":", 1)[1].strip() for l in open("/proc/cpuinfo") if l.startswith("model name"))
        memory = f", {os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') / 2**30:.0f} GiB RAM"
    except (OSError, StopIteration, ValueError):
        pass
    return f"{cpu}, {os.cpu_count()} CPUs{memory}, {platform.system()} {platform.release()}"


def commit() -> str:
    def git(*args: str) -> str:
        return subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True).stdout.strip()
    return (git("rev-parse", "--short", "HEAD") or "unknown") + (" + local changes" if git("status", "--porcelain") else "")


# summary column -> (heading, format), as the report shows it
LOAD = {"config": ("Config", "{}"), "grid": ("Grid", "{}"), "ports_per_node": ("Ports per node", "{}"),
        "active_lightpaths": ("Active lightpaths", "{}"),
        "line_kfps": ("Line frames (k/sim s)", "{:.0f}"), "line_gbps": ("Line bitrate (Gbit/s)", "{:.2f}"),
        "delivered_pct": ("Delivered (%)", "{:.1f}")}
TIME = {"sim_time_s": ("Simulated (s)", "{:.2f}"), "real_time_s": ("Real (s)", "{:.1f}"),
        "startup_s": ("Start-up (s)", "{:.1f}"), "provisioning_s": ("Provisioning (s)", "{:.2f}"),
        "traffic_s": ("Traffic (s)", "{:.2f}"), "peak_rss_mb": ("Peak memory (MB)", "{:.0f}")}
SPEED = {"slowdown": ("Real s per simulated s", "{:.1f}"), "frames_per_real_s": ("Frames per real s", "{:,.0f}"),
         "events_per_real_s": ("Events per real s", "{:,.0f}"), "network_rss_mb": ("Memory before demands (MB)", "{:.0f}"),
         "traffic_rss_growth_mb": ("Memory growth with traffic (MB)", "{:.1f}")}

DECISION = {"config": ("QoT evaluator", "{}"), "grid": ("Grid", "{}"), "ports_per_node": ("Ports per node", "{}"),
            "active_lightpaths": ("Active lightpaths", "{}"), "qot_checks": ("QoT checks", "{:.0f}"), "decision_mean_ms": ("Latency, mean (ms)", "{:,.3f}"),
            "decision_p95_ms": ("Latency, p95 (ms)", "{:,.3f}"), "line_kfps": LOAD["line_kfps"], "line_gbps": LOAD["line_gbps"],
            "sim_time_s": TIME["sim_time_s"], "real_time_s": TIME["real_time_s"], "peak_rss_mb": TIME["peak_rss_mb"]}


def table(rows: pd.DataFrame, columns: dict) -> str:
    lines = ["| " + " | ".join(heading for heading, _ in columns.values()) + " |", "|" + "---|" * len(columns)]
    for _, row in rows.iterrows():
        lines.append("| " + " | ".join(fmt.format(row[c]) for c, (_, fmt) in columns.items()) + " |")
    return "\n".join(lines)


def report(summary: pd.DataFrame, failures: list[str]) -> str:
    keys = ["config", "grid", "nodes", "ports_per_node", "lightpaths", "send_interval"]
    repetitions = int(summary.repetition.max())
    rows = summary.drop(columns="repetition").groupby(keys, sort=False).median().reset_index()
    for column in ("active_lightpaths", "nodes"):
        rows[column] = rows[column].astype(int)
    parts = [
        "# Simulator benchmark: grid of ROADMs",
        f"{machine()}. Commit {commit()}. {datetime.now():%Y-%m-%d %H:%M}. "
        + (f"Median of {repetitions} runs." if repetitions > 1 else "One run per case."),
        "## Load, time and memory",
        table(rows, {**LOAD, **TIME}),
        "Real time is the whole process: start-up, provisioning, the client traffic and an idle rest. Provisioning "
        "sets up every lightpath at t=0. Frames and bitrate count what the line transmitters send, both "
        f"directions, while the clients send (from {TRAFFIC_START_S:g} s).",
        "## Speed while the clients send",
        table(rows, {**LOAD, **SPEED}),
        "Up to 1 real second per simulated second keeps pace with the real-time scheduler.",
    ]
    checked = rows[rows.qot_checks > 0]
    if len(checked):
        parts += [
            "## Decision latency of the QoT check",
            table(checked, DECISION),
            "Real time the controller takes to check one candidate lightpath, without the logging of the QoT module, over "
            "the checks of a run (at t=0, while the network fills up). GNPy recomputes the whole network each time; a "
            "surrogate scores the candidate alone. decisions/ has every check with the lightpaths then active.",
        ]
    short = rows[rows.active_lightpaths < rows.lightpaths]
    if len(short):
        parts.append("**Not every lightpath was set up:** " + ", ".join(
            f"{r.config} {r.grid}x{r.ports_per_node} {r.active_lightpaths}/{r.lightpaths}" for r in short.itertuples()) + ".")
    if failures:
        parts.append("## Runs with no result\n\n" + "\n".join(f"- {f}" for f in failures))
    return "\n\n".join(parts) + "\n"


def size(text: str) -> tuple[int, int, int]:
    try:
        rows, cols, ports = (int(v) for v in text.split("x"))
    except ValueError:
        raise argparse.ArgumentTypeError(f"expected ROWSxCOLSxPORTS, got '{text}'") from None
    if rows < 2 or cols < 2 or ports < 2 or ports % 2:
        raise argparse.ArgumentTypeError(f"'{text}': at least 2 rows and columns, and an even number of ports")
    return rows, cols, ports


def model(text: str) -> tuple[str, Path]:
    name, _, path = text.partition("=")
    if not name or not (Path(path) / "model.onnx").is_file():
        raise argparse.ArgumentTypeError(f"'{text}': expected NAME=DIR, with the model.onnx that `ons train` writes in DIR")
    return name, Path(path).resolve()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sizes", type=lambda t: [size(s) for s in t.split(",")], metavar="RxCxP,...",
                        default="3x3x8,4x4x8,5x5x8,4x4x4,4x4x16",
                        help="rows x columns x ports per node; the default grows the grid at 8 ports, then the "
                             "lightpaths of the 4x4 (default: %(default)s)")
    parser.add_argument("--intervals", type=lambda t: t.split(","), metavar="T,...", default="10ms,1ms",
                        help="client send intervals, OMNeT++ quantities (default: %(default)s)")
    parser.add_argument("--configs", type=lambda t: t.split(","), metavar="C,...", default="NoGnpy,Gnpy",
                        help="configs of omnetpp.ini (default: %(default)s)")
    parser.add_argument("--models", type=lambda t: dict(model(m) for m in t.split(",")), metavar="NAME=DIR,...", default={},
                        help="also run with these ML surrogates in place of GNPy (default: none)")
    parser.add_argument("--sim-time", default="60s", metavar="T",
                        help="simulated time of each run, over 100ms (default: %(default)s)")
    parser.add_argument("--repeat", type=int, default=1, help="runs per case; the report shows their median")
    parser.add_argument("--timeout", type=float, help="seconds after which a run is given up")
    parser.add_argument("--out", type=Path, help="output directory (default: results/benchmark/<date>)")
    args = parser.parse_args()

    out = (args.out or REPO / "results" / "benchmark" / f"{datetime.now():%Y%m%d_%H%M%S}").resolve()
    for folder in ("demands", "samples", "decisions"):
        (out / folder).mkdir(parents=True, exist_ok=True)

    results, failures = [], []
    cases = [(c, s, i, r) for c in [*args.configs, *args.models] for s in args.sizes for i in args.intervals
             for r in range(1, args.repeat + 1)]
    for done, (config, (rows, cols, ports), interval, repetition) in enumerate(cases, 1):
        label = f"{config} {rows}x{cols}x{ports} {interval}" + (f" #{repetition}" if args.repeat > 1 else "")
        try:
            row = run_case(rows, cols, ports, interval, config, args.sim_time, out, repetition, args.timeout,
                           args.models.get(config))
        except subprocess.TimeoutExpired:
            failures.append(f"{label}: over {args.timeout:g} s")
        except SimulationFailed as error:
            failures.append(f"{label}: {str(error).strip().splitlines()[-1]}")
        else:
            results.append(row)
            # after every run, so that a stopped sweep keeps what it measured
            pd.DataFrame(results).to_csv(out / "summary.csv", index=False)
            print(f"[{done}/{len(cases)}] {label}: {row['active_lightpaths']} lightpaths, "
                  f"{row['line_gbps']:.2f} Gbit/s, {row['real_time_s']:.1f} s, {row['peak_rss_mb']:.0f} MB", flush=True)
            continue
        print(f"[{done}/{len(cases)}] {failures[-1]}", flush=True)

    if results:
        (out / "report.md").write_text(report(pd.DataFrame(results), failures))
        print("\n" + (out / "report.md").read_text())
    print(f"Written to {out}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
