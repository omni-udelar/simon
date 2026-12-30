"""
Tests of path resolution: it is what lets the ML block work from any directory, and be used
on its own outside the repository.

These tests deliberately disable the fixture that sets the cwd, because what they check is
precisely what happens when the cwd is another one.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from lightpath_clf import paths
from lightpath_clf.config import load_config

ML_HOME = Path(__file__).resolve().parent.parent
CONFIGS = ML_HOME / "configs"


@pytest.fixture(autouse=True)
def _cwd_at_root():
    """Overrides the conftest fixture: here the cwd is part of what is tested."""
    return None


def test_home_comes_from_the_variable(monkeypatch, tmp_path):
    monkeypatch.setenv(paths.ENV_HOME, str(tmp_path))
    assert paths.home() == tmp_path.resolve()


def test_home_falls_back_to_cwd_without_the_variable(monkeypatch, tmp_path):
    monkeypatch.delenv(paths.ENV_HOME, raising=False)
    monkeypatch.chdir(tmp_path)
    assert paths.home() == tmp_path.resolve()


def test_resolve_keeps_absolute_paths(tmp_path):
    assert paths.resolve(tmp_path) == tmp_path.resolve()


def test_defaults_resolves_against_the_yaml(monkeypatch, tmp_path):
    """
    The case that used to break: `defaults: omnet.yml` must be looked up next to the YAML
    that declares it, not in the working directory.
    """
    monkeypatch.chdir(tmp_path)
    monkeypatch.setenv(paths.ENV_HOME, str(ML_HOME))

    cfg = load_config(CONFIGS / "omnet_svm.yml")

    # the inheritance brought what the base config declares
    assert cfg.data.target_column == "feasible"
    assert "length_km" in cfg.data.numeric_features
    assert len(cfg.data.numeric_features) + len(cfg.data.categorical_features) == 9
    # and the model config's own values took precedence
    assert cfg.model.name == "svm"


def test_config_paths_become_absolute(monkeypatch, tmp_path):
    monkeypatch.chdir(tmp_path)
    monkeypatch.setenv(paths.ENV_HOME, str(ML_HOME))

    cfg = load_config(CONFIGS / "omnet_svm.yml")

    for path in (cfg.data.path, cfg.output_dir, cfg.reports_dir):
        assert Path(path).is_absolute()
        # anchored to the ML block, not to the cwd
        assert Path(path).is_relative_to(ML_HOME)
