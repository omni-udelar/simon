# Specification data sources

This file records where each value taken from a specification (OpenROADM, ITU-T) comes from.
Every specification value that enters the code MUST be listed here, with its document, exact location and the file that uses it.
Every deviation, abstraction or simplification of a model MUST be listed in [Simplifications](#simplifications), with the code that makes it.

## Documents

The documents are not included in this repository. OpenROADM, ITU-T, IETF and IEEE publish them.

| Id | Document | Version |
|---|---|---|
| OR-SPEC | OpenROADM MSA Specification | 9.0 (2025-11-06) |
| OR-WDIG5 | OpenROADM MSA W-Port Digital Specification | 5.0 (2021-07-01) |
| OR-WDIG6 | OpenROADM MSA W-Port Digital Specification | 6.0 rev 1.0.1 |
| OR-DEV | OpenROADM Device Model White Paper | 13.1 (March 2024) |
| OR-NET | OpenROADM Network Model White Paper | 13.1 |
| OR-SVC | OpenROADM Service Model White Paper | 13.1 |
| G.709 | ITU-T G.709/Y.1331, Interfaces for the optical transport network | 06/2020 |
| G.698.2 | ITU-T G.698.2, cited by OR-SPEC | 11/2018 |
| G.694.1 | ITU-T G.694.1, Spectral grids for WDM applications: DWDM frequency grid | |
| G.7041 | ITU-T G.7041/Y.1303, Generic framing procedure | |
| RFC 6241 | IETF RFC 6241, Network Configuration Protocol (NETCONF), the device protocol of OR-DEV §5.6 | 06/2011 |
| IEEE 802.3 | IEEE Standard for Ethernet | |

## W-port operational modes

Code: `src/rsa/OperationalMode.cc`.
OR-SPEC sheets: "W 100-200G 31.6 Gbaud Opt Spec" (31.6 GBd modes) and "W 200-400G 63.1 Gbaud Opt Spec" (63.1 GBd modes).

| Value | Sheet row | Values |
|---|---|---|
| Mode name | "Operational-Mode / Media ID" | `OR-W-100G-oFEC-31.6Gbd`, `OR-W-200G-oFEC-31.6Gbd`, `OR-W-200G-oFEC-63.1Gbd`, `OR-W-300G-oFEC-63.1Gbd`, `OR-W-400G-oFEC-63.1Gbd` |
| Modulation | "Line coding" | 100G DP-QPSK, 200G DP-16QAM (31.6); 200G DP-QPSK, 300G DP-8QAM, 400G DP-16QAM (63.1) |
| Symbol rate | "Symbol rate" | 31.57 GBd; 63.1 GBd |
| Channel spacing | "Colorless drop adjacent channel crosstalk penalty" (row note) | 50 GHz; 87.5 GHz |
| Receiver OSNR tolerance | "Receiver OSNR tolerance (Open FEC mode)" | 12, 20.5 dB (31.6); 16, 21, 24 dB (63.1) |
| RX power the tolerance is specified at | same row, note "@ … Rx input power" | −18, −16 dBm (31.6); −18, −16, −14 dBm (63.1) |
| Transmitter OSNR | "Transmitter OSNR" | 37 dB |
| RX power range per channel | "Rcv Input Power Range per Channel" | −20 to +1 dBm |
| RX power penalty | "Rx Input Power Penalty" | per mode, +1 / +2 dB at the sheet's points |
| Residual CD | "(Residual) chromatic dispersion" | min −1000 ps/nm; max 48000 / 24000 (31.6), 24000 / 18000 / 12000 (63.1) |
| CD penalty | "CD penalty" | 0.5 dB at the maximum, linear from 4000 ps/nm |
| Maximum mean PMD | "Maximum mean PMD" | 30 ps (31.6); 25 / 25 / 20 ps (63.1) |
| PMD penalty | "PMD penalty" | 0.5 dB at the maximum, linear from 10 ps (rule of the 63.1 sheet) |
| OSNR reference | Note 2 of both sheets | 0.1 nm at 193.6 THz, per G.698.2 §7.4.2 |

Where the mode values are used:

- `TransceiverControlPlaneFix.cc`: transmitter modulation, baud and TX OSNR; the line rate, which sets the OTU and the
  transmitter datarate (see [OTN](#otn)); receiver modulation, baud,
  `rxSensitivity` (lowest RX-power penalty point) and `maxInputPower` (+1 dBm).
- `GnpyModule.cc` (`buildQoTFromCandidatePath`): baud and TX OSNR of the GNPy lightpath.
- `QoTEngine.cc` (`evaluateModeQoT`): tolerance, CD/PMD curves (passed to GNPy), RX-power penalty.

## FEC and receiver PMs

| Value | Document | Location | Use |
|---|---|---|---|
| oFEC pre-FEC BER threshold 2.0E-2 (NCG 11.1 dB DP-QPSK, 11.6 dB DP-16QAM @ 1E-15) | OR-WDIG5 | oFEC description (overview and FEC section) | `OperationalMode.cc` `OFEC_BER_LIMIT`: anchor of the receiver's pre-FEC BER curve |
| Transponder PMs: `preFECCorrectedErrors`, `FECUncorrectableBlocks`, input power | OR-SPEC | sheet "W PM Spec" | Receiver `preFecBer` PM (no OSNR PM exists) |
| TCAs supported on all analog and digital PMs | OR-SPEC | "W PM Spec" note; OR-DEV §8.3 | Receiver pre-FEC BER TCA, thresholds provisioned by the controller |

## ROADM drop path

| Value | Document | Location | Use |
|---|---|---|---|
| Drop per-channel output power, −22 to +1 dBm | OR-SPEC | sheet "MW-Wr", "Drop Path (A to D)", row "Per channel output power range" | `OXC.dropPchOut` (GNPy `per_degree_pch_out_dbm` on drop paths); test scenarios use −10 dBm |
| Drop per-channel input power, −25 to −9 dBm (50 GHz spacing) | OR-SPEC | same block, row "Per channel input power range per 50 GHz spacing" | Reference |

## Other OpenROADM values

| Value | Document | Location | Use |
|---|---|---|---|
| Maximum client post-FEC BER, 1E-15 | OR-SPEC | sheet "W MUXP functional", row "Maximum bit error ratio client" | Paper reference. Not in the code. |
| `minimum-osnr-margins` | OR-SVC | §3.1.3 "Margin definition" | Pending: service `degraded` state |
| `exceeded-attenuation-crossing-warning`, `threshold-observed-vs-design-attenuation` | OR-SVC | §3.1.3 | `AdaptiveController::onSpanLossChange`, parameter `thresholdObservedVsDesignAttenuation` |
| `spanloss-current` (set by the SDN controller, updated periodically with auto-spanloss), `engineered-spanloss` (data from an external system) | OR-NET | ROADM-to-ROADM link attributes, `span` subtree | `BaseController::onPm` (span loss = OSC output − OSC input power); `OpticalFiber.engineeredSpanloss` |
| `operational-state` {inService, degraded, outOfService} | OR-DEV | states section (`operational-state`) | Pending: service and interface state |
| `change-notification` | OR-DEV | notification model | `src/southbound/AlarmTypes.h` |
| FEC types (`fec-type`: scfec, rsfec, ofec, …) | OR-SVC | service parameter table, item 49 | Not used |

## Southbound provisioning

Code: `src/common/controlplane/XMLMessages.cc` (messages), `src/southbound/SouthboundAPI.cc` (controller side),
`src/switching/controlplane/OXCControlPlaneFix.cc`, `src/xponder/controlplane/TransceiverControlPlaneFix.cc`,
`src/amplifier/controlplane/AmplifierControlPlane.cc` (devices), `src/southbound/OpticalNodeAgent.cc` (reply).

| Value | Document | Location | Use |
|---|---|---|---|
| Devices are configured with NETCONF `edit-config` on `org-openroadm-device`; a `merge` of what the device already has changes nothing | OR-DEV; RFC 6241 | §5.6 (p. 116); RFC 6241 §7.2 | `editConfigMessage`, `parseDeviceConfig`: a `<config>` with an `<org-openroadm-device>`; an object without `operation` is merged, `operation="delete"` deletes it |
| Reply `rpc-reply` with `<ok/>`, or `rpc-error` with `error-type` application, `error-tag` operation-failed, `error-severity` error, `error-message` | RFC 6241 | §4.3, §4.4, Appendix A | `rpcReplyToXML`, `parseRpcReply`; `OpticalNodeAgent::handleAckFromHardware` |
| Interface leaves `name`, `type`, `supporting-port` | OR-DEV | §4.4, sub-tree 11 (p. 32) | NMC-CTP interfaces |
| Interface types `networkMediaChannelConnectionTerminationPoint`, `otsi`, `otnOdu` (identities of `org-openroadm-interfaces`, prefix `openROADM-if`) | OR-DEV | §9.1.3–§9.2.1 provisioning sequences, "set type to" (p. 158–171); §4.15.2 (p. 90) | `type` of every interface |
| `nmc-ctp` `frequency` (THz) and `width` (GHz) | OR-DEV | §4.6.3.2, sub-tree 24, eq. (5) and (6) (p. 41) | `NmcCtpInterface`; the ROADM turns them back into a slot block (`OpticalGrid::getSlotBlockFromFrequency`) |
| `roadm-connections`: `connection-name`, `source/src-if`, `destination/dst-if`; unidirectional; add (SRG add → OMS TX), drop (OMS RX → SRG drop), express (OMS RX → OMS TX); the frequency and width of the two NMC-CTPs must match | OR-DEV | §4.6.4, sub-tree 25 (p. 42–43) | `RoadmConnection`; `OXCControlPlaneFix::applyConfig` refuses a connection whose interfaces differ |
| Names: NMC interface `NMC-<port>-<frequency>`, roadm-connection `<src-if>-to-<dst-if>`, OTSi `OTSI-<port>` | OR-DEV | §9.2.1.2 (p. 171), §9.2.1.3 (p. 172), §9.3.1 (p. 177); §9.1.4.3 step 8 (p. 166) | `nmcInterfaceName`, `roadmConnectionName`, `otsiInterfaceName` (`src/southbound/AlarmTypes.h`) |
| Deletion: the roadm-connection, then its NMC-CTP interfaces | OR-DEV | §9.3.1 (p. 177) | `SouthboundAPI::sendToSwitchingNode`, `OXCControlPlaneFix::applyConfig` |
| `otsi` `frequency`, `transmit-power`, `optical-operational-mode` | OR-DEV | §4.15.2, sub-tree 52 (p. 91); §9.1.4.3 step 8 (p. 166) | `OtsiInterface`; `TransceiverControlPlaneFix::configureOtsi` |
| `line-amplifier` `amp-number`, `target-gain` | OR-DEV | §4.7 (p. 46) | `LineAmplifier`; `AmplifierControlPlane` |

## ITU-T

| Value | Document | Location | Use |
|---|---|---|---|
| OSNR measured in 0.1 nm | G.698.2 | §7.4.2 | Reference of every mode OSNR |
| Flexible grid: centre 193.1 THz + n × 6.25 GHz, width m × 12.5 GHz | G.694.1 | §7, flexible DWDM grid | `n`, `m` of explicit demands (`src/rsa/ExplicitLightpath.cc`) |

## OTN

Code: `src/xponder/otn/OtnTypes.cc` (values), `src/xponder/otn/` (data plane), `src/xponder/controlplane/TransceiverControlPlaneFix.cc` (provisioning).

| Value | Document | Location | Use |
|---|---|---|---|
| OTU types: OTU1/2/3/4, OTU25/50, OTUCn | G.709 | Table 7-1 | `OtuRate`, `otuForLineRate` |
| ODU nominal bit rates (ODU0..4, ODU2e, ODU25/50, ODUCn, ODUflex(CBR), ODUflex(IMP,s)) | G.709 | Table 7-2, §12.2.6 | `oduBitrate` |
| ODUflex(GFP,n,k) rates: ODU2.ts 1 249 177.230, ODU3.ts 1 254 470.354, ODU4.ts 1 301 467.133 kbit/s; k by n (≤ 8, ≤ 32, ≤ 80) | G.709 | Table 7-8 | `oduBitrate` |
| OPU payload nominal bit rates | G.709 | Table 7-3 | `opuPayloadBitrate`: the rate an ODU serves GFP-F and IMP frames at, and the transmitter datarate |
| 25/50/200/400GBASE-R stream rates into ODUflex(CBR): 25 781 250, 51 562 500, 206 250 000, 412 500 000 kbit/s | G.709 | §17.13.1, §17.13.3, Table 17-18 (X) | `oduBitrate`, `opuPayloadBitrate` |
| Tributary slots per OPU: OPU1 2, OPU2 8, OPU3 32, OPU4 80, OPU25 20, OPU50 40 (1.25G); OPUCn 20n (5G) | G.709 | §7.4, Table 7-9 | `numTributarySlots` |
| Tributary slots of a fixed-rate ODUj | G.709 | Table 7-9 | `tributarySlotsRequired` |
| Tributary slots of an ODUflex: M = ceil(rate·(1+tol+60 ppm)/(ODTU.1·(1−20 ppm))); n for ODUflex(GFP) in OPUk, ceil(n/4) in OPUCn | G.709 | equations 19-1a/b, 20-1a/b | `tributarySlotsRequired` |
| ODTU.ts nominal bandwidth: ODTU2.ts 1 249 409.620, ODTU3.ts 1 254 703.729, ODTU4.ts 1 301 709.251, ODTU25/50.ts 1 314 960.507, ODTUCn.ts 5 240 886.372 kbit/s | G.709 | Table 7-7 | `tributarySlotsRequired` |
| ODUflex tolerance 100 ppm, ODTU tolerance 20 ppm | G.709 | Tables 7-2, 7-7 | `tributarySlotsRequired` |
| Multiplex payload types PT 20 (OPU1, AMP), 21 (OPU2/3/4/25/50), 22 (OPUCn) | G.709 | Table 7-10, Table 15-9 | `multiplexPayloadType` |
| Client payload types: 05 GFP, 07 1000BASE-X/100GBASE-R, 03 10GBASE-R (BMP), 30/31/32/33 25/200/400/50GBASE-R, 1D IMP | G.709 | Table 15-9 | `payloadType`; the ODU sink drops frames of another payload type |
| Ethernet client to ODU: 1GE → ODU0, 10GE → ODU2e, 100GE → ODU4, 25/50/200/400GE → ODUflex(CBR); packets → GFP-F into ODUk/ODUflex(GFP), IMP into ODUflex(IMP) | G.709 | §17.4, §17.7, §17.2.4, §17.11, §17.13 | `isValidMapping`, `cbrClientBitrate` |
| GFP-F core and type headers, 8 bytes, no payload FCS | G.7041 | §6.1 | `mappingCost` |
| Ethernet preamble, SFD and minimum IPG, 20 bytes | IEEE 802.3 | clauses 3, 4 | `mappingCost` (CBR, IMP) |
| odu-rate identities, `oduflex-gfp-num-ts`, `oduflex-cbr-service`, `oduflex-imp-s`, `otucn-n-rate` | OR-DEV | §4.15 (sub-trees 49, 50), §4.17 | `otnConfig` and demand `<ODU>` names, the `odu` leaves of the ODU interfaces (`XMLMessages.cc`) |
| `parent-odu-allocation`: `trib-port-number`, `trib-slots`, `opucn-trib-slots` (A.B, A = 1..n, B = 1..20) | OR-DEV | §4.15, sub-tree 50 | `otnConfig` XML, `TributarySlotMap` numbering |
| Transponder ODU function ODU-TTP-CTP; muxponder HO ODU-TTP with LO ODU-CTP | OR-DEV | §4.8.4.2, Table 7 | `ODUWrapper` (LO termination), `OTUWrapper` (OTU and HO ODU) |
| 400GE transponder: ODUflex(400GE) in TS 1.1–4.20 of an OTUC4 | OR-DEV | §4.8.5.2, Table 8 | Reference: `tributarySlotsRequired` gives 80 |

## Simplifications

Each entry: what the model simplifies, and where. The same statement MUST also be in the code.

### Operational modes and specification gaps — `src/rsa/OperationalMode.cc`

- PMD penalty: the 63.1 GBd sheet's rule (linear from 10 ps to 0.5 dB at the maximum) is applied to the 31.6 GBd modes too;
  their sheet only gives the 0.5 dB point.
- RX power below the lowest penalty point the sheet gives is rejected (too weak), even inside the −20 dBm range
  (400G: −18 dBm).
- Roll-off is not part of the mode; it stays a transmitter parameter (the spec allows 0.05 to 0.2).
- Penalties not modeled: PDL, colorless-drop crosstalk, adjacent-channel crosstalk, SOP tracking, RX transients.
- Only single-carrier modes; no sub-100G OpenROADM line rates; no multi-carrier (e.g. 400G as 2×200G).
- Modes for devices that are not OpenROADM compliant come from a catalogue file (`BaseController.modeCatalog`) and are
  not cited. `tests/scenario/qot/mode_catalog.json` (and its copy in `simulations/brittany/`) is illustrative: 12.5G and 50G DP-QPSK with the 100G
  mode's overhead, OSNR tolerance scaled from its 12 dB by baud rate, the 100G mode's penalties.

### RSA — `src/rsa/Modulation.cc`, `src/rsa/algorithms/Dijkstra.cc`

- Reach and hop limits are SimON's heuristics, not OpenROADM values; the RSA does not consult GNPy.
- Slots come from the operational mode's channel spacing (or the demand's target width if wider): 4 slots for the
  50 GHz OpenROADM modes, 7 for the 87.5 GHz ones.

### Transponder — `src/xponder/controlplane/TransceiverControlPlaneFix.cc`

- Frames carry client bits only (no OTU/ODU/OPU overhead, FlexO or oFEC), so they leave at the OPU payload rate
  of the mode's OTU (OTU4: 104.356 Gbit/s; OTUCn: n × 104.818 Gbit/s), not at the line rate.
- A mode rate no OTU has (catalogue modes, e.g. 12.5G) gets the smallest OTU above it, and the transmitter keeps the
  mode's rate: the OTU then offers more tributary slots than the line carries. OTUCn-M sub-rates are not modeled.
- An OTU rate configured in `otnConfig` that differs from the operational mode's is replaced by the mode's (the
  line sets it), with a warning.
- The line port of a sliceable transponder accepts several lightpaths, but has one laser and one receiver, on the
  channel provisioned last: a new service on the port leaves the far ends of the earlier ones without light. Sliceable
  transponders therefore raise no `portLossOfLight` (`OpticalDestreamingReceiver.lossOfLightAlarm`), and client traffic
  crosses only the last lightpath. A fiber cut is still reported at the end of its span (`lossOfSignal`).

### OTN — `src/xponder/otn/`, `src/xponder/controlplane/TransceiverControlPlaneFix.cc`

- No continuous OTN frame stream: each client frame carries the ODU and OTU overhead fields as tags. There is no
  framing, multiframe, justification or idle signal; frames keep their client length.
- An ODU charges its client mapping as time: GFP-F frames take (L + 8 B) at the OPU payload rate; CBR frames take
  (L + 20 B) at the client's Ethernet rate (the PHY stream passes unchanged, so the ODU never limits a client at its
  nominal rate); IMP frames take (L + 20 B) × 66/64 at the OPUflex payload rate. Transcoding (GFP-T, 256B/257B) and
  the 100 ppm tolerances are not modeled.
- Low-order ODUs are paced at their own rate, so the high-order ODU adds no serialization (time-division
  multiplexing); frames of different ODUs then queue only at the transmitter.
- Client ports reach the ODU classifier through one shared Ethernet link (`OpticalTransponder.switchDatarate`, 800 Gbit/s),
  where a real transponder maps each port to its ODU directly. Clients are isolated by their ODUs only while their
  total rate stays below it.
- Ethernet only: no SDH, Fibre Channel, SDI or other CBR clients, no ODUflex(FlexE), no ODU25/ODU50 as low-order
  ODUs, no 2.5G tributary slots (OPU2/OPU3 use 1.25G slots, PT 21), no ODU cross-connects or TCM.
- The receiver demultiplexes by TPN and drops frames whose announced ODU or tributary slots differ from its own
  (dMSIM), and the ODU sink drops frames of another payload type (dPLM) or trail trace (dTIM). None of these raises
  an alarm or inserts AIS: the client just loses the frames.
- With no OTN configured, each OTU's ODUs are derived: one ODU on an OTUk is the OTUk's own ODUk (GFP-F); several
  share it equally as ODUflex(GFP) (1.25G slots) or ODUflex(IMP,s) (OTUCn). They are derived again when the
  operational mode changes the OTU.
- Tributary slots without `trib-slots` are the lowest free ones (OpenROADM requires them explicit). The controller
  provisions the ODUs a demand gives (`<ODU>`, as ODU interfaces merged and deleted) but does not choose ODUs itself.
- A demand's ODUs are the same at both ends (ids, client ports, tributary slots).
- A transponder with no `otnConfig` derives its ODUs again once the configured ODUs of a line port are all deleted;
  an OpenROADM device keeps only what it is told.
- A client port rides one ODU: a configured ODU takes it from a derived one. OpenROADM refuses a second ODU
  connection on a client port instead.
- `processingBitrate` on an ODU or OTU wrapper replaces the rate its type gives, without the mapping overhead
  (test scenarios use it as a throttle).

### Receiver QoT — `src/xponder/transmission/OpticalDestreamingReceiver.cc`, `src/gnpy/QoTEngine.cc`

- FEC is a hard threshold: below the required OSNR every frame is uncorrectable, above it none is (no waterfall).
- The RX-power penalty is applied by SimON (GNPy has none); CD and PMD penalties are GNPy's.
- Pre-FEC BER: the AWGN curve of the modulation (8QAM approximated), shifted so the required OSNR gives 2.0E-2.
  Only the anchor is from OpenROADM. The BER is deterministic, with no counting noise.
- The receiver measures on every frame and on every laser announcement of its channel (the line is always framed),
  not over PM bins.
- TCAs fire on the crossing measurement, not per 15-min bin. The interface state has no hold-off and no DEG counter.

### Amplifier — `src/OpticalAmplifier.cc`, `src/gnpy/QoTEngine.cc`

- A gain set on an EDFA at runtime (`target-gain`, or `gainTarget` by the ScenarioManager) is kept as it is: power
  mode and the GA optimizer leave that EDFA alone, with no output VOA, and the power deviation it leaves carries on to
  the next spans. Tilt and the amplifier's operating mode are not configurable.

### ROADM — `src/switching/OXC.ned`, `src/gnpy/QoTEngine.cc`

- A ROADM only attenuates to its targets: there is no degree preamplifier. A signal reaching it below the drop
  target stays below it.

### Span loss — `src/controller/BaseController.cc`, `src/southbound/OpticalNodeAgent.cc`, `src/common/BuildTopology.cc`

- OSC power PMs are reported on change (≥ 0.1 dB) and at start-up, instead of being polled periodically.
- Default engineered span loss: the span's nominal loss + 3 dB (end-of-life allowance), unless the fiber sets it.
- The first measured span loss is the commissioning baseline for the worst-fiber computation.

### Explicit lightpaths — `src/controller/BaseController.cc`, `src/rsa/ExplicitLightpath.cc`

- Symmetric only: the reverse direction takes the same path backwards on the same n, m and mode.
- The controller books whole 12.5 GHz slots from 191.6 THz, so a channel must start on a slot edge (n − m even);
  G.694.1 allows any n.
- A channel narrower than the mode's channel spacing is rejected, standing in for the filtering penalty GNPy does
  not apply: OpenROADM gives the spacing (50, 87.5 GHz), not a penalty for a narrower filter.
- A rate with no mode both ends support is rejected; the modes are tried in the modulation table's order.

### Southbound provisioning — `src/southbound/SouthboundAPI.cc`, `src/common/controlplane/XMLMessages.cc`

- Provisioning is a NETCONF-style `edit-config` reduced to the objects the devices use: NMC-CTP interfaces and
  `roadm-connections` on ROADMs and OXCs, OTSi and ODU interfaces on transponders, `line-amplifier` on amplifiers.
  There are no NETCONF sessions, capabilities, candidate datastore, commit, locks or YANG validation; each
  `edit-config` goes to the running configuration and is applied as a whole or refused.
- The `operation` attribute has no `nc:` namespace; `merge` is the default and `delete`/`remove` deletes. A `delete`
  of an object the device does not have is not an error (NETCONF answers `data-missing`): a rollback deletes the
  whole lightpath, also on the node that refused it.
- Not modeled: OTS, OMS and MC-TTP interfaces under the NMC-CTPs (the ports are always in service; the NMC-CTP sits
  directly on the port), `administrative-state` (an interface is in service once created), `opticalControlMode` and
  `target-output-power` (the ROADM sets its outputs from `targetPchOut` and `dropPchOut`), `circuit-id`,
  `supporting-circuit-pack-name`, `supporting-interface-list`, circuit packs and their ports, OTSi-group and OTU
  interfaces (the OTU follows the operational mode), `odu-connection` (the ODU names its client port), and
  `provision-mode`, `otsi-rate`, `modulation-format` and `fec` (the operational mode sets them).
- The NMC-CTP `width` is the whole slot block (m × 12.5 GHz), without OR-DEV eq. (6)'s 2 × 4 GHz dead bands; the
  frequency of an NMC-CTP and of an OTSi is a slot block's centre. Ports are the node's gate names (`in[k]`,
  `out[k]`, `add[i]`, `drop[i]`), one per direction, instead of bidirectional degree TTPs and SRG PPs; turn-back
  (add to drop) connections are refused.
- Transponder interfaces are named after where they are and found by name: `OTSI-lineIn[k]` (line port k, as the
  receiver's notifications name it, both directions) and `ODU-odu[j]` (the transponder's ODU module j, whose OTU is
  line port j / numODUPerOTU). They carry no `supporting-port`.
- The `odu` leaves are flat inside `<odu>`, with the names of the demand and `otnConfig` files (`trib-port-number`
  and `trib-slots` are under `parent-odu-allocation` in OpenROADM, `exp-payload-type` under `opu`).
- SimON extensions: `demand-id` (the service the laser carries) and `pre-fec-ber-tca-high`/`-low` (the receiver's
  pre-FEC BER TCA thresholds) in the `otsi` container; `client-port` and `client-mapping` in the `odu` container.
- A `transmit-power` deleted (`<transmit-power operation="delete"/>`) returns the transmitter to its port's own
  launch power; one not given is left as it is.
- A reroute keeps the transponder line ports provisioned and lit; only the cross-connects are deleted and created.
  The transponder's OTSi interface is merged again with the new frequency (a retune).

### Control plane — `src/controller/AdaptiveController.cc`

- degraded comes only from the pre-FEC BER TCA; its thresholds are the BER at the mode's minimum OSNR margin
  and 1 dB above it.
