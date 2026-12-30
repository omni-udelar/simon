"""
The features the simulator computes for each candidate lightpath.

It is the closed catalog every model draws from: each one uses all of them or a subset,
never others. It mirrors `CandidateFeatures` (`src/mlbridge/MLBridge.h`) and the dict
`MLBridge::predictFeasibility` builds; if the simulator changes, this changes with it.

Values arrive raw, in the units given here: scaling or encoding them is the model's job,
not the simulator's.
"""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class Feature:
    kind: str                                 # "float" | "int" | "string"
    description: str
    bounds: tuple[float, float] | None = None


FEATURES: dict[str, Feature] = {
    "length_km": Feature("float", "total length of the route, in km"),
    "hops": Feature("int", "hops of the route"),
    "rate_gbps": Feature("float", "requested rate, in Gbps"),
    "num_slots": Feature("int", "12.5 GHz slots assigned"),
    "start_slot": Feature("int", "first slot of the assigned block"),
    "launch_power_dbm": Feature("float", "launch power, in dBm"),
    "occ_max_net": Feature("float", "occupancy of the most loaded link, as a fraction", (0.0, 1.0)),
    "slots_used_net": Feature("int", "slots occupied in the whole network"),
    "modulation_format": Feature("string", "QPSK, 8QAM, 16QAM or BPSK"),
}


def validate(features: list[str]) -> None:
    """Fails if a feature is not in the catalog: the simulator will not send it."""
    unknown = [f for f in features if f not in FEATURES]
    if unknown:
        raise ValueError(
            f"Features outside the simulator's contract: {unknown}. "
            f"Available: {', '.join(FEATURES)}"
        )
