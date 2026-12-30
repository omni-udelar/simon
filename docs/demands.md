# Demand files

The controller reads its demands from the XML file in `trafficGenerator.configuration`.
A file is a list of `<timeConfig>` blocks: at `startTime` (seconds) each request in the block is handled, in order.

```xml
<config>
    <timeConfig startTime="0">
        <demand id="1" src="trxA.0" dst="trxB.0" rateGbps="100" />
    </timeConfig>
    <timeConfig startTime="10">
        <offDemand id="1" />
    </timeConfig>
</config>
```

Each demand is bidirectional: the reverse direction takes the same path backwards, on the same spectrum.

## `<demand>`

| Attribute | Meaning |
|---|---|
| `id` | Demand id. |
| `src`, `dst` | Transponders, `trx` or `trx.N` for line port N. With no port, any free line port. |
| `rateGbps` | Line rate. Default 100, or the rate of `mode` when that is given. |
| `targetWidthGHz` | Minimum channel width. The channel is never narrower than the mode's spacing. |
| `maxDelayUs` | Propagation delay bound (dynamic demands; stored, not checked, for explicit ones). |
| `txPower` | Launch power of both transmitters (dBm). Without it, each line port's own `txPower`. |
| `path` | Explicit path: see below. |
| `n`, `m` | Explicit spectrum: G.694.1 flexible grid, centre 193.1 THz + n × 6.25 GHz, width m × 12.5 GHz. Always together. |
| `mode` | Explicit operational mode (`OR-W-100G-oFEC-31.6Gbd`, …, or a catalogue mode). |

A demand with none of `path`, `n`/`m` and `mode` is **dynamic**: the controller chooses its path, mode and spectrum (RMSA).
Its admission depends on the controller: reach and hop limits, the latency bound, and, with `gnpyAffectsRouting`, its QoT and the degradation policy.

### Explicit lightpaths

A demand with any of `path`, `n`/`m` or `mode` is **explicit**: a lightpath of the network state to reproduce.
The controller deploys it as given.
It completes what is left out under hardware checks only: a path (the controller's candidate paths, shortest first), a mode both ends support with the demand's rate, the first free spectrum on the path.
There is no reach, hop, latency or QoT check, and no degradation policy: a lightpath below its required OSNR is set up.
Its receivers then report it (uncorrectable frames, the OTSi interface out of service).

`path` lists the switching nodes between the transponders, separated by spaces: `path="roadmA roadmC roadmB"`.
The transponders may be listed too.
`node.N` names node's egress degree, `out[N]`.
It is required where two nodes are joined by parallel fibers.
On a transponder, `.N` is the line port, as in `src`/`dst`.

What the hardware cannot carry is rejected.
The reason is `EXPLICIT_*` in `results/demand_decisions_*.csv`, with its detail; the demand is counted in `rejectedDemands_Explicit`.

| Reason | Cause |
|---|---|
| `EXPLICIT_PATH` | A node that is not under the controller; no link between two consecutive nodes, or no reverse link; a node visited twice; a hop between parallel fibers with no degree named |
| `EXPLICIT_MODE` | An unknown mode; a mode not supported by both transponders (`supportedModes`); a `rateGbps` other than the mode's; no mode for the rate |
| `EXPLICIT_SPECTRUM` | `n` without `m`; a channel outside the band or not starting on a 12.5 GHz slot edge; a width narrower than the mode's channel spacing; a `targetWidthGHz` other than m × 12.5 GHz |
| `EXPLICIT_SLOT_BUSY` | A slot of the channel in use on a link of the path, in either direction |
| `EXPLICIT_PORT_BUSY` | A transponder line port that carries another lightpath |
| `EXPLICIT_NO_CHANNEL` | A switching node degree with no free channel (`numChannelsPerDegree`) |
| `EXPLICIT_ODU` | ODUs that do not fit the OTU of the line rate (below) |

A path over a link or node that is down is not rejected.
The lightpath is provisioned and the service starts out of service (`AdaptiveController`: `outOfService (link)`) until the repair.

Once deployed, an explicit lightpath is an ordinary service: restoration, teardown and the degradation policy treat it as any other.
A reroute gives up its `txPower`, which was set for its old path: the transmitters return to their line ports' own.

### ODUs

Any demand may carry `<ODU>` children, with the OpenROADM `odu` names of the transponder's `otnConfig`.
The `id` is the ODU's index in the line port, 0 to `numODUPerOTU` − 1; the controller places it on both line ports of the lightpath.

```xml
<demand id="1" src="trxA.0" dst="trxB.0" mode="OR-W-100G-oFEC-31.6Gbd">
    <ODU id="0"><rate>ODU0</rate><trib-port-number>1</trib-port-number><trib-slots>3</trib-slots><client-port>4</client-port></ODU>
</demand>
```

The ODUs are created on both transponders once their line ports have the mode, which sets the OTU (100G: OTU4, n × 100G: OTUCn).
They replace the line port's own ODUs while the demand is up.
A client port carried by one of them leaves the ODU that carried it before.
On `<offDemand>` they are deleted, and a transponder with no `otnConfig` derives its ODUs again.
They follow the demand on a reroute.
A layout the OTU cannot hold is rejected (`EXPLICIT_ODU`).
A layout the transponder refuses (a CBR mapping on a client port of another rate) rolls the demand back (`PROVISIONING_FAILED`).

## `<offDemand>`

`<offDemand id="N" />` tears demand N down: its lightpath, its ODUs and its launch power.

## `<qot-lightpath>`

A lightpath to evaluate with GNPy, outside the service database: nothing is provisioned.
See `docs/gnpy/gnpy-usage-guide.md`.
