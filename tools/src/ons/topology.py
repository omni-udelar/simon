"""
Generates the .ned of a network from its description in YAML.

The YAML gives only what cannot be deduced: nodes, links and physical parameters. The
amplifiers, the degrees of each node, the connecting fibers, the control wiring and the
positions in the drawing come from here. Example: topologies/input/TestML.yml.

    network = load(yaml)        reads, applies defaults and validates
    network = expand(network)   deduces the physical network
    write_ned(network, path)    writes it as .ned
"""

from __future__ import annotations

import json
import math
import re
from pathlib import Path

import yaml

from ons import environment

CATALOG = Path("simulations/shared/eqpt_config.json")

# Values of the fields the YAML does not name. They are those of TestML, the validated network.
BUILTIN_DEFAULTS = {
    "node": {"type": "roadm", "flexigrid": True, "channels_per_degree": 4, "variety": "default"},
    "transponder": {"client_ports": 1, "line_ports": 1, "odu_per_otu": 2, "sliceable": True},
    "amplifier": {"variety": "std_medium_gain", "gain_db": "auto",
                  "noise_figure_db": 5.0, "tilt_db": 0.0},
    "fiber": {"attenuation_db_per_km": 0.2},
    "span": {"max_km": 80.0},
    "hosts": True,
}

# YAML field -> (NED parameter, module default, unit). Only what differs from the module's
# default is written, so the .ini can still override the rest.
NODE_PARAMS = {
    "flexigrid": ("isFlexiGrid", True, ""),
    "channels_per_degree": ("numChannelsPerDegree", 4, ""),
    "variety": ("typeVariety", "default", ""),
}
TRANSPONDER_PARAMS = {
    "client_ports": ("numClientPorts", 2, ""),
    "line_ports": ("numLinePorts", 1, ""),
    "odu_per_otu": ("numODUPerOTU", 1, ""),
    "sliceable": ("sliceable", False, ""),
}
AMPLIFIER_PARAMS = {
    "variety": ("typeVariety", "std_medium_gain", ""),
    "gain_db": ("gainTarget", 16.0, "dB"),
    "noise_figure_db": ("noiseFigure", 5.0, "dB"),
    "tilt_db": ("tiltTarget", 0.0, "dB"),
}
NED_ATTENUATION = 0.2

# Fiber between a node and its end amplifier.
PATCH_KM = 0.001

IDENTIFIER = re.compile(r"[A-Za-z_]\w*")
FIXED_NAMES = {"grid", "gnpyModule", "controller", "trafficGenerator"}
GENERATED_NAMES = re.compile(r"(transponder|host|AMP)_\d+")


# --------------------------------------------------------------------------- cargar

def load(path: Path) -> dict:
    """Reads the YAML, resolves the inheritance of defaults and collects all the errors."""
    data = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    errors: list[str] = []
    if not isinstance(data, dict):
        raise ValueError(f"{path}: expected a mapping at the top level.")

    _unknown_fields(data, {"version", "name", "description", "defaults", "nodes", "links"},
                    "", errors)
    if data.get("version") != 1:
        errors.append(f"version: expected 1, got {data.get('version')!r}")
    name = data.get("name")
    if not isinstance(name, str) or not IDENTIFIER.fullmatch(name):
        errors.append(f"name: {name!r} is not a valid NED identifier")

    defaults = _defaults(data.get("defaults") or {}, errors)
    nodes = _nodes(data.get("nodes"), defaults, errors)
    links = _links(data.get("links"), {n["id"] for n in nodes}, defaults, errors)
    _graph(nodes, links, errors)
    _varieties(defaults, nodes, links, errors)

    if errors:
        raise ValueError(f"{path}: {len(errors)} error(s)\n  " + "\n  ".join(errors))

    return {
        "name": name,
        "description": data.get("description", ""),
        "hosts": defaults["hosts"],
        "nodes": nodes,
        "links": links,
    }


def _defaults(given: dict, errors: list[str]) -> dict:
    if not isinstance(given, dict):
        errors.append("defaults: expected a mapping")
        return dict(BUILTIN_DEFAULTS)
    _unknown_fields(given, set(BUILTIN_DEFAULTS), "defaults", errors)
    result = {}
    for section, base in BUILTIN_DEFAULTS.items():
        if section == "hosts":
            value = given.get("hosts", base)
            if not isinstance(value, bool):
                errors.append(f"defaults.hosts: expected true or false, got {value!r}")
                value = base
            result["hosts"] = value
        else:
            result[section] = _merge(base, given.get(section), f"defaults.{section}", errors)
    return result


def _nodes(entries, defaults: dict, errors: list[str]) -> list[dict]:
    if not isinstance(entries, list) or not entries:
        errors.append("nodes: expected a non-empty list")
        return []

    nodes, seen = [], set()
    for i, raw in enumerate(entries):
        where = f"nodes[{i}]"
        if not isinstance(raw, dict):
            errors.append(f"{where}: expected a mapping")
            continue
        raw = dict(raw)
        ident = raw.pop("id", None)
        transponders = raw.pop("transponders", 0)

        if not isinstance(ident, str) or not IDENTIFIER.fullmatch(ident):
            errors.append(f"{where}.id: {ident!r} is not a valid NED identifier")
            continue
        if ident in FIXED_NAMES or GENERATED_NAMES.fullmatch(ident):
            errors.append(f"{where}.id: '{ident}' clashes with a name the generator uses")
        if ident in seen:
            errors.append(f"{where}.id: '{ident}' is repeated")
        seen.add(ident)

        node = _merge(defaults["node"], raw, where, errors)
        if node["type"] not in ("roadm", "oxc"):
            errors.append(f"{where}.type: '{node['type']}' is neither roadm nor oxc")

        if isinstance(transponders, int) and not isinstance(transponders, bool) and transponders >= 0:
            node["transponders"] = [dict(defaults["transponder"]) for _ in range(transponders)]
        elif isinstance(transponders, list):
            node["transponders"] = [
                _merge(defaults["transponder"], t or {}, f"{where}.transponders[{j}]", errors)
                for j, t in enumerate(transponders)
            ]
        else:
            errors.append(f"{where}.transponders: expected an integer or a list")
            node["transponders"] = []

        if node["type"] == "oxc" and node["transponders"]:
            errors.append(f"{where}: an OXC cannot have transponders")

        nodes.append({"id": ident, **node})
    return nodes


def _links(entries, ids: set[str], defaults: dict, errors: list[str]) -> list[dict]:
    if not isinstance(entries, list) or not entries:
        errors.append("links: expected a non-empty list")
        return []

    links, seen = [], set()
    for i, raw in enumerate(entries):
        where = f"links[{i}]"
        if not isinstance(raw, dict):
            errors.append(f"{where}: expected a mapping")
            continue
        _unknown_fields(raw, {"a", "b", "length_km", "spans_km", "amplifier", "fiber"},
                        where, errors)

        a, b = raw.get("a"), raw.get("b")
        for end, value in (("a", a), ("b", b)):
            if value not in ids:
                errors.append(f"{where}.{end}: node {value!r} does not exist")
        if a == b:
            errors.append(f"{where}: joins '{a}' to itself")
        pair = frozenset((a, b))
        if pair in seen:
            errors.append(f"{where}: the link {a} ↔ {b} is repeated")
        seen.add(pair)

        spans = _spans(raw.get("length_km"), raw.get("spans_km"),
                       defaults["span"]["max_km"], where, errors)
        links.append({
            "a": a,
            "b": b,
            "spans": spans,
            "amplifier": _merge(defaults["amplifier"], raw.get("amplifier"),
                                f"{where}.amplifier", errors),
            "fiber": _merge(defaults["fiber"], raw.get("fiber"), f"{where}.fiber", errors),
        })
    return links


def _spans(length, spans, max_km: float, where: str, errors: list[str]) -> list[float]:
    if spans is not None:
        if not isinstance(spans, list) or not spans or not all(_is_positive(t) for t in spans):
            errors.append(f"{where}.spans_km: expected a list of positive lengths")
            return []
        if length is not None and (not _is_positive(length) or abs(sum(spans) - length) > 1e-6):
            errors.append(f"{where}: spans_km adds up to {sum(spans):g} and length_km says {length!r}")
        return [float(t) for t in spans]

    if not _is_positive(length):
        errors.append(f"{where}: length_km (positive) or spans_km is missing")
        return []
    # The epsilon keeps 160 / 80 from becoming 2.0000000001 and asking for one span too many.
    count = max(1, math.ceil(length / max_km - 1e-9))
    return [length / count] * count


def _graph(nodes: list[dict], links: list[dict], errors: list[str]) -> None:
    if sum(len(n["transponders"]) for n in nodes) < 2:
        errors.append("the network needs at least two transponders")

    neighbors = {n["id"]: set() for n in nodes}
    for e in links:
        if e["a"] in neighbors and e["b"] in neighbors:
            neighbors[e["a"]].add(e["b"])
            neighbors[e["b"]].add(e["a"])
    if not neighbors:
        return

    reached, pending = set(), [next(iter(neighbors))]
    while pending:
        current = pending.pop()
        if current not in reached:
            reached.add(current)
            pending.extend(neighbors[current] - reached)
    isolated = [n for n in neighbors if n not in reached]
    if isolated:
        errors.append(f"the network is not connected: {', '.join(isolated)} cannot be reached")


def _varieties(defaults: dict, nodes: list[dict], links: list[dict], errors: list[str]) -> None:
    """A typeVariety that does not exist would only fail inside GNPy, halfway through the simulation."""
    catalog = json.loads((environment.root() / CATALOG).read_text(encoding="utf-8"))
    known = {e.get("type_variety") for e in catalog.get("Edfa", [])}
    used = {defaults["amplifier"]["variety"]} | {e["amplifier"]["variety"] for e in links}
    for variety in sorted(used - known):
        errors.append(f"amplifier.variety: '{variety}' is not in {CATALOG}")
    # The Roadm entry without type_variety is GNPy's "default".
    known = {e.get("type_variety", "default") for e in catalog.get("Roadm", [])}
    used = {defaults["node"]["variety"]} | {n["variety"] for n in nodes}
    for variety in sorted(used - known):
        errors.append(f"node.variety: '{variety}' is not among the Roadm entries of {CATALOG}")


def _merge(base: dict, given, where: str, errors: list[str]) -> dict:
    """Overrides `base` with `given`, rejecting unknown fields or fields of another type."""
    result = dict(base)
    if given is None:
        return result
    if not isinstance(given, dict):
        errors.append(f"{where}: expected a mapping")
        return result
    for key, value in given.items():
        if key not in base:
            errors.append(f"{where}: unknown field '{key}'")
        elif not _is_valid(key, base[key], value):
            errors.append(f"{where}.{key}: invalid value {value!r}")
        else:
            result[key] = value
    return result


def _is_valid(key: str, reference, value) -> bool:
    if key == "gain_db":
        return value == "auto" or _is_number(value)
    if isinstance(reference, bool):
        return isinstance(value, bool)
    if isinstance(reference, int):
        return isinstance(value, int) and not isinstance(value, bool) and value >= 1
    if isinstance(reference, float):
        return _is_number(value) and (key in ("tilt_db",) or value >= 0)
    return isinstance(value, str)


def _unknown_fields(data: dict, allowed: set[str], where: str, errors: list[str]) -> None:
    prefix = f"{where}: " if where else ""
    for key in data:
        if key not in allowed:
            errors.append(f"{prefix}unknown field '{key}'")


def _is_number(value) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _is_positive(value) -> bool:
    return _is_number(value) and value > 0


# ------------------------------------------------------------------------- expandir

def expand(network: dict) -> dict:
    """
    Deduces the physical network: names, degrees, amplifiers and each fiber with its ports.

    Ports are assigned with an explicit index because the order is not free:
      - in a node, in[k] and out[k] are the same degree (WSS k of the OXC), so the two
        fibers of a link must use the same k;
      - an amplifier serves both directions and the signal that enters through in[k] leaves
        through out[k] (BuildTopology), so the forward path uses port 0 and the backward
        path port 1;
      - each line port of a transponder takes a pair add[k]/drop[k] of the ROADM
        (BuildTopology rejects a transponder on a degree), with the same k in both
        directions. It has no fiber: the ROADM already has its own, of zero length, between
        the port and the matrix, and OMNeT++ does not allow two datarate channels in a path.
    Degrees are only for the links, in the order of the YAML.
    """
    degrees = {n["id"]: 0 for n in network["nodes"]}
    add_drops = {n["id"]: 0 for n in network["nodes"]}

    def next_degree(node: str) -> int:
        degrees[node] += 1
        return degrees[node] - 1

    transponders, access = [], []
    for node in network["nodes"]:
        for params in node["transponders"]:
            name = f"transponder_{len(transponders) + 1}"
            for port in range(params["line_ports"]):
                k = add_drops[node["id"]]
                add_drops[node["id"]] += 1
                access.append((f"{node['id']}.drop[{k}]", None, None, f"{name}.lineIn[{port}]"))
                access.append((f"{name}.lineOut[{port}]", None, None, f"{node['id']}.add[{k}]"))
            transponders.append({"name": name, "node": node["id"], "params": params})

    amplifiers, groups = [], []
    if access:
        groups.append(("Transponders ↔ nodes", access))

    for link in network["links"]:
        a, b, spans = link["a"], link["b"], link["spans"]
        ka, kb = next_degree(a), next_degree(b)
        names = [f"AMP_{len(amplifiers) + i + 1}" for i in range(len(spans) + 1)]
        attenuation = link["fiber"]["attenuation_db_per_km"]

        for i, name in enumerate(names):
            # An in-line amplifier sits between two spans: it compensates the longer one.
            neighbors = spans[max(i - 1, 0):i + 1]
            params = dict(link["amplifier"])
            if params["gain_db"] == "auto":
                params["gain_db"] = round(max(neighbors) * attenuation, 2)
            amplifiers.append({"name": name, "link": (a, b), "index": i,
                               "count": len(names), "params": params})

        forward = _direction(f"{a}.out[{ka}]", names, spans, f"{b}.in[{kb}]", 0, attenuation)
        backward = _direction(f"{b}.out[{kb}]", names[::-1], spans[::-1], f"{a}.in[{ka}]", 1,
                              attenuation)
        total = sum(spans)
        groups.append((f"{a} <--> {b}: {total:g} km in {len(spans)} span(s)", forward + backward))

    return {
        **network,
        "degrees": degrees,
        "add_drops": add_drops,
        "transponders": transponders,
        "amplifiers": amplifiers,
        "fibers": groups,
    }


def _direction(source: str, amps: list[str], spans: list[float], destination: str,
               port: int, attenuation: float) -> list[tuple]:
    fibers = []
    for i, amp in enumerate(amps):
        length, atten = (PATCH_KM, None) if i == 0 else (spans[i - 1], attenuation)
        fibers.append((source, length, atten, f"{amp}.in[{port}]"))
        source = f"{amp}.out[{port}]"
    fibers.append((source, PATCH_KM, None, destination))
    return fibers


# --------------------------------------------------------------------- escribir_ned

def write_ned(network: dict, path: Path, source: Path | None = None) -> None:
    """
    Writes the expanded network as .ned. The package comes from the folder: OMNeT++ requires
    them to match, and `topologies/ned/` (with its package.ned) is in the NED_PATH that
    `environment` builds.
    """
    path = Path(path).resolve()
    folder = environment.root() / environment.TOPOLOGIES
    if not path.is_relative_to(folder):
        raise ValueError(f"{path} is outside {folder}: OMNeT++ would not find it.")
    package = ".".join(("optical_network", "topologies",
                        *path.parent.relative_to(folder).parts))

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(_text(network, package, source), encoding="utf-8")


def generate_ned(yaml_path: Path) -> Path:
    """YAML → topologies/ned/<name>.ned. Returns the path written."""
    network = expand(load(yaml_path))
    ned = environment.generated_ned(network["name"])
    write_ned(network, ned, source=Path(yaml_path))
    return ned


def _text(network: dict, package: str, source: Path | None) -> str:
    pos, canvas = _positions(network)
    devices = ([n["id"] for n in network["nodes"]]
               + [t["name"] for t in network["transponders"]]
               + [a["name"] for a in network["amplifiers"]])

    lines = [f"// Generated by ons.topology{_from(source)}. Do not edit: it is overwritten."]
    if network["description"]:
        lines.append(f"// {network['description']}")
    lines += [
        "",
        f"package {package};",
        "",
        "import optical_network.controller.IController;",
        "import optical_network.traffic.TrafficGenerator;",
        "import optical_network.OpticalAmplifier;",
        "import optical_network.xponder.OpticalTransponder;",
        "import optical_network.OpticalFiber;",
        "import optical_network.switching.OXC;",
        "import optical_network.switching.ROADM;",
        "import optical_network.common.OpticalGrid;",
    ]
    if network["hosts"]:
        lines += ["", "import inet.node.ethernet.EthernetHost;", "import inet.node.ethernet.Eth100M;"]

    lines += [
        "",
        f"network {network['name']}",
        "{",
        "    parameters:",
        f'        @display("bgb={canvas},{canvas}");',
        '        **.grid = absPath("grid");',
        "",
        "    submodules:",
    ]
    lines += _submodule("grid", "OpticalGrid", pos["grid"])
    lines += _submodule("gnpyModule", "optical_network.gnpy.GnpyModule", pos["gnpyModule"])
    lines += _submodule("controller", '<default("RmsaController")> like IController', pos["controller"],
                        [f"numDevices = {len(devices)};"])
    lines += _submodule("trafficGenerator", "TrafficGenerator", pos["trafficGenerator"])

    for t in network["transponders"]:
        if network["hosts"]:
            lines += _submodule(_host(t["name"]), "EthernetHost", pos[_host(t["name"])])
        lines += _submodule(t["name"], "OpticalTransponder", pos[t["name"]],
                            _assignments(t["params"], TRANSPONDER_PARAMS))
    for n in network["nodes"]:
        sizes = [f"numDegrees = {network['degrees'][n['id']]};"]
        if n["type"] == "roadm":
            sizes.append(f"numAddsDrops = {network['add_drops'][n['id']]};")
        lines += _submodule(n["id"], n["type"].upper(), pos[n["id"]],
                            sizes + _assignments(n, NODE_PARAMS))
    for amp in network["amplifiers"]:
        lines += _submodule(amp["name"], "OpticalAmplifier", pos[amp["name"]],
                            _assignments(amp["params"], AMPLIFIER_PARAMS),
                            gates=["in[2];", "out[2];"], icon="i=block/wtx;is=vs")

    lines += ["    connections allowunconnected:", "",
              "        trafficGenerator.trafficOut --> controller.trafficIn;", ""]
    lines += [f"        controller.control++ <--> ned.IdealChannel <--> {d}.control;"
              for d in devices]

    for comment, fibers in network["fibers"]:
        lines += ["", f"        // {comment}"]
        for start, length, atten, end in fibers:
            if length is None:
                lines.append(f"        {start} --> {end};")
                continue
            params = f"length = {length:g}km;"
            if atten is not None and atten != NED_ATTENUATION:
                params += f" attenuationPerKm = {atten:g}dB;"
            lines.append(f"        {start} --> OpticalFiber {{ {params} }} --> {end};")

    if network["hosts"]:
        lines.append("")
        lines += [f"        {t['name']}.ethg[0] <--> Eth100M <--> {_host(t['name'])}.ethg;"
                  for t in network["transponders"]]

    lines.append("}")
    return "\n".join(lines) + "\n"


def _submodule(name: str, kind: str, pos: tuple[int, int], params: list[str] = (),
               gates: list[str] = (), icon: str = "") -> list[str]:
    display = f"p={pos[0]},{pos[1]}" + (f";{icon}" if icon else "")
    lines = [f"        {name}: {kind} {{", f'            @display("{display}");']
    lines += [f"            {p}" for p in params]
    if gates:
        lines.append("        gates:")
        lines += [f"            {g}" for g in gates]
    return lines + ["        }", ""]


def _assignments(values: dict, table: dict) -> list[str]:
    return [f"{name} = {_literal(values[field], unit)};"
            for field, (name, default, unit) in table.items()
            if values[field] != default]


def _literal(value, unit: str) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, str):
        return json.dumps(value)
    return f"{value:g}{unit}"


def _host(transponder: str) -> str:
    return transponder.replace("transponder_", "host_")


def _from(source: Path | None) -> str:
    if source is None:
        return ""
    source = Path(source).resolve()
    root = environment.root()
    return f" from {source.relative_to(root) if source.is_relative_to(root) else source}"


# -------------------------------------------------------------------------- layout

def _positions(network: dict) -> tuple[dict[str, tuple[int, int]], int]:
    """
    Nodes on a circle, amplifiers along the line of their link, transponders and hosts
    outwards from their node. It only affects the drawing: the simulation reads no positions.
    """
    nodes = [n["id"] for n in network["nodes"]]
    radius = max(600.0, 400.0 * len(nodes) / (2 * math.pi))
    margin = 700.0
    center = radius + margin
    pos: dict[str, tuple[float, float]] = {}

    for i, node in enumerate(nodes):
        angle = 2 * math.pi * i / len(nodes) - math.pi / 2
        pos[node] = (center + radius * math.cos(angle), center + radius * math.sin(angle))

    by_node: dict[str, list[str]] = {}
    for t in network["transponders"]:
        by_node.setdefault(t["node"], []).append(t["name"])
    for node, names in by_node.items():
        x, y = pos[node]
        dx, dy = x - center, y - center
        length = math.hypot(dx, dy) or 1.0
        ux, uy = dx / length, dy / length
        for j, name in enumerate(names):
            lateral = (j - (len(names) - 1) / 2) * 150
            for item, distance in ((name, 250), (_host(name), 500)):
                pos[item] = (x + ux * distance - uy * lateral, y + uy * distance + ux * lateral)

    for amp in network["amplifiers"]:
        (xa, ya), (xb, yb) = pos[amp["link"][0]], pos[amp["link"][1]]
        t = (amp["index"] + 1) / (amp["count"] + 1)
        pos[amp["name"]] = (xa + (xb - xa) * t, ya + (yb - ya) * t)

    for i, fixed in enumerate(("grid", "gnpyModule", "controller", "trafficGenerator")):
        pos[fixed] = (150.0, 150.0 + 150 * i)

    canvas = int(2 * center)
    return {k: (round(x), round(y)) for k, (x, y) in pos.items()}, canvas
