"""
Where the generated demands go: <home>/demands/<topology>/<id>/.

Each folder is a demand set: the traffic (demands.xml) and the parameters that
produced it (parameters.yml). The id is the next free one in the folder that groups
them: 001, 002, ... By default that folder is the topology's, but whoever generates
many together can group them in another one.

<home> is $DEMAND_GENERATOR_HOME, or the working directory: the package is installed
in site-packages and cannot locate the repository on its own.
"""

import json
import os
from datetime import datetime
from pathlib import Path

from demand_generator.generator import (
    RATE_GBPS_VALUES,
    generate_events,
    read_transponders,
    write_config,
)

ENV_HOME = "DEMAND_GENERATOR_HOME"
DEMANDS_XML = "demands.xml"
PARAMETERS_YML = "parameters.yml"


def demands_dir() -> Path:
    home = Path(os.environ.get(ENV_HOME) or Path.cwd()).expanduser().resolve()
    return home / "demands"


def generate(ned: Path, duration: float, arrival_rate: float, holding_time: float,
             seed: int | None, parent: Path | None = None) -> Path:
    """
    Generates a demand set for the topology of the .ned in parent/<id>/ and returns
    that folder. Without parent, it goes to <home>/demands/<topology>/.
    """
    ned = Path(ned).resolve()
    transponders = read_transponders(ned)
    events = generate_events(transponders, duration, arrival_rate, holding_time, seed)

    demand_id, folder = _new_folder(Path(parent or demands_dir() / ned.stem))
    write_config(events, folder / DEMANDS_XML)
    _write_parameters(folder / PARAMETERS_YML, {
        "id": demand_id,
        "topology": ned.stem,
        "ned": str(ned),
        "created": datetime.now().isoformat(timespec="seconds"),
        "seed": seed,
        "duration": duration,
        "arrival_rate": arrival_rate,
        "holding_time": holding_time,
        "rates_gbps": RATE_GBPS_VALUES,
        "transponders": transponders,
        "demands": sum(1 for e in events if e[1] == "demand"),
    })
    return folder


def read_parameters(folder: Path) -> dict:
    lines = (Path(folder) / PARAMETERS_YML).read_text(encoding="utf-8").splitlines()
    return {key: json.loads(value) for key, value in (line.split(": ", 1) for line in lines)}


def _new_folder(parent: Path) -> tuple[str, Path]:
    parent.mkdir(parents=True, exist_ok=True)
    while True:
        ids = [int(d.name) for d in parent.iterdir() if d.is_dir() and d.name.isdigit()]
        demand_id = f"{max(ids, default=0) + 1:03d}"
        folder = parent / demand_id
        # mkdir without exist_ok: if another process took the same id, the next one is tried.
        try:
            folder.mkdir()
            return demand_id, folder
        except FileExistsError:
            continue


def _write_parameters(path: Path, parameters: dict) -> None:
    # Each value as JSON, which is valid YAML: the package stays free of dependencies.
    lines = [f"{key}: {json.dumps(value)}" for key, value in parameters.items()]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
