# SimON

**SimON** is an optical network simulator for [OMNeT++](https://omnetpp.org) and the [INET Framework](https://inet.omnetpp.org/).
It models transponders, ROADMs, amplifiers and fibers, together with the SDN controller that manages them.
Client traffic crosses the simulated network end to end, applications are affected by faults, signal quality and control decisions.

Use it to test routing and restoration algorithms, reproduce network faults, or connect other INET models through an optical transport network.

## Features

- **Functional data plane.** Transponders, ROADMs, OXCs, amplifiers and fibers exchange optical signals that carry client frames.
  An OTN layer based on ITU-T G.709 multiplexes the clients of each lightpath, so ODU sizing shapes their throughput.
- **SDN control plane.** A stateful controller handles routing, modulation and spectrum assignment (RMSA), device configuration, monitoring and restoration.
  It learns the state of established lightpaths from OpenROADM-style alarms, change notifications, threshold-crossing alerts and performance monitoring.
- **Physical-layer model.** [GNPy](https://github.com/Telecominfraproject/oopt-gnpy) computes the quality of transmission (QoT) of every active channel, and recomputes it when the network changes.
  QoT-aware admission is optional.
- **Fixed and flexible grids.** Both follow the ITU-T DWDM grids. The single-carrier OpenROADM W-port modes, from 100G to 400G, are built in, and other modes can be loaded from a catalogue.
- **Cross-domain studies.** Client ports are standard INET Ethernet interfaces, so INET hosts, applications and compatible models of other network domains can use the optical network as their transport.
- **Faults and network states.** Cut, degrade and repair fibers during a run, or deploy lightpaths with an explicit path, spectrum and mode.
- **Real-time emulation.** The same models can run in real time with external systems using INET network emulation.

## Installation

| Component | Version |
|---|---|
| [OMNeT++](https://omnetpp.org) | 6.4 |
| [INET](https://inet.omnetpp.org/) | 4.7.0 |
| Python, with development headers | 3.13 |
| [GNPy](https://github.com/Telecominfraproject/oopt-gnpy) | 2.14.0 |
| [pybind11](https://github.com/pybind/pybind11) | 3.0.4 |

Install OMNeT++ and INET with [`opp_env`](https://github.com/omnetpp/opp_env), following its [installation guide](https://github.com/omnetpp/opp_env/blob/main/INSTALL.md):

```bash
mkdir workspace && cd workspace && opp_env init
opp_env install inet-4.7.0 omnetpp-6.4.0
```

Clone this repository into the workspace, next to `inet-4.7.0/`.
Then enter the environment from the workspace:

```bash
opp_env shell inet-4.7.0 omnetpp-6.4.0
```

Inside that shell, go to the folder of the repository and run the installer:

```bash
cd simon    # the folder you cloned into
bash tools/env/install.sh
```

The installer:

1. creates a Python environment in `.venv/`, with GNPy, pybind11 and SimON's own tools;
2. adapts GNPy 2.14 to the numpy version of `opp_env`;
3. generates the build files with the paths of your system (`makemakefiles`, `.oppbuildspec`, `src/Makefile`);
4. compiles the simulator, and checks the result with `ons doctor`.

It writes only inside the repository, and needs an internet connection.
You can run it again at any time: it keeps what is up to date.
Do not install GNPy with `pip` yourself, as it would bring an incompatible numpy.

**In every new shell**, load the environment before using SimON:

```bash
opp_env shell inet-4.7.0 omnetpp-6.4.0
cd simon && source setenv
```

After you update or edit the code:

| Changed | Run |
|---|---|
| C++ or message files | `make all` |
| New or removed C++ files | `make makefiles && make all` |
| Python packages (`tools/`, `ml/`, `demand_generator/`) | `sh tools/env/bootstrap.sh` |
| `opp_env`, or the folder's location | Delete `.venv/`, then `bash tools/env/install.sh` |

For a debug build, use `MODE=debug bash tools/env/install.sh`.

Installing SimON itself through `opp_env` is planned, once it is submitted to the official repository.

## Quick start

Run the examples from the repository root, in a shell with the environment loaded (`source setenv`).

The first one cuts fibers in a four-ROADM mesh:

```bash
opp_run -u Cmdenv -n src:simulations:tests:$INET_ROOT/src \
    -l src/optical_network -l $INET_ROOT/src/INET \
    -f tests/scenario/adaptivecontroller/omnetpp.ini -c Restoration
```

At 0.5 s a cut takes down the lightpath that carries traffic between two hosts.
The controller receives the alarm and reroutes the lightpath, and the hosts see an outage of about 50 ms.
A second demand has a latency bound that no other route meets, so it stays down until its fiber is repaired.

Results are written to `results/`. `results/topology_events.csv` lists the faults and the service state changes.
Remove `-u Cmdenv` to watch the run in the OMNeT++ graphical interface.

`simulations/brittany/` holds larger studies on a five-ROADM mesh, with up to 130 demands:

```bash
opp_run -u Cmdenv -n src:simulations:$INET_ROOT/src \
    -l src/optical_network -l $INET_ROOT/src/INET \
    -f simulations/brittany/omnetpp.ini -c MultiService2
```

`simulations/uc1/` shows an interfering lightpath that breaks a running service, what its UDP and TCP clients see, and how the controller retunes it (`-c InterfererRetune`).

`simulations/ml_admission/` trains two classifiers on GNPy's results and compares them with GNPy in lightpath admission. One command runs the whole study and writes its report:

```bash
python simulations/ml_admission/ml_admission.py
```

`simulations/benchmark/` measures what a run costs (real time, CPU, memory) as lightpaths and client traffic grow, and how long each QoT check takes. The default sweep takes hours; `--help` shows how to shorten it:

```bash
python simulations/benchmark/benchmark.py
```

It writes a report and the time series of each run to `results/benchmark/<date>/`.
Any network gets the same time series with a `PerformanceMonitor` submodule (`src/common/PerformanceMonitor.ned`).

## Building your own scenario

**Demands.** An XML file lists when each service is requested and released:

```xml
<config>
    <timeConfig startTime="0">
        <demand id="1" src="trxA" dst="trxB" rateGbps="100" />
    </timeConfig>
    <timeConfig startTime="10">
        <offDemand id="1" />
    </timeConfig>
</config>
```

The controller chooses the path, mode and spectrum, unless the demand gives them.
See the [demand file reference](docs/demands.md).

**Controller.** Select it in `omnetpp.ini`:

```ini
**.controller.typename = "AdaptiveController"
*.controller.restorationEnabled = true
```

`RmsaController` provisions services. `AdaptiveController` adds restoration, service-state tracking, and retuning of the services that fail for QoT (`qotReaction`).
To add your own, extend one of them and declare it `like IController`.

**Faults.** Use INET's `ScenarioManager` to change a fiber during the run. `disabled` cuts it, and `attenuationPerKm` degrades it:

```ini
*.scenarioManager.script = xml("<x> \
    <set-channel-param t='0.5s' src-module='roadmA' src-gate='out[0]' par='disabled' value='true'/> \
</x>")
```

**Physical layer.** Include `simulations/shared/gnpy_test.ini` at the end of `[General]` to enable GNPy with the shared equipment catalogue.

## Optional tools

- **`ons`** is a command-line tool that generates topologies and traffic, and runs batches of simulations. `ons --help` lists its commands.
- **`demand_generator/`** generates random demand files, with Poisson arrivals and exponential holding times.
- **`ml/`** trains classifiers on datasets produced by the simulator. An exported ONNX model can replace GNPy in lightpath admission.

## Tests

With the environment loaded:

```bash
pytest tests -n auto --dist loadgroup
```

The scenarios are also short, working examples of each feature. See the [test guide](tests/README.md).

## Documentation

- [Demand files](docs/demands.md): dynamic and explicit lightpaths, ODUs and rejection reasons
- [Specification sources](docs/specification-sources.md): where each OpenROADM and ITU-T value comes from, and every simplification
- [GNPy usage](docs/gnpy/gnpy-usage-guide.md) and [parameters](docs/gnpy/gnpy-parameter-guide.md)
- [Tests](tests/README.md): scenarios, and how to add one

## Limitations

- Only Ethernet clients are supported.
- OTN rates, tributary slots and overhead are modeled, but not the continuous frame stream.
- The southbound interface uses OpenROADM vocabulary in XML messages. It is not a NETCONF/YANG interface.
- FEC is a hard threshold: below the required OSNR every frame is lost, and above it none is.

The full list is in [Simplifications](docs/specification-sources.md#simplifications).

## Citation

SimON was first demonstrated in real-time emulation, as part of an optical-mobile digital twin:

```bibtex
@inproceedings{ecoc,
    author = {Brienza, Valent{\'\i}n and Ingl{\'e}s, Lucas and Rattaro, Claudina
              and Anet Neto, Luiz and Morvan, Michel and Castro, Alberto and
              Nuaymi, Loutfi},
    booktitle = {European Conference on Optical Communication (ECOC)},
    title = {Modular \& hybrid physical-digital twin for optical-mobile
             networking},
    year = {2026},
}
```

## Authors and funding

SimON is developed at the Facultad de Ingeniería, Universidad de la República, Uruguay, by Valentín Brienza, Daniel Soria, Francisco Mendez, Francisco Pastori, Santiago Ávila, Claudina Rattaro and Alberto Castro.

This work was supported by ANII (FMV\_1\_2025\_1\_186855, POS\_NAC\_2024\_1\_183216), L'Oréal-UNESCO WIS, and CSIC (22420250200292UD).

## License

SimON is free software under the [GNU Lesser General Public License](LICENSE), version 3 or later.
`src/mlbridge/cnpy.*` is third-party code by Carl Rogers, under the MIT license.
OMNeT++, INET and GNPy have their own licenses. OMNeT++ is free for academic and non-profit use only.
