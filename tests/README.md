# Tests

The tree follows INET's `tests/`: tests are grouped by kind, then by topic, and a
scenario's `omnetpp.ini`, NED and demand files sit next to the test module that asserts
them.

```
tests/
  networks/      NED networks shared by several scenarios (INET's tests/networks)
  scenario/      one directory per subsystem: what each mechanism does, end to end
  validation/    the simulator against an external reference (standalone GNPy)
  harness/       runs a scenario in a sandbox and reads its results
  conftest.py    the sim fixture
```

Runnable studies that are not tests live in `simulations/`, like INET's `examples/`: the
Brittany mesh at scale (`simulations/brittany/`) and the performance benchmark
(`simulations/benchmark/`). The ML topologies are in `topologies/ned/`.

## Scenarios

| Directory | Network | What it checks |
|---|---|---|
| `scenario/rsa` | ring, chain, one fiber | Each rejection hits its named cause: reach, hop limit, spectrum, rate, busy transponder |
| `scenario/rmsacontroller` | ROADM, OXC, ROADM | Pings over three pairs; the degree channel limit rejects the fifth |
| `scenario/otn` | one lightpath | ODU rates shape client throughput; an overload stays in its ODU; tributary-slot mismatch delivers nothing |
| `scenario/transponder` | two ROADMs | Teardown stops the client; ODUs isolate clients; IP over the transport |
| `scenario/roadm` | hub and two ROADMs | A restored lightpath leaves its transponder's old channel to its new owner |
| `scenario/amplifier` | AmplifiedLine | An EDFA makes up an 80 km span; a 200 km span leaves the receiver below its floor |
| `scenario/qot` | AmplifiedLine, transit OXC | GSNR per channel and per mode, GNPy on set-up and teardown, QoT-blind and QoT-aware admission |
| `scenario/powercontrol` | AmplifiedLine, 3 spans | AGC saturation under load, NF-optimized AGC, the GA optimizer |
| `scenario/adaptivecontroller` | four-ROADM mesh | Restoration after cuts; the degradation chain (TCA, degraded service, clears) |
| `scenario/networkstate` | three ROADMs, two parallel fibers | Explicit lightpaths deployed as given (an infeasible one too); each hardware rejection; launch power and ODUs; a lightpath set up on a cut fiber; restoration; tear-down-weakest |
| `scenario/performance` | the benchmark's grid, 2x2 | The PerformanceMonitor's samples: active lightpaths, line frames, time, memory and the latency of each QoT check; the benchmark delivers its whole load |
| `validation/gnpy` | GNPy's examples, AmplifiedLine | The QoT engine against standalone GNPy; the GN model against GGN |

`networks/AmplifiedLine.ned` is the line most GNPy scenarios share: n client pairs, an
optional transit OXC, `numSpans` spans per hop each ending in its preamplifier. A scenario
picks its shape in the ini (`*.numClients`, `*.transitOxc`, `*.numSpans`, `*.spanKm`).

## Running

With SimON installed (`bash tools/env/install.sh`, which also installs pytest and
pytest-xdist) and its environment loaded (`source setenv`):

```bash
pytest tests -n auto --dist loadgroup       # everything, in parallel
pytest tests/scenario/rsa                   # one scenario
pytest tests/validation/gnpy -s             # also prints the GNPy comparison table
```

`--dist loadgroup` keeps the tests of one module on one worker, so each config runs once.

Tests marked `gnpy` need the embedded GNPy and skip when it is not installed. Tests marked
`slow` skip unless `--runslow` is given. Every test skips when `opp_run`, the built library
or INET is missing.

## How a run works

`harness.run_scenario(scenario_dir, config, run)` runs
`opp_run -f <scenario_dir>/omnetpp.ini -c <config>` in a sandbox: a temporary directory
with symlinks to the repo's `simulations/`, `src/` and `tests/`. The simulator sees the same
relative paths as from the repo root, and every
file it writes to its working directory (`results/qot/`, `demand_decisions_*.csv`,
`topology_events.csv`, `ml_dataset.h5`) lands in the sandbox. Runs never write into the
repo and never collide.

The returned `SimRun` reads the results lazily: `scalars` (the `.sca`, with statistic
fields as `name:field`), `controller`, `decisions`, `accepted()`, `topology_events`,
`qot_lightpaths`, `qot_history`, `pings(app)`. A failed run reports its sandbox path, so its
output can be inspected.

The `sim(config, run=None)` fixture (`conftest.py`) runs the `omnetpp.ini` next to the
test module and caches runs for the session; `sim(config, scenario=<dir>)` runs another
directory's.

## Adding a scenario

1. Make `tests/scenario/<topic>/` with its `omnetpp.ini` and demand XMLs. Use a network of
   `tests/networks/` when one fits (`network = optical_network.tests.networks.<Name>`);
   otherwise put the NED next to the ini, in package `optical_network.tests.scenario.<topic>`.
   Keep the network as small as the behaviour allows.
2. Name input files (catalogs) with `absFilePath("...")`, relative to the ini, as `xmldoc()`
   and `include` resolve. GNPy scenarios `include ../../../simulations/shared/gnpy_test.ini` at the
   end of `[General]`.
3. Keep the simulated time short: the last control event plus a data-plane window.
4. Write `test_<topic>.py` next to the ini, with a module-scoped fixture per config
   (`sim("<Config>")`), and assert causes, not just counts: the rejection reason, the
   client-visible effect of every optical event, the southbound reports.
