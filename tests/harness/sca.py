"""Parser for OMNeT++ ``.sca`` result files (format version 3).

Only what the tests need: ``scalar`` lines, the ``field`` lines of ``statistic`` blocks
(stored as ``<statistic>:<field>``, e.g. ``endToEndDelay:histogram:count``), ``itervar``
lines and the run attributes.
"""

from __future__ import annotations

import math
import re
import shlex
from dataclasses import dataclass, field


def _number(text: str) -> float:
    try:
        return float(text)
    except ValueError:
        return math.nan


@dataclass
class Scalars:
    """Scalar values of one run, keyed by ``(module, name)``."""

    values: dict[tuple[str, str], float] = field(default_factory=dict)
    itervars: dict[str, str] = field(default_factory=dict)
    attrs: dict[str, str] = field(default_factory=dict)

    def get(self, module: str, name: str) -> float:
        try:
            return self.values[(module, name)]
        except KeyError:
            near = sorted(n for (m, n) in self.values if m == module)
            raise KeyError(f"no scalar {name!r} on {module!r}; that module records: {near}") from None

    def match(self, module_glob: str, name: str) -> dict[str, float]:
        """``{module: value}`` for every module matching ``module_glob`` that records ``name``.

        Only ``*`` is a wildcard, so module indices like ``app[0]`` match literally.
        """
        pattern = re.compile(".*".join(re.escape(part) for part in module_glob.split("*")) + r"\Z")
        return {m: v for (m, n), v in self.values.items() if n == name and pattern.match(m)}

    def module(self, module: str) -> dict[str, float]:
        """Every scalar of one module, ``{name: value}``."""
        return {n: v for (m, n), v in self.values.items() if m == module}


def parse_sca(path: str) -> Scalars:
    result = Scalars()
    statistic: tuple[str, str] | None = None
    with open(path) as f:
        for line in f:
            if not line.strip():
                continue
            parts = shlex.split(line)
            kind = parts[0]
            if kind == "scalar" and len(parts) >= 4:
                statistic = None
                result.values[(parts[1], parts[2])] = _number(parts[3])
            elif kind == "statistic" and len(parts) >= 3:
                statistic = (parts[1], parts[2])
            elif kind == "field" and statistic is not None and len(parts) >= 3:
                module, name = statistic
                result.values[(module, f"{name}:{parts[1]}")] = _number(parts[2])
            elif kind == "itervar" and len(parts) >= 3:
                result.itervars[parts[1]] = parts[2]
            elif kind == "attr" and statistic is None and len(parts) >= 3:
                result.attrs[parts[1]] = parts[2]
            elif kind in ("run", "vector", "par", "config", "bin"):
                if kind != "bin":
                    statistic = None
    return result
