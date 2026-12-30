"""
Path resolution of the ML block.

The configs declare the dataset, the models and the reports with relative paths. They are
anchored to `home()`: `$LIGHTPATH_CLF_HOME` if it is set, or the working directory, which
is the historical behavior. The variable points to the ML block, not to the repository
that contains it, so the block stays self-contained.
"""

from __future__ import annotations

import os
from pathlib import Path

ENV_HOME = "LIGHTPATH_CLF_HOME"

# Each version of the dataset in dataset/<RUN_ID>/, with the RUN_ID of the simulator batch
# it came from.
DATASETS = "dataset"
DATASET_CSV = "omnet_dataset.csv"


def home() -> Path:
    return Path(os.environ.get(ENV_HOME) or Path.cwd()).expanduser().resolve()


def resolve(path: str | Path, base: Path | None = None) -> Path:
    """Makes a relative path absolute, against `base` or against `home()`."""
    p = Path(path).expanduser()
    if p.is_absolute():
        return p.resolve()
    return ((base or home()) / p).resolve()


def dataset_csv(path: Path) -> Path:
    """
    The CSV `path` points to: the file itself, the folder of a version (dataset/<RUN_ID>/),
    or the folder of all of them, and then the most recent version.
    """
    if (path / DATASET_CSV).is_file():
        return path / DATASET_CSV
    versions = sorted(d for d in path.glob("*") if (d / DATASET_CSV).is_file()) if path.is_dir() else []
    return versions[-1] / DATASET_CSV if versions else path
