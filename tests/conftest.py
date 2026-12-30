"""Fixtures shared by the scenario and validation tests.

A test module sits next to its scenario's ``omnetpp.ini``. ``sim(config, run=None)`` runs
that ini's config once per session (per xdist worker) and returns a :class:`harness.SimRun`;
every test of a config reuses the run, so a scenario costs one simulation however many
checks it has. ``sim(config, scenario=<dir>)`` runs another directory's ini.

Run with ``-n auto --dist loadgroup``: every test is in an xdist group, so the tests of one
config share a worker and its run. By default the group is the test module; a module can
spread its configs over workers with ``pytest.mark.xdist_group``.
"""

from __future__ import annotations

import importlib.util
import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from harness import SimRun, SimulationFailed, SimulationUnavailable, run_scenario  # noqa: E402


def pytest_addoption(parser):
    parser.addoption("--runslow", action="store_true", default=False, help="also run the tests marked slow")


# tryfirst: xdist's own hook turns the xdist_group marks into node ids, so ours must come before
@pytest.hookimpl(tryfirst=True)
def pytest_collection_modifyitems(config, items):
    for item in items:
        if item.get_closest_marker("xdist_group") is None:
            item.add_marker(pytest.mark.xdist_group(item.module.__name__))
    if not config.getoption("--runslow"):
        skip_slow = pytest.mark.skip(reason="slow: run with --runslow")
        for item in items:
            if "slow" in item.keywords:
                item.add_marker(skip_slow)
    if importlib.util.find_spec("gnpy") is not None:
        return
    skip = pytest.mark.skip(reason="gnpy is not installed in this Python (run tools/env/install.sh, then source setenv)")
    for item in items:
        if "gnpy" in item.keywords:
            item.add_marker(skip)


@pytest.fixture(scope="session")
def _runs(tmp_path_factory):
    """Runs of the session, by (scenario directory, config, run)."""
    cache: dict[tuple[str, str, int | None], SimRun] = {}
    errors: dict[tuple[str, str, int | None], BaseException] = {}
    parent = str(tmp_path_factory.mktemp("sandboxes"))

    def _run(scenario: str, config: str, run: int | None) -> SimRun:
        key = (scenario, config, run)
        if key in errors:
            raise errors[key]
        if key not in cache:
            try:
                cache[key] = run_scenario(scenario, config, run, parent_dir=parent)
            except SimulationUnavailable as e:
                pytest.skip(str(e))
            except SimulationFailed as e:
                # remember it, so the other tests of this config fail fast with the same message
                errors[key] = pytest.fail.Exception(str(e))
                raise errors[key] from None
        return cache[key]

    return _run


@pytest.fixture(scope="module")
def sim(request, _runs):
    """``sim(config="General", run=None, scenario=None)``: the scenario is the test module's directory."""
    here = str(request.path.parent)

    def _sim(config: str = "General", run: int | None = None, scenario: str | None = None) -> SimRun:
        return _runs(os.path.abspath(scenario or here), config, run)

    return _sim
