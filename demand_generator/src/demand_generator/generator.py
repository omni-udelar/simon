"""
Generation of demands for optical network simulations.

A Poisson arrival process with exponential holding times, written to the XML the
simulator reads. It knows nothing about the simulator: the topology and the
destination come as arguments.
"""

import random
import re
import xml.etree.ElementTree as ET
from pathlib import Path


# The line rates of the built-in OpenROADM modes: the controller serves no other without a mode catalogue
RATE_GBPS_VALUES = [100, 200, 300, 400]


def read_transponders(ned_file: Path):
    ned_content = ned_file.read_text(encoding="utf-8")

    transponders = re.findall(
        r"^\s*(transponder_\d+)\s*:\s*OpticalTransponder\s*\{",
        ned_content,
        flags=re.MULTILINE,
    )

    if len(transponders) < 2:
        raise RuntimeError(
            "At least two OpticalTransponder modules are required"
        )

    return transponders


def generate_events(transponders, duration: float, arrival_rate: float, mean_holding_time: float, seed: int = None):
    if seed is not None:
        random.seed(seed)

    if arrival_rate < 0.0:
        raise ValueError("arrival_rate must be greater than or equal to 0")

    if arrival_rate == 0.0:
        return []

    events = []
    current_time = 0.0
    demand_id = 1

    while True:
        interarrival_time = random.expovariate(arrival_rate)
        current_time += interarrival_time

        if current_time > duration:
            break

        source, destination = random.sample(transponders, 2)
        rate_gbps = random.choice(RATE_GBPS_VALUES)

        events.append(
            (
                current_time,
                "demand",
                demand_id,
                source,
                destination,
                rate_gbps,
            )
        )

        holding_time = random.expovariate(1.0 / mean_holding_time)
        departure_time = current_time + holding_time

        if departure_time <= duration:
            events.append(
                (
                    departure_time,
                    "offDemand",
                    demand_id,
                    None,
                    None,
                    None,
                )
            )

        demand_id += 1

    events.sort(key=lambda event: event[0])
    return events


def write_config(events, output_file: Path):
    root = ET.Element("config")

    for (
        event_time,
        event_type,
        demand_id,
        source,
        destination,
        rate_gbps,
    ) in events:
        time_config = ET.SubElement(
            root,
            "timeConfig",
            startTime=f"{event_time:.6f}",
        )

        if event_type == "demand":
            ET.SubElement(
                time_config,
                "demand",
                id=str(demand_id),
                src=source,
                dst=destination,
                rateGbps=str(rate_gbps),
            )
        else:
            ET.SubElement(
                time_config,
                "offDemand",
                id=str(demand_id),
            )

    tree = ET.ElementTree(root)
    ET.indent(tree, space="    ")

    output_file.parent.mkdir(parents=True, exist_ok=True)
    tree.write(
        output_file,
        encoding="utf-8",
        xml_declaration=True,
    )
