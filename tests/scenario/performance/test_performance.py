"""The PerformanceMonitor's samples, and the benchmark that is built on them (simulations/benchmark)."""

from __future__ import annotations

import importlib.util
import os
import xml.etree.ElementTree as ET

import pandas as pd
import pytest

from harness import REPO_ROOT

BENCHMARK = os.path.join(REPO_ROOT, "simulations", "benchmark")


def _samples(run) -> pd.DataFrame:
    return pd.read_csv(os.path.join(run.sandbox, "results", "performance.csv"))


def _decisions(run) -> pd.DataFrame:
    return pd.read_csv(os.path.join(run.sandbox, "results", "qot_decisions.csv"))


@pytest.fixture(scope="module")
def benchmark():
    spec = importlib.util.spec_from_file_location("benchmark", os.path.join(BENCHMARK, "benchmark.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_active_lightpaths_follow_the_demands(sim):
    samples = _samples(sim("Lifecycle"))
    active = {round(t, 2): n for t, n in zip(samples.sim_time_s, samples.active_lightpaths)}
    assert active[0.0] == 0, "the first sample precedes the demands"
    assert active[0.01] == active[0.04] == 2
    assert active[0.05] == active[0.1] == 3
    assert active[0.11] == active[0.2] == 2


def test_frames_are_counted_at_the_line(sim):
    run = sim("Lifecycle")
    last = _samples(run).iloc[-1]
    requests = run.scalar("host[0].cli", "packetSent:count")
    assert requests == run.scalar("host[0].cli", "packetReceived:count") == 50
    assert last.tx_frames == last.rx_frames == 2 * requests, "one frame per request and per response"
    # 1000 B of payload, plus the headers of LLC, Ethernet and OTN
    assert 1000 * 8 < last.tx_bits / last.tx_frames < 1100 * 8


def test_resources_are_measured(sim):
    samples = _samples(sim("Lifecycle"))
    assert samples.sim_time_s.iloc[-1] == pytest.approx(0.2)
    for column in ("wall_s", "cpu_s", "events", "peak_rss_mb", "tx_frames"):
        assert samples[column].is_monotonic_increasing, column
    assert samples.wall_s.iloc[-1] > samples.wall_s.iloc[0] > 0
    # Linux: the kernel updates the two counters separately, so allow them a small lag
    assert (samples.rss_mb > 10).all() and (samples.peak_rss_mb >= samples.rss_mb - 1).all()


@pytest.mark.parametrize("config", ["NoGnpy", pytest.param("Gnpy", marks=pytest.mark.gnpy)])
def test_benchmark_carries_its_whole_load(sim, benchmark, config):
    """Every lightpath is up and every client is answered, so its figures are those of a working network."""
    run = sim(config, scenario=BENCHMARK)
    row = benchmark.summarize(_samples(run), _decisions(run), process_s=1.0)
    assert row["active_lightpaths"] == 8
    # 8 clients, 10000 requests/s and as many responses
    assert row["line_kfps"] == pytest.approx(160, rel=0.02)
    assert row["delivered_pct"] > 98


@pytest.mark.gnpy
@pytest.mark.parametrize("config", ["Gnpy", "SurrogateDummy"])
def test_every_qot_check_is_timed(sim, config):
    """One row per candidate checked, by GNPy or by a surrogate, with the lightpaths it found active."""
    run = sim(config, scenario=BENCHMARK if config == "Gnpy" else None)
    decisions = _decisions(run)
    assert len(decisions) == run.scalar("controller", "qotDecisionTime:count") == 8
    assert list(decisions.active_lightpaths) == list(range(8)), "each check precedes its own lightpath"
    assert (decisions.decision_us > 0).all() and (decisions.rss_mb > 10).all()
    assert decisions.decision_us.mean() == pytest.approx(run.scalar("controller", "qotDecisionTime:mean"))
    # provisioning is what takes real time at t=0, and the checks are part of it
    samples = _samples(run)
    provisioning_s = samples.wall_s[samples.sim_time_s <= 0.01 + 1e-9].iloc[-1] - samples.wall_s.iloc[0]
    assert decisions.decision_us.sum() / 1e6 < provisioning_s


def test_without_an_evaluator_there_is_no_check(sim):
    assert _decisions(sim("Lifecycle")).empty


@pytest.mark.parametrize("nodes, ports", [(4, 4), (9, 8), (16, 4), (25, 16)])
def test_benchmark_demands_use_each_port_once(benchmark, nodes, ports):
    demands = ET.fromstring(benchmark.demands_xml(nodes, ports)).findall(".//demand")
    ends = [d.get(end) for d in demands for end in ("src", "dst")]
    assert len(ends) == len(set(ends)) == nodes * ports


def test_the_committed_demands_are_the_smallest_size(benchmark):
    with open(os.path.join(BENCHMARK, "demands.xml")) as f:
        committed = ET.canonicalize(f.read(), strip_text=True)
    assert committed == ET.canonicalize(benchmark.demands_xml(4, 4), strip_text=True)
