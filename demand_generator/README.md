# demand-generator

Generates traffic demands for a simulator topology: Poisson arrivals with exponential holding times, written to the XML file that `TrafficGenerator` reads.
It uses only the Python standard library and also works outside this repository.

## Usage

```bash
demand-generator --ned ../topologies/ned/TestML.ned
demand-generator --ned ../topologies/ned/TestML.ned --seed 7 --arrival-rate 5 --duration 200
```

| Option | Default | Meaning |
|---|---|---|
| `--ned` | required | The topology. Its `transponder_<n>` modules are the endpoints |
| `--seed`, `-s` | 42 | Random seed |
| `--duration`, `-d` | 100 | Simulated time to cover, in seconds |
| `--arrival-rate`, `-a` | 2 | Arrival rate λ of the Poisson process, in demands per second |
| `--holding-time`, `-t` | 8 | Mean lifetime of each lightpath, in seconds |
| `--demands-dir` | `<home>/demands` | Where to save the demands |

Each demand gets a random pair of transponders and a random rate from `[10, 20, 50, 100, 200, 500, 1000]` Gb/s.

The controller only serves a rate that an operational mode has exactly.
With the built-in OpenROADM modes (100, 200, 300 and 400 Gb/s) the other rates are rejected.
To serve them, load modes with those rates through the controller's `modeCatalog`.

## Output

Each run creates a new set of demands, under the next free id of that topology:

```
demands/
└── TestML/                  name of the .ned file
    ├── 001/
    │   ├── demands.xml      the traffic
    │   └── parameters.yml   how it was generated
    └── 002/
```

`<home>` is `$DEMAND_GENERATOR_HOME` or, if it is not set, the working directory.

To group many sets in another folder, call `generate(..., parent=...)` from Python: ids are numbered within that folder.
`ons dataset` uses this to write its sets to `demands/<topology>/datasets/<RUN_ID>/001…`.
Folders whose names are not numbers are ignored when numbering, so `datasets/` does not affect 001, 002…

`parameters.yml` is enough to regenerate the traffic: the same seed, parameters and topology give a byte-identical `demands.xml`.

```yaml
id: "001"
topology: "TestML"
ned: "/…/topologies/ned/TestML.ned"
created: "2026-09-30T02:14:30"
seed: 42
duration: 100.0
arrival_rate: 2.0
holding_time: 8.0
rates_gbps: [10, 20, 50, 100, 200, 500, 1000]
transponders: ["transponder_1", "transponder_2", "…"]
demands: 186
```

Generated folders are not versioned.
