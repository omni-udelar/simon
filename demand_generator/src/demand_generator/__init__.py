"""Demand generator: arrival process → XML for the simulator."""

from demand_generator.generator import (
    RATE_GBPS_VALUES,
    generate_events,
    read_transponders,
    write_config,
)
from demand_generator.store import DEMANDS_XML, generate, read_parameters

__all__ = [
    "DEMANDS_XML",
    "RATE_GBPS_VALUES",
    "generate",
    "generate_events",
    "read_parameters",
    "read_transponders",
    "write_config",
]
