"""Fixtures for the GNPy-vs-simulator validation.

Each scenario has two session-scoped fixtures, one per side of the comparison:

* ``sim_results`` / ``roadm_sim_results``: run the OMNeT++ scenario (``transmission/``,
  ``roadm/``) through the shared harness (``tests/conftest.py``) and parse its QoT export
  from the sandbox.
* ``gnpy_reference`` / ``roadm_gnpy_reference``: run GNPy standalone on the same
  equipment catalog.

The ``roadm_`` pair covers ``roadm/``: the same span between two ROADMs.
``roadm_power_sim_results`` is its PowerMode config.

Both sides skip (rather than fail) when their toolchain is absent.
"""

from __future__ import annotations

import os
import shutil

import pytest

from gnpy_reference import run_gnpy
from sim_results import load_sim_results

HERE = os.path.dirname(os.path.abspath(__file__))
SCENARIO_DIR = os.path.join(HERE, "transmission")
ROADM_SCENARIO_DIR = os.path.join(HERE, "roadm")
EQPT = os.path.join(SCENARIO_DIR, "eqpt_config.json")


def _require_gnpy():
    if shutil.which("gnpy-transmission-example") is None:
        pytest.skip("gnpy-transmission-example not on PATH (activate the repo venv)")


@pytest.fixture(scope="session")
def transmission_run(_runs):
    return _runs(SCENARIO_DIR, "General", None)


@pytest.fixture(scope="session")
def sim_results(transmission_run):
    return load_sim_results(transmission_run.qot_dir)


@pytest.fixture(scope="session")
def gnpy_reference():
    _require_gnpy()
    return run_gnpy(eqpt=EQPT)


def _roadm_gnpy(eqpt: str):
    _require_gnpy()
    return run_gnpy(
        eqpt=eqpt,
        topology=os.path.join(ROADM_SCENARIO_DIR, "roadm_example_network.json"),
        # GNPy would otherwise add amplifiers the simulator network does not have
        extra_args=("--no-insert-edfas",),
    )


@pytest.fixture(scope="session")
def roadm_sim_results(_runs):
    return load_sim_results(_runs(ROADM_SCENARIO_DIR, "General", None).qot_dir)


@pytest.fixture(scope="session")
def roadm_gnpy_reference():
    return _roadm_gnpy(os.path.join(ROADM_SCENARIO_DIR, "eqpt_config.json"))


@pytest.fixture(scope="session")
def roadm_power_sim_results(_runs):
    return load_sim_results(_runs(ROADM_SCENARIO_DIR, "PowerMode", None).qot_dir)


@pytest.fixture(scope="session")
def roadm_power_gnpy_reference():
    """PowerMode uses transmission/'s power-mode catalog."""
    return _roadm_gnpy(EQPT)
