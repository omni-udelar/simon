# GNPy parameter guide

Every parameter that affects GNPy's results in SimON, where to set it, and where to find its value for real equipment.
Read the [usage guide](gnpy-usage-guide.md) first.

## Where each value comes from

| What | Where |
|---|---|
| Launch power, ROADM output powers, amplifier type and gain, fiber length and loss | The devices, in NED or `omnetpp.ini` |
| Baud rate, transmitter OSNR, required OSNR, channel spacing | The operational mode of the lightpath |
| Amplifier noise and limits, fiber type, ROADM impairments | The equipment catalogue (`eqptConfig`) |
| How GNPy runs: models, optimizations, outputs | `GnpyModule`, in `omnetpp.ini` |

## Device parameters

### Transmitter

Set it per line port, for example `**.transceiver[*].tx.txPower = 2dBm`.

| Parameter | Default | Meaning | Source for real equipment |
|---|---|---|---|
| `txPower` | 0 dBm | Launch power per channel | Transponder datasheet or network plan |
| `rollOff` | 0 | Pulse-shaping roll-off, used for the width of the channel. The shared settings use 0.15 | Transponder datasheet |

A demand can set its own launch power with `txPower` (see the [demand file reference](../demands.md)).
The transmitter's `baudrate` and `txOsnr` do not reach GNPy: both come from the operational mode.

Set the receiver's `rollOff` to the same value (`**.rx.rollOff`): a receiver with a lower one is narrower than the signal and rejects it.

### Fiber

`OpticalFiber` is the channel between devices.

| Parameter | Default | Meaning | Source for real equipment |
|---|---|---|---|
| `length` | 1 km | Length of the span | Cable records or OTDR |
| `attenuationPerKm` | 0.2 dB | Loss per kilometer. Can change during a run | OTDR; 0.17 to 0.25 dB/km is typical in the C band |

Every fiber uses the `SSMF` entry of the catalogue for its dispersion, nonlinearity and PMD.
GNPy ignores spans shorter than 10 m.

### Amplifier

`OpticalAmplifier` parameters:

| Parameter | Default | Meaning | Source for real equipment |
|---|---|---|---|
| `typeVariety` | `std_medium_gain` | Entry of the catalogue: sets the noise, the gain range and the maximum output power | Closest model, or [your own entry](#adding-an-amplifier) |
| `gainTarget` | 16 dB | Gain. Power mode computes its own instead. Can change during a run | Management interface, or the loss of the span before it |
| `tiltTarget` | 0 dB | Gain tilt | Management interface |
| `noiseFigure` | 5 dB | Not used by GNPy: the noise comes from the catalogue entry | |

To change the gain during a run, set `gainTarget` on the amplifier's `core` submodule, as in the [usage guide](gnpy-usage-guide.md#what-happens-during-a-run).

### ROADM and OXC

| Parameter | Default | Meaning | Source for real equipment |
|---|---|---|---|
| `typeVariety` | `default` | Entry of the catalogue: sets the add/drop OSNR and other impairments | Closest model |
| `targetPchOut` | catalogue value (−20 dBm) | Output power per channel | Management interface or network plan |
| `dropPchOut` | `targetPchOut` | Output power per channel toward the transponders (ROADM only). OpenROADM allows −22 to +1 dBm | Management interface or network plan |

A ROADM only attenuates. A signal that arrives below its target stays below it.

## Operational modes

The controller chooses the mode of each lightpath from its rate, unless the demand names one.
These OpenROADM modes are built in:

| Mode | Modulation | Baud rate (GBd) | Spacing (GHz) | OSNR tolerance (dB, 0.1 nm) | Maximum CD (ps/nm) | Maximum PMD (ps) | Received power (dBm) |
|---|---|---|---|---|---|---|---|
| `OR-W-100G-oFEC-31.6Gbd` | DP-QPSK | 31.57 | 50 | 12.0 | 48000 | 30 | −20 to +1 |
| `OR-W-200G-oFEC-31.6Gbd` | DP-16QAM | 31.57 | 50 | 20.5 | 24000 | 30 | −20 to +1 |
| `OR-W-200G-oFEC-63.1Gbd` | DP-QPSK | 63.1 | 87.5 | 16.0 | 24000 | 25 | −20 to +1 |
| `OR-W-300G-oFEC-63.1Gbd` | DP-8QAM | 63.1 | 87.5 | 21.0 | 18000 | 25 | −20 to +1 |
| `OR-W-400G-oFEC-63.1Gbd` | DP-16QAM | 63.1 | 87.5 | 24.0 | 12000 | 20 | −18 to +1 |

The transmitter OSNR of all of them is 37 dB.
CD adds up to 0.5 dB to the required OSNR, PMD up to another 0.5 dB, and low received power up to 1 or 2 dB.
[Specification sources](../specification-sources.md#w-port-operational-modes) gives the origin of each value.

### Adding a mode

For a transponder that is not OpenROADM compliant, describe its modes in a JSON file:

```json
[
  {"name": "TEST-50G-QPSK-15.8Gbd", "rateGbps": 50, "modulation": "QPSK", "baudRate": 15.79e9,
   "channelSpacingGHz": 25, "minRxOsnrTolerance": 9.0, "refRxPowerDbm": -18, "txOsnr": 37,
   "preFecBerLimit": 2.0e-2, "minRxPowerDbm": -20, "maxRxPowerDbm": 1,
   "chromaticDispersion": {"upToBoundary": [-1000, 4000, 48000], "penaltyDb": [0, 0, 0.5]},
   "pmd": {"upToBoundary": [0, 10, 30], "penaltyDb": [0, 0, 0.5]},
   "rxPower": {"upToBoundary": [-20, -18, 1], "penaltyDb": [1, 0, 0]}}
]
```

All the fields are required, and `modulation` is `QPSK`, `8QAM` or `16QAM`.
Each penalty is linear between its boundaries, and the mode does not work outside them.

Then load the file, and list the mode in the transponders that support it:

```ini
*.controller.modeCatalog = absFilePath("mode_catalog.json")
**.supportedModes = "OpenROADM TEST-50G-QPSK-15.8Gbd"
```

`OpenROADM` stands for all the built-in modes.

## `GnpyModule` parameters

Set them as `*.gnpyModule.<parameter>`.
The last column is given where `simulations/shared/gnpy_test.ini` changes the default.

### Setup and control

| Parameter | Default | Meaning | Shared settings |
|---|---|---|---|
| `eqptConfig` | none, required | Equipment catalogue. Use `absFilePath("...")`, relative to the ini | `eqpt_config.json` |
| `venvSitePkgs` | empty | Extra Python package folder. Not needed with the environment loaded | |
| `gnpyAffectsRouting` | `false` | The controller admits demands by their QoT | |
| `gnpyDegradationPolicy` | `log-only` | What to do when a new channel makes others infeasible: `log-only`, `block-new` or `tear-down-weakest` | |
| `gnpyQotUpdateOnAllocation` | `true` | Evaluate demands the controller sets up. With `false`, they have no GNPy results | |
| `gnpyQotUpdateOnTeardown` | `true` | Remove a demand from GNPy and evaluate again when it is torn down. With `false`, it keeps loading the others | |
| `gnpyOutputDir` | `results/qot` | Folder of the result files | |

`gnpyEnabled` belongs to the controller: `*.controller.gnpyEnabled = true`.

### Physical effects

All are on by default. Turn one off to measure its weight.

| Parameter | Effect |
|---|---|
| `gnpyNliEnabled` | Nonlinear interference in the fibers |
| `gnpyAseEnabled` | Amplifier noise. Leave it on: turning it off fails with GNPy 2.14, and lightpaths that cross an amplifier get no results |
| `gnpyTransceiverNoiseEnabled` | Transmitter noise (the mode's transmitter OSNR) |
| `gnpyRoadmImpairmentEnabled` | ROADM impairments. When off, ROADMs do not set the channel powers either |
| `gnpyCdEnabled`, `gnpyPmdEnabled` | Accumulation of CD and PMD |

### Nonlinear interference model

| `gnpyNliMethod` | Use |
|---|---|
| `gn_model_analytic` (default) | The fastest. For most studies |
| `ggn_spectrally_separated` | The most detailed, computed per channel |
| `ggn_approx` | An approximation of the previous one |

On the 58-demand Brittany study, `ggn_spectrally_separated` took about 20 times longer than `gn_model_analytic`, with the same feasibility and a mean GSNR within 0.02 dB.

`gnpyRamanEnabled` (default `false`) adds the power that channels transfer to each other through Raman scattering in the fiber. It does not add Raman amplifiers.

### Amplifiers and powers

| Parameter | Default | Meaning | Shared settings |
|---|---|---|---|
| `gnpyPowerMode` | `false` | Compute the gains from the span losses, instead of using each `gainTarget` | `true` |
| `gnpyNfOptimizedAgc` | `false` | Compute them for minimum noise. Implies power mode | |
| `gnpyPowerEqualizationEnabled` | `true` | ROADMs bring every channel to their target power | |
| `gnpyAgcMaxIterations` | 3 | Maximum propagations while the computed gains settle | |
| `gnpyAgcConvergenceDb` | 0.1 dB | The gains have settled when none changes more than this | |

In power mode, the gain of an amplifier makes up the loss since the previous one, and brings the channels to the launch power plus the catalogue's minimum power deviation (−2 dB in the shared catalogue, see [Span](#other-entries)).
It stays between the `gain_min` and `gain_flatmax` of its catalogue entry, and an output attenuator absorbs any excess.

### Genetic optimizer

| Parameter | Default | Meaning |
|---|---|---|
| `gnpyGaOptimizer` | `false` | Search the gains and output attenuations with a genetic algorithm |
| `gnpyGaPopulationSize` | 10 | Candidates per generation. At least 2 |
| `gnpyGaGenerations` | 5 | Generations |
| `gnpyGaMutationRate` | 0.2 | Probability of changing each gain (up to ±1 dB) and each attenuation (up to ±1 dB) |
| `gnpyGaLambdaOpEx` | 0.05 | Cost of gain: dB of margin given up per dB of total gain. 0 looks only at the margin |

The search maximizes `worst margin − gnpyGaLambdaOpEx × total gain`, starting from the computed gains.
With the defaults, each demand costs about 40 propagations of the network, against 2 or 3 without the optimizer.

### Probe channels

| Parameter | Default | Meaning |
|---|---|---|
| `gnpyProbeChannelsEnabled` | `false` | Add virtual channels in the free spectrum, to see the QoT a new channel would find there |
| `gnpyProbeSpacing` | 50 GHz | Distance between them |

Probes appear in the results and the viewer. They do not change the results of the real channels.

## Frequency band

The `OpticalGrid` module sets the band: `minEdgeFreq` (191.6 THz), `maxEdgeFreq` (195.9 THz) and `slotWidthGranularity` (12.5 GHz).
The number of slots, 344, is fixed in the code (`NUM_SPECTRAL_SLOTS` in `src/rsa/RSATypes.h`): changing the limits moves the band but does not add slots.

## Equipment catalogue

The catalogue is GNPy's `eqpt_config.json`.
SimON uses its own copy, `simulations/shared/eqpt_config.json`, close to the example GNPy distributes.
For your equipment, copy it, edit the copy, and point `eqptConfig` to it.
[GNPy's documentation](https://gnpy.readthedocs.io/en/master/) describes the format.

### Amplifiers

Some entries of the shared catalogue:

| `typeVariety` | Gain (dB) | Maximum output (dBm) | Noise figure (dB) |
|---|---|---|---|
| `std_low_gain` | 8 to 16 | 23 | 6.5 to 11 |
| `std_medium_gain` | 15 to 26 | 23 | 6 to 10 |
| `std_high_gain` | 25 to 35 | 21 | 5.5 to 7 |
| `std_fixed_gain` | 20 to 21 | 21 | 5.5 |
| `high_power` | 8 to 16 | 25 | 9 to 15 |
| `openroadm_ila_standard`, `openroadm_ila_low_noise` | 0 to 27 | 22 | OpenROADM noise mask |

In the entries with a noise figure range, it is lowest at the highest gain.
Choose an entry whose range contains the loss of the span: 80 km at 0.2 dB/km is 16 dB.
The power also counts: after a ROADM that sends −20 dBm per channel, power mode asks for more gain than the span loss.

#### Adding an amplifier

Add an object to the `Edfa` list with the datasheet's values, and use its name as `typeVariety`:

```json
{
  "type_variety": "my_amplifier",
  "type_def": "variable_gain",
  "gain_flatmax": 25,
  "gain_min": 15,
  "p_max": 21,
  "nf_min": 6,
  "nf_max": 10,
  "out_voa_auto": false,
  "allowed_for_design": true
}
```

`nf_min` is the noise figure at `gain_flatmax`, and `nf_max` the one at `gain_min`.
GNPy rejects some combinations of these four values when it loads the catalogue.

### Other entries

| Entry | What SimON takes from it |
|---|---|
| `Fiber` | `SSMF` for every fiber of the network. `NZDF` and `LOF` only for `<qot-lightpath>` |
| `Roadm` | `target_pch_out_db`, `add_drop_osnr` and the per-path impairments of the ROADM's `typeVariety` |
| `Span` | `con_in` and `con_out`, the connector losses of every span; the first value of `delta_power_range_db`, the power deviation of power mode; `max_loss`, for the noise-optimized gains |

SimON does not use the `SI` and `Transceiver` entries.

## `<qot-lightpath>` attributes

For [evaluating a path without deploying it](gnpy-usage-guide.md#evaluating-a-path-without-deploying-it).

| Attribute | Default | Meaning |
|---|---|---|
| `id`, `src`, `dst` | empty | Names, for the log |
| `operationalMode` | required | Mode: sets the baud rate, the transmitter OSNR and the required OSNR |
| `txPower` | 0 | Launch power per channel (dBm) |
| `spacing` | 50e9 | Channel spacing (Hz) |
| `rollOff` | 0.15 | Roll-off |
| `fMin`, `fMax` | 191.6e12, 195.9e12 | Band filled with channels (Hz) |

Attributes of each `<element>`, besides `type` and `uid`:

| Element | Attribute | Default | Meaning |
|---|---|---|---|
| `Fiber` | `length` | 0 | Length (km). Always set it |
| | `attenuation` | 0.2 | Loss (dB/km) |
| | `typeVariety` | `SSMF` | Entry of the catalogue |
| | `dispersion`, `gamma`, `pmdCoef` | | Only for a `typeVariety` that is not in the catalogue. Set all three: ps/(nm·km), 1/(W·km) and ps/√km; for standard fiber, 16.7, 1.27 and 0.04 |
| `Edfa` | `typeVariety` | `std_medium_gain` | Entry of the catalogue |
| | `gainTarget` | 0 | Gain (dB). Always set it |
| | `tiltTarget` | 0 | Gain tilt (dB) |
| `Roadm` | `typeVariety` | `default` | Entry of the catalogue |
| | `targetPchOut` | catalogue value | Output power per channel (dBm). On the last ROADM, it is the power that reaches the receiver |

## Checklist for modeling a real network

- **Network plan:** nodes and links, channel plan, launch power per channel.
- **Each span:** length and measured loss.
- **Each amplifier:** model, gain, tilt; from its datasheet, gain range, maximum output power and noise figure.
- **Each ROADM:** output power per channel toward the line and toward the transponders, add/drop OSNR.
- **Each transponder:** supported rates; if they are not OpenROADM modes, the values of [Adding a mode](#adding-a-mode).
