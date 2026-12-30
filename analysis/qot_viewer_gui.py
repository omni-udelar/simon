#!/usr/bin/env python3
"""
QoT Viewer GUI — Interactive viewer with publication-quality vector PDF export.

Combines the HTML viewer's interface (dropdowns, view toggle, detail panel)
with matplotlib's rendering (true vector PDF/SVG, networkx topology).

Usage:
    python3 qot_viewer_gui.py                          # opens file dialog
    python3 qot_viewer_gui.py qot_visualization.json   # loads directly

Requirements:
    pip install matplotlib networkx numpy
"""

import sys
import os
import json
import math
import colorsys
from collections import defaultdict
import tkinter as tk
from tkinter import ttk, filedialog, scrolledtext

import matplotlib
matplotlib.use("TkAgg")
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg, NavigationToolbar2Tk
from matplotlib.figure import Figure
from matplotlib.lines import Line2D
import networkx as nx
import numpy as np


# ═══════════════ Constants ═══════════════

ELEM_STYLE = {
    "Transceiver": ("s", 300, True),
    "Roadm":       ("o", 400, True),
    "Fiber":       ("D", 120, False),
    "Edfa":        ("^", 150, False),
}
TYPE_ABBREV = {"Transceiver": "Trx", "Fiber": "Fib", "Edfa": "Amp", "Roadm": "Rdm"}

SLOT_WIDTH_THZ = 0.0125  # 12.5 GHz ITU-T flexi-grid slot


# ═══════════════ Helpers ═══════════════

def shorten_label(nid):
    for prefix in ("trx ", "roadm "):
        if nid.startswith(prefix):
            return nid[len(prefix):]
    return nid


def shorten_uid(uid, maxlen=30):
    for prefix in ("trx ", "roadm ", "fiber ", "edfa "):
        if uid.startswith(prefix):
            uid = uid[len(prefix):]
            break
    return uid[:maxlen]


def margin_color(m):
    if m is None:   return "#cccccc"
    if m < 0:       return "#e74c3c"
    if m < 5:       return "#f39c12"
    return "#2ecc71"


def fmt(v, hi=90, lo=-95):
    if v >= hi:  return ">90"
    if v <= lo:  return "<-90"
    return f"{v:.1f}"


def rgb_to_hex(rgb):
    """Convert (r,g,b) floats [0..1] to '#rrggbb'."""
    return "#{:02x}{:02x}{:02x}".format(
        int(rgb[0] * 255), int(rgb[1] * 255), int(rgb[2] * 255))


def build_demand_colors(snapshots):
    ids = sorted({lp["demandId"] for s in snapshots for lp in s["lightpaths"]})
    n = len(ids) or 1
    return {d: colorsys.hsv_to_rgb(i / n, 0.8, 0.9) for i, d in enumerate(ids)}


def demand_label(lp):
    """Return a human-readable label like 'D1 (fwd)' or 'D1 (bwd)'."""
    did = lp.get("demandId", -1)
    orig = lp.get("originalDemandId", did)
    if did < 0:
        return "D?"
    dir_s = "fwd" if (did & 1) == 0 else "bwd"
    return f"D{orig} ({dir_s})"


def elem_demand_label(elem):
    """Return a human-readable label for an element state record."""
    did = elem.get("demandId", -1)
    orig = elem.get("originalDemandId", did)
    if did < 0:
        return "probe"
    dir_s = "fwd" if (did & 1) == 0 else "bwd"
    return f"D{orig} ({dir_s})"


def demand_bar_width(lp, grid_min_thz):
    """Compute bar width in THz from lightpath slot allocation."""
    ns = lp.get("numSlots", 0)
    if ns > 0:
        return ns * SLOT_WIDTH_THZ
    return SLOT_WIDTH_THZ * 3  # fallback: 37.5 GHz (typical 32 GBaud)


def demand_freq_range(lp, grid_min_thz):
    """Return (fmin, fmax) in THz for the demand's allocated spectrum block."""
    s0 = lp.get("slotStart", -1)
    s1 = lp.get("slotEnd", -1)
    if s0 >= 0 and s1 >= 0:
        flo = grid_min_thz + s0 * SLOT_WIDTH_THZ
        fhi = grid_min_thz + (s1 + 1) * SLOT_WIDTH_THZ
        return flo, fhi
    ns = lp.get("numSlots", 3)
    hw = ns * SLOT_WIDTH_THZ / 2
    fc = lp.get("freqTHz", 0)
    if fc <= 0:
        return 0, 0
    return fc - hw, fc + hw


def freq_to_slot(freq_thz, grid_min_thz):
    """Convert frequency (THz) to flexi-grid slot index."""
    return int(round((freq_thz - grid_min_thz) / SLOT_WIDTH_THZ))


# ═══════════════ Main Application ═══════════════

class QoTViewer(tk.Tk):
    def __init__(self, initial_path=None):
        super().__init__()
        self.title("QoT Viewer")
        self.geometry("1500x900")

        # ── state ──
        self.data = None
        self.G = None
        self.pos = None
        self.labels = {}
        self.demand_colors = {}
        self.metadata = {}
        self.snap_idx = 0
        self.lp_idx = 0
        self.view = "topology"        # topology | spectrum | demand
        self.spectrum_uid = None       # node whose spectrum is shown
        self.selected_uid = None
        self._evo_elems = []           # cached per-demand element list
        self._label_offset = 0.02
        self._demand_slot_info = {}    # demandId -> {numSlots, slotStart, slotEnd, barWidth}

        # Axis limits (None = auto)
        self._fmin = None
        self._fmax = None
        self._dbmin = None
        self._dbmax = None
        self._snrmin = None
        self._snrmax = None

        self._build_ui()

        if initial_path:
            self._load(initial_path)

    # ────────────── UI construction ──────────────

    def _build_ui(self):
        # toolbar row 1
        tb = ttk.Frame(self, padding=4)
        tb.pack(fill=tk.X)

        ttk.Button(tb, text="Open", command=self._open_dlg).pack(side=tk.LEFT, padx=2)
        ttk.Separator(tb, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=6)

        ttk.Label(tb, text="Snapshot:").pack(side=tk.LEFT)
        self.snap_cb = ttk.Combobox(tb, state="disabled", width=50)
        self.snap_cb.pack(side=tk.LEFT, padx=2)
        self.snap_cb.bind("<<ComboboxSelected>>", lambda e: self._on_snap())

        # snapshot arrow buttons
        ttk.Button(tb, text="\u25C0", width=2,
                   command=self._snap_prev).pack(side=tk.LEFT)
        ttk.Button(tb, text="\u25B6", width=2,
                   command=self._snap_next).pack(side=tk.LEFT)

        ttk.Label(tb, text="  Lightpath:").pack(side=tk.LEFT)
        self.lp_cb = ttk.Combobox(tb, state="disabled", width=42)
        self.lp_cb.pack(side=tk.LEFT, padx=2)
        self.lp_cb.bind("<<ComboboxSelected>>", lambda e: self._on_lp())

        # Element selector (visible only in Per Demand view)
        self._elem_lbl = ttk.Label(tb, text="  Element:")
        self.elem_cb = ttk.Combobox(tb, state="disabled", width=28)
        self.elem_cb.bind("<<ComboboxSelected>>", lambda e: self._on_elem())

        ttk.Separator(tb, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=6)

        self.vv = tk.StringVar(value="topology")
        ttk.Radiobutton(tb, text="Topology", variable=self.vv,
                        value="topology", command=self._on_view).pack(side=tk.LEFT)
        ttk.Radiobutton(tb, text="Per Demand", variable=self.vv,
                        value="demand", command=self._on_view).pack(side=tk.LEFT)

        ttk.Separator(tb, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=6)

        # back to topology button (hidden by default)
        self.back_btn = ttk.Button(tb, text="\u2190 Topology", command=self._back_to_topo)

        ttk.Separator(tb, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=6)
        ttk.Button(tb, text="PDF", command=self._pdf).pack(side=tk.LEFT, padx=2)
        ttk.Button(tb, text="PNG", command=self._png).pack(side=tk.LEFT, padx=2)
        ttk.Button(tb, text="SVG", command=self._svg).pack(side=tk.LEFT, padx=2)

        self.info_lbl = ttk.Label(tb, text="", foreground="gray")
        self.info_lbl.pack(side=tk.RIGHT, padx=8)

        # toolbar row 2: axis limits
        tb2 = ttk.Frame(self, padding=2)
        tb2.pack(fill=tk.X)

        self._sv_fmin = tk.StringVar()
        self._sv_fmax = tk.StringVar()
        self._sv_dbmin = tk.StringVar()
        self._sv_dbmax = tk.StringVar()
        self._sv_snrmin = tk.StringVar()
        self._sv_snrmax = tk.StringVar()

        ttk.Label(tb2, text="Freq:").pack(side=tk.LEFT, padx=(4, 0))
        ttk.Label(tb2, text="min").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_fmin, width=8).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="max").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_fmax, width=8).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="THz").pack(side=tk.LEFT, padx=(0, 6))

        ttk.Separator(tb2, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=4)

        ttk.Label(tb2, text="Power:").pack(side=tk.LEFT, padx=(4, 0))
        ttk.Label(tb2, text="min").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_dbmin, width=6).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="max").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_dbmax, width=6).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="dBm").pack(side=tk.LEFT, padx=(0, 6))

        ttk.Separator(tb2, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=4)

        ttk.Label(tb2, text="SNR:").pack(side=tk.LEFT, padx=(4, 0))
        ttk.Label(tb2, text="min").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_snrmin, width=6).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="max").pack(side=tk.LEFT)
        ttk.Entry(tb2, textvariable=self._sv_snrmax, width=6).pack(side=tk.LEFT, padx=1)
        ttk.Label(tb2, text="dB").pack(side=tk.LEFT, padx=(0, 6))

        ttk.Separator(tb2, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=4)

        ttk.Button(tb2, text="Apply", command=self._apply_limits).pack(side=tk.LEFT, padx=4)
        ttk.Button(tb2, text="Auto", command=self._reset_limits).pack(side=tk.LEFT, padx=2)

        # main pane
        pw = ttk.PanedWindow(self, orient=tk.HORIZONTAL)
        pw.pack(fill=tk.BOTH, expand=True)

        # matplotlib canvas
        cf = ttk.Frame(pw)
        self.fig = Figure(figsize=(12, 8), dpi=100)
        self.mpl_canvas = FigureCanvasTkAgg(self.fig, master=cf)
        self.mpl_canvas.get_tk_widget().pack(fill=tk.BOTH, expand=True)
        NavigationToolbar2Tk(self.mpl_canvas, cf)
        self.mpl_canvas.mpl_connect("button_press_event", self._on_click)
        pw.add(cf, weight=4)

        # detail panel
        df = ttk.Frame(pw, width=310)
        ttk.Label(df, text="Element Details",
                  font=("Segoe UI", 11, "bold")).pack(fill=tk.X, padx=8, pady=(8, 2))
        self.dtxt = scrolledtext.ScrolledText(df, wrap=tk.WORD,
                                              font=("Consolas", 9), width=36)
        self.dtxt.pack(fill=tk.BOTH, expand=True, padx=4, pady=4)
        self.dtxt.insert(tk.END, "Open a JSON file to begin.")
        self.dtxt.config(state=tk.DISABLED)
        pw.add(df, weight=0)

        # key bindings
        self.bind("<Escape>", lambda e: self._back_to_topo())
        self.bind("<Left>", lambda e: self._snap_prev())
        self.bind("<Right>", lambda e: self._snap_next())

    # ────────────── axis limit controls ──────────────

    def _apply_limits(self):
        def parse(sv):
            s = sv.get().strip()
            if not s:
                return None
            try:
                return float(s)
            except ValueError:
                return None

        self._fmin = parse(self._sv_fmin)
        self._fmax = parse(self._sv_fmax)
        self._dbmin = parse(self._sv_dbmin)
        self._dbmax = parse(self._sv_dbmax)
        self._snrmin = parse(self._sv_snrmin)
        self._snrmax = parse(self._sv_snrmax)
        self._render()

    def _reset_limits(self):
        self._fmin = self._fmax = self._dbmin = self._dbmax = None
        self._snrmin = self._snrmax = None
        for sv in (self._sv_fmin, self._sv_fmax, self._sv_dbmin,
                   self._sv_dbmax, self._sv_snrmin, self._sv_snrmax):
            sv.set("")
        self._render()

    # ────────────── loading ──────────────

    def _open_dlg(self):
        p = filedialog.askopenfilename(
            title="Open QoT JSON",
            filetypes=[("JSON", "*.json"), ("All", "*.*")])
        if p:
            self._load(p)

    def _load(self, path):
        with open(path) as f:
            self.data = json.load(f)
        self.title(f"QoT Viewer \u2014 {os.path.basename(path)}")
        self.metadata = self.data.get("metadata", {})

        # build graph
        t = self.data["topology"]
        self.G = nx.Graph()
        for n in t["nodes"]:
            self.G.add_node(n["id"], **n)
        for e in t["edges"]:
            self.G.add_edge(e["src"], e["dst"])
        self.pos = nx.kamada_kawai_layout(self.G) if self.G else {}
        self.labels = {n: shorten_label(n) for n in self.G.nodes()}
        if self.pos:
            ys = [y for _, y in self.pos.values()]
            self._label_offset = (max(ys) - min(ys)) * 0.03
        self.demand_colors = build_demand_colors(self.data["snapshots"])

        # populate combos
        sl = []
        for i, s in enumerate(self.data["snapshots"]):
            nl = len(s["lightpaths"])
            sl.append(f"#{i+1}  t={s['timestamp']:.1f}s  {s['trigger']} (D{s['triggeringDemand']})  {nl} LP")
        self.snap_cb.config(state="readonly", values=sl)
        self.snap_cb.current(len(sl) - 1)
        self.snap_idx = len(sl) - 1
        self._fill_lp()
        self.spectrum_uid = None
        self.selected_uid = None
        self.view = "topology"
        self.vv.set("topology")
        self._reset_limits()

    def _fill_lp(self):
        snap = self.data["snapshots"][self.snap_idx]
        grid_min = self.metadata.get("onsGridMinFreqTHz",
                                     self.metadata.get("fMinTHz", 191.6))
        self._demand_slot_info = {}
        for lp in snap["lightpaths"]:
            did = lp["demandId"]
            bw = demand_bar_width(lp, grid_min)
            flo, fhi = demand_freq_range(lp, grid_min)
            self._demand_slot_info[did] = {
                "numSlots": lp.get("numSlots", 0),
                "slotStart": lp.get("slotStart", -1),
                "slotEnd": lp.get("slotEnd", -1),
                "barWidth": bw,
                "fLo": flo,
                "fHi": fhi,
            }

        ll = []
        for lp in snap["lightpaths"]:
            st = "OK" if lp["feasible"] else "FAIL"
            ll.append(f"{demand_label(lp)}: {shorten_label(lp['src'])} -> "
                      f"{shorten_label(lp['dst'])}  GSNR={lp['gsnrDb']:.1f}dB  [{st}]")
        self.lp_cb.config(state="readonly", values=ll)
        if ll:
            self.lp_cb.current(min(self.lp_idx, len(ll) - 1))
            self.lp_idx = self.lp_cb.current()
        nf = sum(1 for l in snap["lightpaths"] if l["feasible"])
        nl = len(snap["lightpaths"])
        self.info_lbl.config(text=f"{nl} LP, {nf} feasible, {nl-nf} infeasible")

    # ────────────── events ──────────────

    def _on_snap(self):
        self.snap_idx = self.snap_cb.current()
        self._fill_lp()
        # Preserve current view (spectrum_uid, view mode) — do NOT reset
        self._render()

    def _snap_prev(self):
        if not self.data:
            return
        if self.snap_idx > 0:
            self.snap_idx -= 1
            self.snap_cb.current(self.snap_idx)
            self._fill_lp()
            self._render()

    def _snap_next(self):
        if not self.data:
            return
        n = len(self.data["snapshots"])
        if self.snap_idx < n - 1:
            self.snap_idx += 1
            self.snap_cb.current(self.snap_idx)
            self._fill_lp()
            self._render()

    def _on_lp(self):
        self.lp_idx = self.lp_cb.current()
        self.selected_uid = None  # reset element selection for new lightpath
        if self.view == "demand":
            self._render()

    def _on_elem(self):
        """User selected an element from the element combobox."""
        idx = self.elem_cb.current()
        if 0 <= idx < len(self._evo_elems):
            uid = self._evo_elems[idx]["uid"]
            self.selected_uid = uid
            self._update_detail(uid)
            # Update only the bottom spectrum panel (don't re-render everything)
            if hasattr(self, "_ax_spec"):
                self._ax_spec.clear()
                self._draw_spectrum(self._ax_spec, uid)
                try:
                    self.fig.tight_layout(rect=[0, 0.02, 1, 0.95])
                except Exception:
                    pass
                self.mpl_canvas.draw()

    def _show_elem_cb(self, show):
        """Show or hide the element combobox (only visible in demand view)."""
        if show:
            self._elem_lbl.pack(side=tk.LEFT, after=self.lp_cb)
            self.elem_cb.pack(side=tk.LEFT, padx=2, after=self._elem_lbl)
        else:
            self._elem_lbl.pack_forget()
            self.elem_cb.pack_forget()

    def _fill_elem_cb(self):
        """Populate element combobox from current demand's element chain."""
        labels = []
        for e in self._evo_elems:
            etype = e.get("type", "?")
            abbr = TYPE_ABBREV.get(etype, etype[:3])
            labels.append(f"{abbr}: {shorten_uid(e['uid'], 22)}")
        self.elem_cb.config(state="readonly", values=labels)
        # Select current element if it matches, else first
        sel = 0
        if self.selected_uid:
            for i, e in enumerate(self._evo_elems):
                if e["uid"] == self.selected_uid:
                    sel = i
                    break
        if labels:
            self.elem_cb.current(sel)

    def _on_view(self):
        self.view = self.vv.get()
        self.spectrum_uid = None
        self._update_back_btn()
        self._show_elem_cb(self.view == "demand")
        self._render()

    def _back_to_topo(self):
        if self.spectrum_uid:
            self.spectrum_uid = None
            self.view = "topology"
            self.vv.set("topology")
            self._update_back_btn()
            self._show_elem_cb(False)
            self._render()

    def _update_back_btn(self):
        if self.spectrum_uid:
            self.back_btn.pack(side=tk.LEFT, padx=2)
        else:
            self.back_btn.pack_forget()

    def _on_click(self, event):
        if not self.data or event.inaxes is None:
            return

        if self.view == "topology" and not self.spectrum_uid:
            best, bdist = None, float("inf")
            for nid, (nx_, ny_) in self.pos.items():
                d = ((event.xdata - nx_)**2 + (event.ydata - ny_)**2)**0.5
                if d < bdist:
                    bdist, best = d, nid
            xl = event.inaxes.get_xlim()
            yl = event.inaxes.get_ylim()
            diag = ((xl[1]-xl[0])**2 + (yl[1]-yl[0])**2)**0.5
            if bdist > diag * 0.04 or best is None:
                return

            self.selected_uid = best
            self._update_detail(best)

            if event.dblclick:
                snap = self.data["snapshots"][self.snap_idx]
                if any(e.get("uid") == best
                       for e in snap.get("elementStates", [])):
                    self.spectrum_uid = best
                    self._update_back_btn()
                    self._render()

        elif self.view == "topology" and self.spectrum_uid:
            self._spectrum_click(event)

        elif self.view == "demand" and hasattr(self, "_ax_evo"):
            # Single click on evolution graph -> update detail + spectrum + combobox
            if event.inaxes == self._ax_evo and event.xdata is not None:
                idx = int(round(event.xdata))
                if 0 <= idx < len(self._evo_elems):
                    uid = self._evo_elems[idx]["uid"]
                    self.selected_uid = uid
                    self._update_detail(uid)
                    # Sync the element combobox selection
                    self.elem_cb.current(idx)
                    # Update bottom spectrum panel on single click
                    self._ax_spec.clear()
                    self._draw_spectrum(self._ax_spec, uid)
                    try:
                        self.fig.tight_layout(rect=[0, 0.02, 1, 0.95])
                    except Exception:
                        pass
                    self.mpl_canvas.draw()

    def _spectrum_click(self, event):
        """Handle click inside spectrum view to select a channel and update detail."""
        snap = self.data["snapshots"][self.snap_idx]
        uid = self.spectrum_uid
        channels = [e for e in snap.get("elementStates", [])
                    if e.get("uid") == uid and not e.get("isProbe", False)]
        if not channels or event.xdata is None:
            return
        best_ch = min(channels, key=lambda c: abs(c.get("freqTHz", 0) - event.xdata))
        did = best_ch.get("demandId", -1)
        if did >= 0:
            self._update_detail(uid, highlight_demand=did)

    # ────────────── rendering ──────────────

    def _render(self):
        self.fig.clear()
        if not self.data:
            self.mpl_canvas.draw()
            return
        if self.view == "topology":
            if self.spectrum_uid:
                self._render_node_spectrum()
            else:
                self._render_topology()
        else:
            self._render_demand()
        try:
            self.fig.tight_layout(rect=[0, 0.02, 1, 0.95])
        except Exception:
            pass  # Ignore tight_layout margin warnings
        self.mpl_canvas.draw()

    # ── topology view ──

    def _render_topology(self):
        ax = self.fig.add_subplot(111)
        snap = self.data["snapshots"][self.snap_idx]
        lps = snap["lightpaths"]
        es = snap.get("elementStates", [])

        dm = {lp["demandId"]: lp["marginDb"] for lp in lps}
        em = {}
        for e in es:
            did, uid = e.get("demandId", -1), e.get("uid", "")
            if did in dm:
                m = dm[did]
                if uid not in em or m < em[uid]:
                    em[uid] = m

        # Build per-link worst margin: one edge per physical link, colored
        # by the worst GSNR margin among all demands traversing that link.
        link_margin = {}  # (u,v) -> worst margin
        link_count = {}   # (u,v) -> number of demands
        for lp in lps:
            did = lp["demandId"]
            margin = lp.get("marginDb")
            de = sorted([e for e in es if e.get("demandId") == did],
                        key=lambda e: e.get("order", 999))
            uids = [e["uid"] for e in de]
            for j in range(len(uids) - 1):
                pair = (uids[j], uids[j+1])
                if not self.G.has_edge(*pair):
                    pair = (uids[j+1], uids[j])
                    if not self.G.has_edge(*pair):
                        continue
                key = tuple(sorted(pair))
                if margin is not None:
                    if key not in link_margin or margin < link_margin[key]:
                        link_margin[key] = margin
                link_count[key] = link_count.get(key, 0) + 1

        # Draw all edges: grey if unused, margin-colored if carrying traffic
        used_edges = []
        used_colors = []
        used_widths = []
        unused_edges = []
        for u, v in self.G.edges():
            key = tuple(sorted((u, v)))
            if key in link_margin:
                used_edges.append((u, v))
                used_colors.append(margin_color(link_margin[key]))
                used_widths.append(min(1.0 + 0.3 * link_count.get(key, 1), 4.0))
            else:
                unused_edges.append((u, v))

        if unused_edges:
            nx.draw_networkx_edges(self.G, self.pos, edgelist=unused_edges,
                                   ax=ax, edge_color="#dddddd", width=1, alpha=0.5)
        if used_edges:
            nx.draw_networkx_edges(self.G, self.pos, edgelist=used_edges,
                                   ax=ax, edge_color=used_colors,
                                   width=used_widths, alpha=0.85)

        for nid, (x, y) in self.pos.items():
            nt = self.G.nodes[nid].get("type", "")
            mk, sz, _ = ELEM_STYLE.get(nt, ("o", 200, False))
            fc = margin_color(em.get(nid))
            ax.scatter(x, y, s=sz, c=fc, marker=mk, edgecolors="black",
                       linewidths=1.0, zorder=5)

        lpos = {n: (x, y - self._label_offset) for n, (x, y) in self.pos.items()}
        sw = {n: self.labels[n] for n in self.G.nodes()
              if ELEM_STYLE.get(self.G.nodes[n].get("type", ""), ("o", 200, False))[2]}
        nx.draw_networkx_labels(self.G, lpos, labels=sw, ax=ax, font_size=7,
                                font_weight="bold", verticalalignment="top",
                                horizontalalignment="center")

        sat_uids = {ev.get("uid", "") for ev in snap.get("saturationEvents", [])}
        for nid, (x, y) in self.pos.items():
            if self.G.nodes[nid].get("type") != "Edfa":
                continue
            for e in es:
                if e.get("type") == "Edfa" and e.get("uid") == nid:
                    eg = e.get("effectiveGainDb")
                    gt = e.get("gainTargetDb")
                    sat = e.get("saturated", False) or nid in sat_uids
                    if eg is not None:
                        lbl = f"G={eg:.1f}\u26a0" if sat else f"G={eg:.1f}"
                        clr = "#e74c3c" if sat else (
                            "#e67e22" if gt and abs(eg-gt) > 0.5 else "#666")
                        ax.annotate(lbl, xy=(x, y), fontsize=5.5, ha="center",
                                    va="bottom", color=clr, xytext=(0, 8),
                                    textcoords="offset points",
                                    fontweight="bold" if sat else "normal")
                    break

        ts = snap["timestamp"]
        trig = snap["trigger"]
        td = snap["triggeringDemand"]
        n_a = len(lps)
        ax.set_title(f"t={ts:.1f}s | {trig} (D{td}) | {n_a} lightpath{'s' if n_a!=1 else ''}",
                     fontsize=11, fontweight="bold")
        ax.set_axis_off()

        handles = [
            Line2D([0],[0], marker="o", color="w", markerfacecolor="#2ecc71",
                   markersize=10, markeredgecolor="k", label="Margin > 5 dB"),
            Line2D([0],[0], marker="o", color="w", markerfacecolor="#f39c12",
                   markersize=10, markeredgecolor="k", label="Margin 0\u20135 dB"),
            Line2D([0],[0], marker="o", color="w", markerfacecolor="#e74c3c",
                   markersize=10, markeredgecolor="k", label="Infeasible"),
            Line2D([0],[0], marker="o", color="w", markerfacecolor="#ccc",
                   markersize=10, markeredgecolor="k", label="No traffic"),
            Line2D([0],[0], marker="s", color="w", markerfacecolor="w",
                   markersize=8, markeredgecolor="k", label="Transceiver"),
            Line2D([0],[0], marker="D", color="w", markerfacecolor="w",
                   markersize=6, markeredgecolor="k", label="Fiber"),
            Line2D([0],[0], marker="^", color="w", markerfacecolor="w",
                   markersize=7, markeredgecolor="k", label="EDFA"),
        ]
        ax.legend(handles=handles, loc="upper right", fontsize=7, framealpha=0.85)

    # ── node spectrum view (double-click from topology) ──

    def _render_node_spectrum(self):
        uid = self.spectrum_uid
        ntype = self.G.nodes[uid].get("type", "") if uid in self.G.nodes else ""
        short = shorten_label(uid) if ntype in ("Roadm", "Transceiver") else shorten_uid(uid, 40)
        tabbr = TYPE_ABBREV.get(ntype, ntype)

        ax1 = self.fig.add_subplot(211)
        ax2 = self.fig.add_subplot(212)

        self._draw_spectrum(ax1, uid, mode="power")
        self._draw_spectrum(ax2, uid, mode="gsnr")

        self.fig.suptitle(
            f"Spectrum at {short} ({tabbr})",
            fontsize=12, fontweight="bold")

    # ── per-demand view ──

    def _render_demand(self):
        snap = self.data["snapshots"][self.snap_idx]
        if not snap["lightpaths"]:
            return
        lp = snap["lightpaths"][self.lp_idx]
        did = lp["demandId"]

        self._ax_evo = self.fig.add_subplot(211)
        self._ax_spec = self.fig.add_subplot(212)

        es = sorted([e for e in snap.get("elementStates", [])
                     if e.get("demandId") == did and not e.get("isProbe", False)],
                    key=lambda e: e.get("order", 999))
        seen = set()
        elems = []
        for e in es:
            if e["uid"] not in seen:
                seen.add(e["uid"])
                elems.append(e)
        self._evo_elems = elems

        if not elems:
            self._ax_evo.text(0.5, 0.5, "No element data", ha="center", va="center")
            return

        x = np.arange(len(elems))
        lbls = [shorten_uid(e["uid"], 15) for e in elems]
        sig = [e.get("signalDbm", -99) for e in elems]
        ase = [e.get("aseDbm", -99) for e in elems]
        nli = [e.get("nliDbm", -99) for e in elems]
        gsnr = [e.get("gsnrDb", 99) for e in elems]
        osnr = [e.get("osnrDb", 99) for e in elems]

        w = 0.25
        ax = self._ax_evo
        ax.bar(x - w, [max(s, -70) for s in sig], w, color="#4caf50", alpha=0.85, label="Signal")
        ax.bar(x,     [max(a, -70) for a in ase], w, color="#f44336", alpha=0.7, label="ASE")
        ax.bar(x + w, [max(n, -70) for n in nli], w, color="#9c27b0", alpha=0.7, label="NLI")
        ax.set_ylabel("Power (dBm)", fontsize=10)
        ax.set_xticks(x)
        ax.set_xticklabels(lbls, rotation=45, ha="right", fontsize=7)
        ax.grid(True, alpha=0.3, axis="y")

        ax2 = ax.twinx()
        gsnr_plot = [min(g, 60) if g < 90 else None for g in gsnr]
        osnr_plot = [min(o, 60) if o < 90 else None for o in osnr]
        ax2.plot(x, gsnr_plot, "o-", color="#2196f3", markersize=5, linewidth=2, label="GSNR")
        ax2.plot(x, osnr_plot, "s--", color="#ff9800", markersize=4, linewidth=1, label="OSNR")
        ax2.set_ylabel("SNR (dB)", fontsize=10)
        ax2.set_ylim(bottom=0)

        h1, l1 = ax.get_legend_handles_labels()
        h2, l2 = ax2.get_legend_handles_labels()
        ax.legend(h1 + h2, l1 + l2, loc="upper right", fontsize=7)

        ax.set_title(f"Signal Evolution: {demand_label(lp)} ({shorten_label(lp['src'])} -> "
                     f"{shorten_label(lp['dst'])})", fontsize=11, fontweight="bold")

        # Populate element combobox and show it
        self._fill_elem_cb()
        self._show_elem_cb(True)

        # Bottom spectrum: show selected element or first element
        show_uid = None
        if self.selected_uid and any(e["uid"] == self.selected_uid for e in elems):
            show_uid = self.selected_uid
        else:
            show_uid = elems[0]["uid"]
            self.selected_uid = show_uid
        self._draw_spectrum(self._ax_spec, show_uid)

    # ── shared spectrum drawing ──

    def _add_slot_axis(self, ax, fmin_meta, fmin_disp, fmax_disp):
        """Add a secondary x-axis at the top showing slot numbers."""
        grid_min = self.metadata.get("onsGridMinFreqTHz",
                                     self.metadata.get("fMinTHz", 191.6))
        ax2 = ax.secondary_xaxis("top")

        # Generate slot ticks at visible slot edges, label every Nth slot
        slot_lo = max(0, freq_to_slot(fmin_disp, grid_min))
        slot_hi = freq_to_slot(fmax_disp, grid_min) + 1
        # Decide labeling interval to avoid clutter
        n_slots = slot_hi - slot_lo
        if n_slots <= 0:
            return
        step = max(1, n_slots // 30)  # at most ~30 labels visible

        ticks = []
        labels = []
        for s in range(slot_lo, slot_hi + 1, step):
            f = grid_min + s * SLOT_WIDTH_THZ
            ticks.append(f)
            labels.append(str(s))

        ax2.set_xticks(ticks)
        ax2.set_xticklabels(labels, fontsize=5.5, color="#888")
        ax2.set_xlabel("Slot #", fontsize=8, color="#888")

    def _draw_spectrum(self, ax, uid, mode="power"):
        """Draw power spectrum or GSNR chart at a given element."""
        snap = self.data["snapshots"][self.snap_idx]
        es = snap.get("elementStates", [])
        channels = sorted([e for e in es if e.get("uid") == uid],
                          key=lambda c: c.get("freqTHz", 0))
        if not channels:
            ax.text(0.5, 0.5, "No data at this element", ha="center",
                    va="center", transform=ax.transAxes)
            return

        active = [c for c in channels if not c.get("isProbe", False)]
        probes = [c for c in channels if c.get("isProbe", False)]

        fmin_meta = self.metadata.get("fMinTHz", 191.35)
        fmax_meta = self.metadata.get("fMaxTHz", 196.1)
        threshold = self.metadata.get("gsnrThreshold", 15)
        floor = -70.0

        fmin = self._fmin if self._fmin is not None else fmin_meta - 0.05
        fmax = self._fmax if self._fmax is not None else fmax_meta + 0.05

        if mode == "power":
            # ── signal bars — batched by demand color ──
            color_groups = defaultdict(lambda: ([], [], []))  # color -> (freqs, heights, widths)
            for ch in active:
                did = ch.get("demandId", -1)
                freq = ch.get("freqTHz", 0)
                sig = ch.get("signalDbm", -99)
                color = self.demand_colors.get(did, (0.53, 0.53, 0.53))
                info = self._demand_slot_info.get(did, {})
                bw = info.get("barWidth", SLOT_WIDTH_THZ * 3) * 0.90
                g = color_groups[color]
                g[0].append(freq)
                g[1].append(sig - floor)
                g[2].append(bw)
            for color, (xf, hf, wf) in color_groups.items():
                ax.bar(xf, hf, bottom=floor, width=wf,
                       color=color, edgecolor="black", lw=0.5, alpha=0.35, zorder=3)

            # ── noise interpolation AFTER bars (above) ──
            all_pts = []
            for p in probes:
                all_pts.append((p["freqTHz"], p.get("aseDbm", -99),
                                p.get("nliDbm", -99), True))
            for c in active:
                all_pts.append((c.get("freqTHz", 0), c.get("aseDbm", -99),
                                c.get("nliDbm", -99), False))
            all_pts.sort(key=lambda x: x[0])

            if all_pts:
                freqs = np.array([p[0] for p in all_pts])
                a_ase = np.clip([p[1] for p in all_pts], floor, None)
                a_nli = np.clip([p[2] for p in all_pts], floor, None)

                ax.fill_between(freqs, floor, a_ase, color="#3498db", alpha=0.06, zorder=4)
                ax.plot(freqs, a_ase, color="#3498db", lw=1.0, ls="--", alpha=0.6, zorder=5)
                ax.plot(freqs, a_nli, color="#e74c3c", lw=1.0, ls="--", alpha=0.6, zorder=5)

                pi = [i for i, p in enumerate(all_pts) if p[3]]
                if pi:
                    pf = freqs[pi]
                    ax.scatter(pf, a_ase[pi], s=12, color="#3498db",
                               edgecolors="white", lw=0.3, zorder=6, label="ASE (probe)")
                    ax.scatter(pf, a_nli[pi], s=12, color="#e74c3c",
                               lw=0.5, zorder=6, marker="x", label="NLI (probe)")

                ai = [i for i, p in enumerate(all_pts) if not p[3]]
                if ai:
                    af = freqs[ai]
                    ax.scatter(af, a_ase[ai], s=10, color="#3498db",
                               edgecolors="#3498db", lw=0.3, zorder=6, marker="D",
                               alpha=0.45, label="ASE (active)")
                    ax.scatter(af, a_nli[ai], s=10, color="#e74c3c",
                               edgecolors="#e74c3c", lw=0.3, zorder=6, marker="D",
                               alpha=0.45)

            # ── slot edge boundaries (batched vlines) ──
            slot_xs = np.arange(fmin_meta, fmax_meta + SLOT_WIDTH_THZ / 2, SLOT_WIDTH_THZ)
            if len(slot_xs):
                ax.vlines(slot_xs, ymin=-999, ymax=999,
                          colors="#cccccc", lw=0.3, ls="--", alpha=0.4, zorder=1)

            dbmin = self._dbmin if self._dbmin is not None else floor
            dbmax = self._dbmax if self._dbmax is not None else 5
            ax.set_xlim(fmin, fmax)
            ax.set_ylim(dbmin, dbmax)
            ax.set_xlabel("Frequency (THz)", fontsize=10)
            ax.set_ylabel("Power (dBm)", fontsize=10)
            n_a, n_p = len(active), len(probes)
            ax.set_title(f"Power Spectrum ({n_a} active, {n_p} probes)", fontsize=11)
            ax.legend(loc="upper right", fontsize=7, markerscale=1.5)
            ax.grid(True, alpha=0.3)

            self._add_slot_axis(ax, fmin_meta, fmin, fmax)

        elif mode == "gsnr":
            if active:
                # ── GSNR/OSNR bars — batched by demand color ──
                gs_groups = defaultdict(lambda: ([], [], []))  # color -> (x, h, w)
                os_groups = defaultdict(lambda: ([], [], []))
                for c in active:
                    did = c.get("demandId", -1)
                    freq = c.get("freqTHz", 0)
                    gs = min(c.get("gsnrDb", 99), 60)
                    os_ = min(c.get("osnrDb", 99), 60)
                    color = self.demand_colors.get(did, (0.53, 0.53, 0.53))
                    info = self._demand_slot_info.get(did, {})
                    bw = info.get("barWidth", SLOT_WIDTH_THZ * 3)
                    half = bw * 0.43
                    gg = gs_groups[color]
                    gg[0].append(freq - half / 2)
                    gg[1].append(gs)
                    gg[2].append(half)
                    og = os_groups[color]
                    og[0].append(freq + half / 2)
                    og[1].append(os_)
                    og[2].append(half)
                for color, (xf, hf, wf) in gs_groups.items():
                    ax.bar(xf, hf, width=wf,
                           color=color, edgecolor="black", lw=0.5, alpha=0.85, zorder=5)
                for color, (xf, hf, wf) in os_groups.items():
                    ax.bar(xf, hf, width=wf,
                           color=color, edgecolor="black", lw=0.5, alpha=0.4, zorder=4)

                # GSNR labels (batched text is not possible, but these are lightweight)
                for c in active:
                    freq = c.get("freqTHz", 0)
                    gs = min(c.get("gsnrDb", 99), 60)
                    ax.text(freq, gs + 0.3, f"{gs:.1f}",
                            ha="center", va="bottom", fontsize=6, color="#333",
                            zorder=7)

                all_gs = [min(c.get("gsnrDb", 99), 60) for c in active]
                snr_lo = self._snrmin if self._snrmin is not None else 0
                snr_hi = self._snrmax if self._snrmax is not None else max(max(all_gs) + 5, threshold + 10)
                ax.set_ylim(snr_lo, snr_hi)

            else:
                snr_lo = self._snrmin if self._snrmin is not None else 0
                snr_hi = self._snrmax if self._snrmax is not None else threshold + 10
                ax.set_ylim(snr_lo, snr_hi)

            ax.bar([], [], width=0, color="gray", alpha=0.85, label="GSNR")
            ax.bar([], [], width=0, color="gray", alpha=0.4, label="OSNR")

            # Per-modulation threshold lines: one dashed line per unique
            # (threshold, modulation) pair from the snapshot's lightpaths.
            # Falls back to the global metadata threshold for old JSON files.
            snap_lps = snap.get("lightpaths", [])
            thresh_map = {}  # threshold_value -> modulation_name
            for _lp in snap_lps:
                t_val = _lp.get("gsnrThreshold", threshold)
                m_val = _lp.get("modulation", "")
                if t_val not in thresh_map:
                    thresh_map[t_val] = m_val
            if not thresh_map:
                thresh_map[threshold] = ""
            _thr_colors = ["#e74c3c", "#e67e22", "#8e44ad", "#2c3e50"]
            for _ti, (_tv, _mn) in enumerate(sorted(thresh_map.items())):
                _tc = _thr_colors[_ti % len(_thr_colors)]
                _tl = f"{_mn} ({_tv:.0f} dB)" if _mn else f"Threshold ({_tv:.0f} dB)"
                ax.axhline(y=_tv, color=_tc, lw=1.5, ls="--", label=_tl, zorder=3)

            # ── slot edge boundaries (batched vlines) ──
            slot_xs = np.arange(fmin_meta, fmax_meta + SLOT_WIDTH_THZ / 2, SLOT_WIDTH_THZ)
            if len(slot_xs):
                ax.vlines(slot_xs, ymin=-999, ymax=999,
                          colors="#cccccc", lw=0.3, ls="--", alpha=0.4, zorder=1)

            ax.set_xlim(fmin, fmax)
            ax.set_xlabel("Frequency (THz)", fontsize=10)
            ax.set_ylabel("dB", fontsize=10)
            ax.set_title("GSNR / OSNR per Channel", fontsize=11)
            ax.legend(loc="upper right", fontsize=7)
            ax.grid(True, alpha=0.3, axis="y")

            self._add_slot_axis(ax, fmin_meta, fmin, fmax)

    # ────────────── detail panel ──────────────

    def _update_detail(self, uid, highlight_demand=None):
        snap = self.data["snapshots"][self.snap_idx]
        nd = None
        for n in self.data["topology"]["nodes"]:
            if n["id"] == uid:
                nd = n
                break
        nt = nd.get("type", "?") if nd else "?"

        self.dtxt.config(state=tk.NORMAL)
        self.dtxt.delete("1.0", tk.END)
        t = self.dtxt

        for did, rgb in self.demand_colors.items():
            tag = f"d{did}"
            t.tag_configure(tag, foreground=rgb_to_hex(rgb))

        t.insert(tk.END, f"{'='*38}\n {nt}: {shorten_uid(uid, 34)}\n{'='*38}\n\n")

        if nd:
            t.insert(tk.END, "\u2500\u2500 Network Parameters \u2500\u2500\n")
            keys = {
                "Fiber": ["length_km", "attenuation_db_km", "dispersion_ps_nm_km",
                          "gamma_per_w_km", "pmd_coef_ps_sqrt_km"],
                "Edfa": ["type_variety", "gain_target_db", "effective_gain_db",
                         "noise_figure_db", "out_voa_db", "delta_p_db"],
                "Roadm": ["target_pch_out_dbm"],
                "Transceiver": ["tx_power_dbm"],
            }.get(nt, [])
            for k in keys:
                if k in nd and nd[k] is not None:
                    v = nd[k]
                    t.insert(tk.END, f"  {k}: {v:.2f}\n" if isinstance(v, float) else f"  {k}: {v}\n")

        states = [e for e in snap.get("elementStates", [])
                  if e.get("uid") == uid and not e.get("isProbe", False)]
        if states:
            e = states[0]
            t.insert(tk.END, "\n\u2500\u2500 Operating State \u2500\u2500\n")
            t.insert(tk.END, f"  Signal:  {e.get('signalDbm',0):.2f} dBm\n")
            for k, lbl in [("aseDbm", "ASE"), ("nliDbm", "NLI")]:
                v = e.get(k, -99)
                t.insert(tk.END, f"  {lbl+':':8s} {v:.2f} dBm\n" if v > -95 else f"  {lbl+':':8s} N/A\n")
            for k, lbl in [("gsnrDb", "GSNR"), ("osnrDb", "OSNR")]:
                v = e.get(k, 99)
                t.insert(tk.END, f"  {lbl+':':8s} {v:.2f} dB\n" if v < 90 else f"  {lbl+':':8s} N/A\n")
            t.insert(tk.END, f"  CD:      {e.get('cdPsNm',0):.1f} ps/nm\n")
            t.insert(tk.END, f"  PMD:     {e.get('pmdPs',0):.4f} ps\n")
            t.insert(tk.END, f"  Freq:    {e.get('freqTHz',0):.4f} THz\n")

            if nt == "Edfa":
                t.insert(tk.END, "\n\u2500\u2500 EDFA State \u2500\u2500\n")
                for k, lbl in [("gainTargetDb", "Gain target"),
                                ("effectiveGainDb", "Eff. gain"),
                                ("outVoaDb", "Output VOA"),
                                ("deltaPDb", "Delta P")]:
                    v = e.get(k)
                    if v is not None:
                        t.insert(tk.END, f"  {lbl+':':14s} {v:.2f} dB\n")
                if e.get("saturated", False):
                    t.insert(tk.END, "  *** SATURATED ***\n")

        if len(states) > 1:
            t.insert(tk.END, f"\n\u2500\u2500 Channels ({len(states)}) \u2500\u2500\n")
            t.insert(tk.END, f"{'Demand':>10} {'Freq':>8} {'Sig':>6} {'GSNR':>5}\n")
            t.insert(tk.END, "\u2500" * 33 + "\n")
            for ch in states:
                t.insert(tk.END,
                    f"{elem_demand_label(ch):>10} {ch.get('freqTHz',0):>8.3f} "
                    f"{fmt(ch.get('signalDbm',-99)):>6} {fmt(ch.get('gsnrDb',99)):>5}\n")

        dids = {e.get("demandId", -1) for e in states if e.get("demandId", -1) >= 0}
        if dids:
            through = sorted([l for l in snap["lightpaths"] if l["demandId"] in dids],
                             key=lambda l: l["demandId"])
            t.insert(tk.END, f"\n\u2500\u2500 Demands Through ({len(through)}) \u2500\u2500\n")
            t.insert(tk.END, f"{'':>1}{'Demand':>10} {'GSNR':>5} {'Mod':>6} {'Slots':>7} {'GHz':>5} {'St':>4}\n")
            t.insert(tk.END, "\u2500" * 42 + "\n")
            for lp in through:
                did = lp["demandId"]
                st = "OK" if lp["feasible"] else "FAIL"
                tag = f"d{did}"
                info = self._demand_slot_info.get(did, {})
                ns = info.get("numSlots", 0)
                slots_str = f"{info.get('slotStart',0)}-{info.get('slotEnd',0)}" if ns > 0 else "-"
                bw_str = f"{ns * 12.5:.0f}" if ns > 0 else "-"
                gs = lp.get("gsnrDb", 99)
                gs_str = fmt(gs)
                mod_str = lp.get("modulation", "")[:6] or "-"
                lbl = demand_label(lp)
                t.insert(tk.END, "\u25A0", tag)
                t.insert(tk.END, f"{lbl:>10} {gs_str:>5} {mod_str:>6} {slots_str:>7} {bw_str:>5} {st:>4}\n")
                # Second line: route + frequency range
                route = f"{shorten_label(lp['src'])}\u2192{shorten_label(lp['dst'])}"
                flo = info.get("fLo", 0)
                fhi = info.get("fHi", 0)
                if flo > 0 and fhi > 0:
                    t.insert(tk.END, f"    {route}  {flo:.3f}-{fhi:.3f}\n")
                else:
                    t.insert(tk.END, f"    {route}\n")

        self.dtxt.config(state=tk.DISABLED)

    # ────────────── export ──────────────

    def _pdf(self):
        p = filedialog.asksaveasfilename(defaultextension=".pdf",
            filetypes=[("PDF", "*.pdf")])
        if p:
            self.fig.savefig(p, format="pdf", bbox_inches="tight")

    def _png(self):
        p = filedialog.asksaveasfilename(defaultextension=".png",
            filetypes=[("PNG", "*.png")])
        if p:
            self.fig.savefig(p, format="png", bbox_inches="tight", dpi=300)

    def _svg(self):
        p = filedialog.asksaveasfilename(defaultextension=".svg",
            filetypes=[("SVG", "*.svg")])
        if p:
            self.fig.savefig(p, format="svg", bbox_inches="tight")


# ═══════════════ Entry Point ═══════════════

if __name__ == "__main__":
    path = sys.argv[1] if len(sys.argv) > 1 else None
    app = QoTViewer(initial_path=path)
    app.mainloop()
