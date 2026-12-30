"""Run GNPy's ``transmission_main_example`` standalone and parse its stdout.

This is the *reference* side of the validation: the same 80 km SSMF + std_low_gain
EDFA span the OMNeT++ scenario replicates, evaluated by GNPy itself. Both sides are
fed the *same* equipment catalog (the scenario's ``eqpt_config.json``) so any QoT
difference is attributable to the C++ QoT engine, not to catalog drift.

GNPy prints, at the destination transceiver:

* a ``--show-channels`` table: ``Ch#, freq THz, power dBm, OSNR-ASE, SNR-NLI, GSNR``
  (all signal-bandwidth, tx_osnr-inclusive);
* a ``Transceiver <dest>`` block with mean GSNR/OSNR/CD/PMD;
* an ``Edfa <uid>`` block with effective gain and Delta_P.

Note: GNPy places its comb at 191.35..195.10 THz whereas the ONS grid lands at
191.325..195.075 THz -- a fixed 25 GHz offset from a grid-definition detail, not a
physics difference. Per-channel comparison therefore interpolates GNPy's smooth
GSNR(frequency) curve onto the simulator's frequencies (see ``test_transmission_match``).
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from dataclasses import dataclass
from importlib import metadata

import numpy as np

# Strips the ANSI colour escapes GNPy wraps around headline numbers.
_ANSI = re.compile(r"\x1b\[[0-9;]*m")


@dataclass
class GnpyReference:
    version: str
    command: str
    # Per-channel arrays, sorted by ascending frequency.
    freq_hz: np.ndarray
    gsnr_db: np.ndarray
    osnr_ase_db: np.ndarray
    snr_nli_db: np.ndarray
    # Aggregates over the channel comb.
    gsnr_mean: float
    gsnr_min: float
    gsnr_max: float
    osnr_ase_mean: float
    # Destination-transceiver block (mean values reported by GNPy).
    tx_gsnr_signal_bw_db: float
    tx_osnr_ase_signal_bw_db: float
    tx_gsnr_01nm_db: float
    cd_ps_nm: float
    pmd_ps: float
    # EDFA block.
    edfa_gain_db: float
    edfa_delta_p_db: float


def default_topology() -> str:
    """Path to GNPy's bundled ``edfa_example_network.json`` (matches the NED scenario)."""
    import gnpy

    return os.path.join(os.path.dirname(gnpy.__file__), "example-data", "edfa_example_network.json")


def _find_cli() -> str:
    exe = shutil.which("gnpy-transmission-example")
    if exe is None:
        raise FileNotFoundError("gnpy-transmission-example not on PATH (activate the repo venv)")
    return exe


def _parse_channels(text: str):
    """Extract the ``--show-channels`` table -> (freq_hz, osnr_ase, snr_nli, gsnr) arrays."""
    freq, osnr, nli, gsnr = [], [], [], []
    in_table = False
    for line in text.splitlines():
        if line.lstrip().startswith("Ch. #"):
            in_table = True
            continue
        if not in_table:
            continue
        parts = line.split()
        # Data rows: idx, freq_THz, power_dBm, osnr_ase, snr_nli, gsnr
        if len(parts) != 6 or not parts[0].isdigit():
            continue
        try:
            _, f_thz, _pwr, osnr_ase, snr_nli, g = (float(p) for p in parts)
        except ValueError:
            continue
        freq.append(f_thz * 1e12)
        osnr.append(osnr_ase)
        nli.append(snr_nli)
        gsnr.append(g)
    if not freq:
        raise ValueError("no per-channel rows parsed from GNPy output (missing --show-channels?)")
    order = np.argsort(freq)
    return (
        np.asarray(freq)[order],
        np.asarray(osnr)[order],
        np.asarray(nli)[order],
        np.asarray(gsnr)[order],
    )


def _block(text: str, header: str) -> str:
    """Return the indented body following a ``header`` line (until the next unindented line)."""
    lines = text.splitlines()
    out = []
    capturing = False
    for line in lines:
        if line.strip() == header:
            capturing = True
            continue
        if capturing:
            if line and not line[0].isspace():
                break
            out.append(line)
    return "\n".join(out)


def _field(block: str, label: str, optional: bool = False) -> float:
    m = re.search(re.escape(label) + r"\s*:?\s*(-?\d+(?:\.\d+)?)", _ANSI.sub("", block))
    if not m and optional:
        return float("nan")
    if not m:
        raise ValueError(f"field {label!r} not found in GNPy block")
    return float(m.group(1))


def run_gnpy(
    eqpt: str,
    topology: str | None = None,
    source: str = "Site_A",
    dest: str = "Site_B",
    extra_args: tuple[str, ...] = (),
) -> GnpyReference:
    """Run GNPy on ``topology`` with equipment ``eqpt`` and parse the receiver QoT."""
    exe = _find_cli()
    topo = topology or default_topology()
    argv = [exe, topo, "-e", eqpt, source, dest, "--show-channels", *extra_args]
    proc = subprocess.run(argv, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"gnpy-transmission-example failed (rc={proc.returncode}):\n{proc.stderr}"
        )
    text = proc.stdout

    freq, osnr_ase, snr_nli, gsnr = _parse_channels(text)
    tx_block = _block(text, f"Transceiver {dest}")
    edfa_block = _block(text, "Edfa Edfa1")

    return GnpyReference(
        version=metadata.version("gnpy"),
        command=" ".join(argv),
        freq_hz=freq,
        gsnr_db=gsnr,
        osnr_ase_db=osnr_ase,
        snr_nli_db=snr_nli,
        gsnr_mean=float(np.mean(gsnr)),
        gsnr_min=float(np.min(gsnr)),
        gsnr_max=float(np.max(gsnr)),
        osnr_ase_mean=float(np.mean(osnr_ase)),
        tx_gsnr_signal_bw_db=_field(tx_block, "GSNR (signal bw, dB)"),
        tx_osnr_ase_signal_bw_db=_field(tx_block, "OSNR ASE (signal bw, dB)"),
        tx_gsnr_01nm_db=_field(tx_block, "GSNR (0.1nm, dB)"),
        cd_ps_nm=_field(tx_block, "CD (ps/nm)"),
        pmd_ps=_field(tx_block, "PMD (ps)"),
        edfa_gain_db=_field(edfa_block, "effective gain(dB)"),
        # GNPy prints "Delta_P (dB): None" in gain mode
        edfa_delta_p_db=_field(edfa_block, "Delta_P (dB)", optional=True),
    )
