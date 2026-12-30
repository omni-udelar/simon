from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import yaml

from lightpath_clf import paths


@dataclass
class DataConfig:
    path: str
    target_column: str
    numeric_features: list[str]
    categorical_features: list[str]


@dataclass
class ModelConfig:
    name: str
    params: dict[str, Any] = field(default_factory=dict)
    param_grid: dict[str, Any] = field(default_factory=dict)


@dataclass
class TrainingConfig:
    test_size: float = 0.2
    cv_folds: int = 5
    search: bool = False
    search_type: str = "grid"


@dataclass
class EvaluationConfig:
    threshold: float = 0.5


@dataclass
class Config:
    data: DataConfig
    model: ModelConfig
    training: TrainingConfig
    evaluation: EvaluationConfig
    seed: int = 42
    output_dir: str = "models/trained/"
    reports_dir: str = "reports/"


def _deep_merge(base: dict, override: dict) -> dict:
    """Merge override into base recursively (override wins on conflicts)."""
    result = base.copy()
    for key, value in override.items():
        if key in result and isinstance(result[key], dict) and isinstance(value, dict):
            result[key] = _deep_merge(result[key], value)
        else:
            result[key] = value
    return result


def load_config(config_path: str | Path) -> Config:
    """Loads a model's YAML, merging it over the base config it declares."""
    config_path = Path(config_path).expanduser().resolve()
    raw = yaml.safe_load(config_path.read_text())

    defaults_path = raw.pop("defaults", None)
    if defaults_path:
        # The include is resolved relative to the YAML that declares it, not to the working
        # directory: that is how any include system works, and it lets the configs live in a
        # subdirectory of the project.
        base_path = paths.resolve(defaults_path, base=config_path.parent)
        base_raw = yaml.safe_load(base_path.read_text())
        raw = _deep_merge(base_raw, raw)

    return _dict_to_config(raw)


def _dict_to_config(raw: dict) -> Config:
    # The dataset and the output directories are *workspace* paths, not includes: they are
    # anchored to the root of the ML block (paths.home()), not to the YAML or the cwd.
    data = dict(raw["data"])
    data["path"] = str(paths.dataset_csv(paths.resolve(data["path"])))

    return Config(
        data=DataConfig(**data),
        model=ModelConfig(**raw["model"]),
        training=TrainingConfig(**raw.get("training", {})),
        evaluation=EvaluationConfig(**raw.get("evaluation", {})),
        seed=raw.get("seed", 42),
        output_dir=str(paths.resolve(raw.get("output_dir", "models/trained"))),
        reports_dir=str(paths.resolve(raw.get("reports_dir", "reports"))),
    )


def apply_overrides(cfg: Config, overrides: dict[str, Any]) -> Config:
    """Apply flat key=value overrides from CLI (e.g. {'model.params.C': 10})."""
    raw = _config_to_dict(cfg)
    for dotted_key, value in overrides.items():
        keys = dotted_key.split(".")
        node = raw
        for k in keys[:-1]:
            node = node.setdefault(k, {})
        node[keys[-1]] = value
    return _dict_to_config(raw)


def _config_to_dict(cfg: Config) -> dict:
    import dataclasses
    return dataclasses.asdict(cfg)
