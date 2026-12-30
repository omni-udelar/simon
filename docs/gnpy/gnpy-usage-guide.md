# GNPy usage guide

SimON embeds [GNPy](https://github.com/Telecominfraproject/oopt-gnpy) to compute the quality of transmission (QoT) of every lightpath.
This guide explains how to enable it, what it does during a run, and how to read its results.
The [parameter guide](gnpy-parameter-guide.md) describes every parameter.

## What GNPy does in SimON

GNPy is the channel model of the data plane.
Each time the network changes, it propagates all the active channels together, so each one sees the noise and the nonlinear interference of the others.
For each lightpath and each element on its path (transceiver, ROADM, fiber, amplifier), it gives:

- signal power, amplifier noise (ASE) and nonlinear interference (NLI);
- OSNR (signal over ASE) and GSNR (signal over ASE and NLI);
- accumulated chromatic dispersion (CD) and polarization mode dispersion (PMD).

The devices use these results: they set the power of each signal, and the receivers judge each frame with them.
A lightpath below its required OSNR therefore fails visibly: the receiver counts uncorrectable frames, and its OTSi interface goes out of service.

The controller does not read these results.
It learns the state of the lightpaths from the notifications the devices send, unless [QoT-aware admission](#qot-aware-admission) is enabled.

## Enabling GNPy

GNPy is installed with SimON (see [Installation](../../README.md#installation)).

**1. In the network (NED).** Add the two service modules, with these names, and tell every device where they are:

```ned
network MyNetwork
{
    parameters:
        **.grid = absPath("grid");
        **.gnpyModule = absPath("gnpyModule");

    submodules:
        grid: OpticalGrid;          // the frequency band and slot width
        gnpyModule: GnpyModule;
        // controller, ROADMs, amplifiers, transponders...
}
```

`tests/networks/AmplifiedLine.ned` is a complete network to start from.

**2. In `omnetpp.ini`.** Include the shared settings at the end of `[General]`:

```ini
[General]
network = MyNetwork
*.trafficGenerator.configuration = xmldoc("demands.xml")

include ../shared/gnpy_test.ini
```

The path is relative to your ini file; this one is for a folder inside `simulations/`.
`simulations/shared/gnpy_test.ini` enables GNPy, names the equipment catalogue, turns on power mode, and sets the ROADM drop power.
In an ini section the first match wins, so your own settings go above the `include`.

To set it up without that file, start from these lines:

```ini
*.controller.gnpyEnabled = true
*.gnpyModule.eqptConfig = absFilePath("eqpt_config.json")
*.gnpyModule.gnpyPowerMode = true   # amplifier gains from the span losses
**.dropPchOut = -10dBm              # ROADM output toward the transponders
```

With the catalogue's default of −20 dBm at the ROADM drop, signals arrive at the edge of what the receivers accept, and lightpaths come out infeasible.

**3. In the demand file.** Nothing special: every `<demand>` is evaluated.
See the [demand file reference](../demands.md).

A network that contains a `GnpyModule` needs GNPy installed even with `gnpyEnabled = false`, because the module loads it at start-up.

## What happens during a run

Each demand is two lightpaths for GNPy, one per direction.
GNPy runs again, for the whole network, on each of these changes:

| Change | `trigger` in the results |
|---|---|
| A demand is set up | `allocation`, or `allocation_ga` with the GA optimizer |
| An [explicit lightpath](../demands.md#explicit-lightpaths) is set up | `explicit` |
| A demand is torn down | `teardown` |
| A demand is rerouted | `restoration`, `newLatencyBound`, `routePinned` or `routeReleased` |
| A set-up is undone | `rollback` |
| A fiber's attenuation changes | `fiberAttenuation:<element>` |
| An amplifier's gain is set | `edfaGain:<element>` |
| A transmitter's power changes | `txPower:<element>` |
| A fiber is cut or a node goes down, and its repair | `elementDown:<element>`, `elementUp:<element>` |

Between changes, devices only look up the stored results: no frame triggers a GNPy run.
A lightpath that crosses a cut fiber or a node that is down is taken out of the propagation until the repair.

To change the physical layer during a run, use INET's `ScenarioManager`:

```ini
# at 1 s, set the gain of an amplifier to 6 dB
*.scenarioManager.script = xml("<x><set-param t='1s' module='edfaAB[0].core' par='gainTarget' value='6dB'/></x>")
```

The [README](../../README.md#building-your-own-scenario) shows the equivalent for fibers.

## When a lightpath is feasible

Each lightpath uses an operational mode (rate, modulation, baud rate), and the mode defines the OSNR its receiver needs.
A lightpath is feasible when its margin is not negative:

```
OSNR (0.1 nm) = GSNR + 10·log10(baud rate / 12.5 GHz)
required OSNR = mode's OSNR tolerance + CD penalty + PMD penalty + receive-power penalty
margin        = OSNR (0.1 nm) − required OSNR
```

GSNR is given in the signal's bandwidth, so compare the margin, not the GSNR, against the mode's tolerance.
Outside the range the mode specifies for CD, PMD or received power, the required OSNR is infinite and the lightpath is infeasible whatever its GSNR.

The [parameter guide](gnpy-parameter-guide.md#operational-modes) lists the modes.
There is no GSNR threshold parameter.

### QoT-aware admission

By default an infeasible lightpath is still set up, and its receivers report the failure.
To let the controller use GNPy when it admits a demand:

```ini
*.gnpyModule.gnpyAffectsRouting = true
```

The controller then tries its candidate routes and modes in order, and takes the first one that is feasible in both directions.
If none is, the demand is rejected with the reason `QOT_GNPY` in `results/demand_decisions_gnpy.csv`.

A new channel can also make lightpaths that were already up infeasible.
`gnpyDegradationPolicy` sets what to do then:

| Value | Effect |
|---|---|
| `log-only` (default) | Logs a warning |
| `block-new` | Rejects the option being tried |
| `tear-down-weakest` | Tears down the established demand with the lowest margin among those the new channel made infeasible |

The last two need `gnpyAffectsRouting = true`; without it the run stops with an error.
None of this applies to explicit lightpaths, which are always deployed as given.

### Reacting to a QoT failure

`AdaptiveController` can also move a service whose receiver reports a QoT failure, without reading GNPy:

```ini
**.controller.typename = "AdaptiveController"
*.controller.qotReaction = "retune"
```

It releases the lightpath and sets it up again on the free channel of its route farthest from the occupied spectrum.
`qotReactionDelay` and `reconfigurationDelay` set how long that takes.
`simulations/uc1/` shows it: an interfering lightpath breaks a running service, and the controller retunes it.

## Amplifier gains

| Setting | Gains |
|---|---|
| `gnpyPowerMode = false` (module default) | The `gainTarget` of each amplifier |
| `gnpyPowerMode = true` (shared settings) | Computed from the loss of each span, within the amplifier's limits |
| `gnpyNfOptimizedAgc = true` | Each amplifier at its maximum flat gain, where it adds least noise, with an output attenuator absorbing the excess |
| `gnpyGaOptimizer = true` | A genetic algorithm searches gains and attenuations for the best worst-case margin |

In the two computed modes, the propagation repeats until the gains settle (`gnpyAgcMaxIterations`, `gnpyAgcConvergenceDb`).
When the total output power would exceed the amplifier's limit, GNPy reduces the gain and the results mark the amplifier as saturated.

A gain set on a device during the run is kept: power mode and the optimizer leave that amplifier alone.

The GA optimizer runs GNPy many times per demand, and it is seeded randomly: two runs of the same configuration can give different gains.
It runs when a demand is set up by the controller, and after a physical change.

## Results

At the end of the run, GNPy's results are in `results/qot/` (`gnpyOutputDir`). `<config>` is the ini configuration's name.

| File | Contents |
|---|---|
| `qot_lightpath_history_<config>.csv` | One row per lightpath and GNPy run: GSNR, OSNR, margin, feasibility |
| `qot_history_<config>.csv` | One row per channel, element and GNPy run: powers, GSNR, OSNR, CD, PMD, amplifier gains |
| `qot_node_state_<config>.csv` | The channels at the inputs and outputs of each node, at the end of the run |
| `qot_visualization_<config>.json` | Topology, equipment and every GNPy run, for the viewer |

In the CSV files:

- `original_demand_id` is the id in your demand file, and `lp_direction` is 0 from `src` to `dst`, 1 back.
  `demand_id` combines them: 2 × id + direction.
- `margin_db` is against the mode's required OSNR; `gsnr_db` and `osnr_db` are in the signal's bandwidth.
- Rows with `demand_id` −1 are [probe channels](gnpy-parameter-guide.md#probe-channels).
- `effective_gain_db` is the gain the amplifier applied, and `gain_target_db` its configured gain.

For example, to list the lightpaths that were infeasible at some point:

```bash
python3 -c "
import pandas as pd
df = pd.read_csv('results/qot/qot_lightpath_history_MultiService2.csv')
print(df[~df.feasible][['timestamp', 'original_demand_id', 'lp_direction', 'gsnr_db', 'margin_db']])"
```

The OMNeT++ result files, in the `results/` folder next to the ini, also hold vectors (`demand_<n>_gsnr_dB`, `demand_<n>_osnr_dB`, `demand_<n>_margin_dB`, `elem_<element>_worstMargin_dB`)
and final scalars (`gnpy.networkQoT.demand_<n>.*`), where `<n>` is the combined id.

### Viewer

`analysis/qot_viewer_gui.py` opens the JSON file in a window with the network, the GSNR along each path, and a slider over the GNPy runs:

```bash
python3 analysis/qot_viewer_gui.py results/qot/qot_visualization_MultiService2.json
```

A lightpath outside its mode's range has an infinite margin, which the simulator writes as `-inf`, and the viewer stops with a `JSONDecodeError`.
Correct the file before opening it:

```bash
sed -i -E 's/: (-?)inf,/: \1Infinity,/' results/qot/qot_visualization_MultiService2.json
```

### Log

The log explains each GNPy run in detail. Command-line runs hide it unless express mode is off:

```ini
cmdenv-express-mode = false
```

Each evaluated lightpath then prints a line like this one:

```
QoT_update: lightpath 2 (transponderA→transponderB) GSNR=11.9066 dB (OR-W-100G-oFEC-31.6Gbd: OSNR 15.930283 dB/0.1nm, required 12.000000 dB, CD/PMD penalty 0.000000 dB, RX -10.269688 dBm) → FEASIBLE
```

## Evaluating a path without deploying it

A `<qot-lightpath>` in a `<timeConfig>` asks GNPy about a chain of elements you write by hand.
Nothing is provisioned, and the chain does not need to exist in the network.
To deploy a given lightpath instead, use an [explicit demand](../demands.md#explicit-lightpaths).

```xml
<config>
    <timeConfig startTime="0">
        <qot-lightpath id="what-if" src="trxA" dst="trxB"
                       operationalMode="OR-W-100G-oFEC-31.6Gbd" txPower="0">
            <element type="Transceiver" uid="trx A" />
            <element type="Roadm" uid="roadm A" targetPchOut="-10" />
            <element type="Fiber" uid="fiber A-B" length="80" attenuation="0.2" />
            <element type="Edfa" uid="edfa B" typeVariety="std_medium_gain" gainTarget="16" />
            <element type="Roadm" uid="roadm B" targetPchOut="-10" />
            <element type="Transceiver" uid="trx B" />
        </qot-lightpath>
    </timeConfig>
</config>
```

The result is written only to the log, element by element, so turn express mode off:

```
QoT evaluation for lightpath 'what-if': FEASIBLE (GSNR=18.7603 dB)
```

Rules for the chain:

- It starts and ends with a `Transceiver`, in the order the signal crosses the elements, each with its own `uid`.
- The first ROADM adds the channel, the last one drops it, and the others let it through.
- The evaluation fills the band from `fMin` to `fMax` with identical channels, `spacing` apart, and reports the lowest one.
  The active lightpaths of the simulation do not take part.
- Leave room for at least two channels: with an amplifier in the chain, GNPy fails on a single one, and the result is `INFEASIBLE (GSNR=-99 dB)`.
- Amplifiers use the `gainTarget` given. The settings of `GnpyModule` (power mode, NLI model, impairment switches) do not apply.

The [parameter guide](gnpy-parameter-guide.md#qot-lightpath-attributes) lists the attributes.

## Examples

These scenarios are short, and each has a test that checks what it shows. See the [test guide](../../tests/README.md).

| Scenario | Configurations | Shows |
|---|---|---|
| `tests/scenario/qot` | `Channels`, `Lifecycle`, `MixedRates` | QoT per channel, on set-up and teardown, and per mode |
| | `QotBlind`, `QotAdmission` | An infeasible 200G demand: deployed and failing, or rejected |
| `tests/scenario/powercontrol` | `Agc`, `NfOptimized`, `GaOptimizer` | Saturation under load, and the two gain optimizations |
| `tests/scenario/amplifier` | `Amplified`, `SpanTooLong`, `GainChange` | A span within and beyond the amplifier's reach, and a gain changed during the run |
| `tests/validation/gnpy` | | SimON's results against standalone GNPy, and the NLI models against each other |

`simulations/brittany/` holds larger studies, from 1 to 130 demands. Its `omnetpp.ini` describes each configuration.

## Troubleshooting

When a run stops, read the first line that starts with `<!> Error:`. A crash trace may follow it; the cause is in that line.

| Symptom | Cause and solution |
|---|---|
| `ModuleNotFoundError: No module named 'gnpy'` | The environment is not loaded in this shell. See [Installation](../../README.md#installation) |
| `cannot import name 'trapz' from 'numpy'`, or `unexpected keyword argument 'newshape'` | GNPy was reinstalled without SimON's patch. Install SimON again: see [Installation](../../README.md#installation) |
| `pybind11/embed.h` not found when compiling | Load the environment, then run `make makefiles && make all` |
| `FileNotFoundError` with the path of the equipment catalogue | `eqptConfig` does not point to a file. Use `absFilePath("...")`, relative to the ini |
| `GnpyModule requires an OpticalGrid submodule named 'grid'` | Add the `grid` submodule to the network |
| The devices ignore GNPy's results | `**.gnpyModule = absPath("gnpyModule")` is missing in the network |
| Good GSNR, but infeasible, with `required inf dB` in the log | CD, PMD or received power is outside the mode's range. Often the power: raise the ROADM's `dropPchOut` |
| No GNPy lines in the log | Set `cmdenv-express-mode = false` |
| Runs are slow | Use `gn_model_analytic`, and turn off the GA optimizer and probe channels |

`ons doctor` checks the installation.

## Limitations

- The receiver marks the frames of an infeasible lightpath as uncorrectable, but Ethernet clients still get them, unless the signal is too weak to be received.
  Read the receiver's statistics, not the client's, to see the failure.
- Every fiber in the network is standard single-mode fiber (`SSMF` in the catalogue). Only `<qot-lightpath>` can use another type.
- An OXC is modeled as a ROADM that only lets channels through.
- GNPy computes steady states: amplifier transients are not modeled.
- GNPy assumes a roll-off of 0.15 when it propagates the channels, whatever the transmitter's `rollOff`.
- ROADM filtering penalties and Raman amplification are not modeled.

The [simplifications](../specification-sources.md#simplifications) list covers the rest of the simulator.
