"""
Sets the cwd to the root of the ML block, so the tests can use relative paths such as
"configs/omnet_logreg.yml" from any directory. `test_paths.py` overrides this fixture
because the cwd is exactly what it tests.
"""

from __future__ import annotations

import os
from pathlib import Path

import pytest

ML_HOME = Path(__file__).resolve().parent.parent

os.environ.setdefault("LIGHTPATH_CLF_HOME", str(ML_HOME))


@pytest.fixture(autouse=True)
def _cwd_at_root(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.chdir(ML_HOME)
