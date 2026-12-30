#!/usr/bin/env python3
"""UC1 figures and table: an interfering lightpath breaks a running service (omnetpp.ini).

  uc_interference.pdf, side by side:
  time    (Interferer, InterfererRetune): the victim receiver's OSNR margin, and the victim client's
          UDP video, UDP data and TCP throughput, across the data client's burst above its ODU0, and
          the interferer's set-up (t1) and release (t2), with no reaction and with the controller
          retuning the victim.
  outage  (InterfererReactionSweep): application outage of each victim flow against the optical
          outage, from the receiver's report to the retuned lightpath.
  table   (Interferer, InterfererAdmission, InterfererRetune): the same event under each admission
          and reaction.

    plot_interferer.py [--results results/dyn] [--outdir .]

The victim is demand 5; its line carries three clients, each in its own ODU: hostA[4] -> hostB[4]
UDP video (ODU2e), hostA[6] -> hostB[6] UDP data (ODU0), hostA[7] -> hostB[7] TCP bulk transfer
(ODU2e). Every value comes from the runs, except the G.709 rate the ODU0 is checked against.
"""
import argparse
import glob
import os
import re

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

VIDEO, DATA, TCP = "hostB[4].app[0]", "hostB[6].app[0]", "hostB[7].app[0]"
RX = "transponder[1].transceiver[4].rx"
TCP_CONN = "hostA[7].tcp.conn"
CONTROLLER = "controller"
INTERFERER_SINK = "hostB[5].app[0]"
T1, T2 = 10.0, 20.0
DATA_SENDER = "hostA[6].app[0]"
BURST = (6.0, 8.0)   # omnetpp.ini
# OPU0 payload rate; a 1250 B datagram takes 1250 + 28 (UDP/IP) + 18 (Ethernet) + 8 (GFP-F) bytes of it
ODU0_GOODPUT = 238 / 239 * 1244.16 * 1250 / 1304   # Mb/s
GAP = 0.05   # a flow is out when nothing arrives for longer than this

NONE_COLOR = "#eb6834"
RETUNE_COLOR = "#2a78d6"
INK = "#1f1f1e"
MUTED = "#6b6b66"
GRID = "#e4e3df"
OFFERED = "#cfcdc6"


def read_sca(path):
    scalars, itervars = {}, {}
    with open(path) as f:
        for line in f:
            if line.startswith("scalar "):
                m = re.match(r'scalar (\S+) ("[^"]*"|\S+) (\S+)', line)
                if m:
                    scalars[(m.group(1), m.group(2).strip('"'))] = float(m.group(3))
            elif line.startswith("itervar "):
                _, name, value = line.rstrip("\n").split(" ", 2)
                itervars[name] = value.strip('"')
    return scalars, itervars


def find(table, module_suffix, name):
    for (module, key), value in table.items():
        if module.endswith(module_suffix) and key == name:
            return value
    return None


def read_vectors(path, wanted):
    """{(module part, name): (times, values)} for the wanted vectors of a .vec file. A module part
    matches the end of the module path, or a prefix of its last components when it ends in '.'."""
    ids, data = {}, {}
    with open(path) as f:
        for line in f:
            if line.startswith("vector "):
                parts = line.split()
                for part, name in wanted:
                    if parts[3] == name and (parts[2].endswith(part) or part in parts[2]):
                        ids[parts[1]] = (part, name)
                        data.setdefault((part, name), ([], []))
            elif line[:1].isdigit():
                parts = line.split()
                key = ids.get(parts[0])
                if key:
                    data[key][0].append(float(parts[2]))
                    data[key][1].append(float(parts[3]))
    return data


def outage(times, start=T1):
    """(begin, end) of the longest silence of a flow that covers start: last arrival before it,
    first arrival after it."""
    before = [t for t in times if t <= start + GAP]
    after = [t for t in times if t > start + GAP]
    if not before or not after:
        return None
    b, a = before[-1], after[0]
    return (b, a) if a - b > GAP else None


def binned_rate(times, sizes, t_end, width):
    n = int(round(t_end / width))
    sums = [0.0] * n
    for t, s in zip(times, sizes):
        i = int(t / width)
        if 0 <= i < n:
            sums[i] += s
    centres = [(i + 0.5) * width for i in range(n)]
    return centres, [8 * s / width / 1e6 for s in sums]


def binned_min(times, values, t_end, width):
    n = int(round(t_end / width))
    mins = [None] * n
    for t, v in zip(times, values):
        i = int(t / width)
        if 0 <= i < n:
            mins[i] = v if mins[i] is None else min(mins[i], v)
    centres = [(i + 0.5) * width for i in range(n)]
    return centres, [float("nan") if m is None else m for m in mins]


def style(ax):
    ax.grid(axis="y", color=GRID, linewidth=0.5)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(MUTED)
        ax.spines[side].set_linewidth(0.6)
    ax.tick_params(colors=MUTED, labelcolor=INK, width=0.6, length=2.5)


def rc():
    plt.rcParams.update({"font.size": 7, "font.family": "sans-serif", "axes.labelsize": 7,
                         "xtick.labelsize": 6.5, "ytick.labelsize": 6.5, "legend.fontsize": 6.5})


def run_files(results, config):
    scas = sorted(glob.glob(os.path.join(results, f"{config}-*.sca")))
    if not scas:
        raise SystemExit(f"{results}: no {config} runs")
    return [(s, s[:-4] + ".vec") for s in scas]


def victim_run(vec):
    v = read_vectors(vec, [(VIDEO, "packetReceived:vector(packetBytes)"),
                           (VIDEO, "endToEndDelay:vector"),
                           (DATA, "packetReceived:vector(packetBytes)"),
                           (DATA_SENDER, "packetSent:vector(packetBytes)"),
                           (TCP, "packetReceived:vector(packetBytes)"),
                           (RX, "osnrMargin:vector"),
                           (TCP_CONN, "numRtos:vector"),
                           (CONTROLLER, "retuneStarted:vector"),
                           (CONTROLLER, "retuneCompleted:vector")])
    return {"video": v.get((VIDEO, "packetReceived:vector(packetBytes)"), ([], [])),
            "videoDelay": v.get((VIDEO, "endToEndDelay:vector"), ([], [])),
            "data": v.get((DATA, "packetReceived:vector(packetBytes)"), ([], [])),
            "dataSent": v.get((DATA_SENDER, "packetSent:vector(packetBytes)"), ([], [])),
            "tcp": v.get((TCP, "packetReceived:vector(packetBytes)"), ([], [])),
            "margin": v.get((RX, "osnrMargin:vector"), ([], [])),
            "rtos": v.get((TCP_CONN, "numRtos:vector"), ([], []))[0],
            "retuneStarted": v.get((CONTROLLER, "retuneStarted:vector"), ([], []))[0],
            "retuneCompleted": v.get((CONTROLLER, "retuneCompleted:vector"), ([], []))[0]}


def rate_in(times, sizes, window):
    return sum(8 * s for t, s in zip(times, sizes) if window[0] <= t < window[1]) / (window[1] - window[0]) / 1e6


def report_burst(label, run):
    """The burst above the ODU0: what each client gets during it and in the 1 s before it."""
    settled = (BURST[0] + 0.1, BURST[1])   # past the queue fill
    before = (BURST[0] - 1, BURST[0])
    print(f"{label}, burst: data offered {rate_in(*run['dataSent'], settled):.1f} delivered "
          f"{rate_in(*run['data'], settled):.1f} Mb/s (G.709: {ODU0_GOODPUT:.1f})")
    for k in ("video", "tcp"):
        print(f"  {k}: {rate_in(*run[k], before):.2f} -> {rate_in(*run[k], settled):.2f} Mb/s")
    for name, window in (("before", before), ("burst", settled)):
        delays = [d * 1e6 for t, d in zip(*run["videoDelay"]) if window[0] <= t < window[1]]
        if delays:
            print(f"  video delay {name}: {min(delays):.2f}-{max(delays):.2f} us")


def legend_above(fig, ax):
    """Figure legend in one row, centred over the axes and clear of everything drawn above them."""
    handles, labels = ax.get_legend_handles_labels()
    renderer = fig.canvas.get_renderer()
    top = fig.transFigure.inverted().transform((0, ax.get_tightbbox(renderer).y1))[1]
    centre = ax.get_position().x0 + ax.get_position().width / 2
    fig.legend(handles, labels, loc="lower center", bbox_to_anchor=(centre, top + 0.005), ncol=len(labels),
               frameon=False, handlelength=1.5, columnspacing=1.5)


def plot_time(results, axes, minimum_margin):
    runs = {"no reaction": victim_run(run_files(results, "Interferer")[0][1]),
            "retune": victim_run(run_files(results, "InterfererRetune")[0][1])}
    colors = {"no reaction": NONE_COLOR, "retune": RETUNE_COLOR}
    t_lo, t_hi, t_end = 2.5, 27.0, 30.0

    ax_m, ax_u, ax_d, ax_t = axes
    retune = runs["retune"]
    for ax in axes:
        if retune["retuneStarted"] and retune["retuneCompleted"]:
            ax.axvspan(retune["retuneStarted"][0], retune["retuneCompleted"][0], color=RETUNE_COLOR, alpha=0.12,
                       linewidth=0)
        for t in (T1, T2):
            ax.axvline(t, color=MUTED, linewidth=0.6)
        style(ax)

    c, r = binned_rate(*runs["no reaction"]["dataSent"], t_end, 0.1)
    ax_d.fill_between(c, [x / 1e3 for x in r], step="mid", color=OFFERED, linewidth=0)
    for label, run in runs.items():
        c, m = binned_min(*run["margin"], t_end, 0.05)
        ax_m.plot(c, m, color=colors[label], linewidth=1.2, label=label)
        c, r = binned_rate(*run["video"], t_end, 0.1)
        ax_u.step(c, r, where="mid", color=colors[label], linewidth=1.0)
        c, r = binned_rate(*run["data"], t_end, 0.1)
        ax_d.step(c, [x / 1e3 for x in r], where="mid", color=colors[label], linewidth=1.0)
        c, r = binned_rate(*run["tcp"], t_end, 0.1)
        ax_t.step(c, r, where="mid", color=colors[label], linewidth=1.0)
        rtos = [t for t in run["rtos"] if t_lo <= t <= t_hi]
        ax_t.plot(rtos, [-17] * len(rtos), linestyle="none", marker="^", markersize=3.5, color=colors[label],
                  clip_on=False)

    ax_m.axhline(0, color=INK, linewidth=0.6, linestyle="--")
    ax_m.axhline(minimum_margin, color=MUTED, linewidth=0.6, linestyle=":")
    # each label in its line's colour, on the outer side of the pair of lines
    ax_m.text(t_hi - 0.2, -0.3, "required OSNR", color=INK, fontsize=6, va="top", ha="right")
    ax_m.text(t_hi - 0.2, minimum_margin + 0.15, "pre-FEC BER TCA", color=MUTED, fontsize=6,
              va="bottom", ha="right")
    ax_m.set_ylim(-2.8, 8.4)
    ax_m.set_ylabel("OSNR\nmargin [dB]")
    ax_m.set_yticks([0, 2, 4, 6])

    ax_u.set_ylabel("Video\n[Mb/s]")
    ax_u.set_ylim(-1, 10)
    ax_u.set_yticks([0, 8])
    ax_d.set_ylabel("Data\n[Gb/s]")
    ax_d.set_ylim(-0.25, 2.3)
    ax_d.set_yticks([0, 1, 2])
    ax_d.text(BURST[0] - 0.15, 1.75, "offered", color=MUTED, fontsize=6, va="center", ha="right")
    ax_d.axhline(ODU0_GOODPUT / 1e3, color=INK, linewidth=0.6, linestyle="--")
    ax_d.text(t_hi - 0.2, ODU0_GOODPUT / 1e3 + 0.08, "ODU0 capacity", color=INK, fontsize=6, va="bottom",
              ha="right")
    ax_t.set_ylabel("TCP\n[Mb/s]")
    ax_t.set_ylim(-30, None)
    ax_t.set_yticks([0, 100])
    ax_t.set_xlabel("time [s]")
    ax_t.set_xlim(t_lo, t_hi)
    ax_t.set_xticks([5, 10, 15, 20, 25])

    ax_m.text(T1, 1.02, "$t_1$: interferer on", color=INK, fontsize=6, ha="center", va="bottom",
              transform=ax_m.get_xaxis_transform())
    ax_m.text(T2, 1.02, "$t_2$: off", color=INK, fontsize=6, ha="center", va="bottom",
              transform=ax_m.get_xaxis_transform())
    for label, run in runs.items():
        gaps = {k: outage(run[k][0]) for k in ("video", "data", "tcp")}
        print(f"{label}: " + ", ".join(f"{k} {g[1] - g[0]:.2f} s ({g[0]:.3f}-{g[1]:.3f})" if g else f"{k} none"
                                       for k, g in gaps.items()) + f", RTOs {run['rtos']}")
        report_burst(label, run)


def plot_outage(results, ax):
    points = []
    for sca, vec in run_files(results, "InterfererReactionSweep"):
        run = victim_run(vec)
        if not run["retuneCompleted"]:
            continue
        optical = run["retuneCompleted"][0] - T1
        app = {}
        for k in ("video", "tcp"):
            g = outage(run[k][0])
            app[k] = g[1] - g[0] if g else 0.0
        points.append((optical, app))
    points.sort(key=lambda p: p[0])
    none = victim_run(run_files(results, "Interferer")[0][1])
    none_tcp = outage(none["tcp"][0])

    style(ax)
    x = [p[0] for p in points]
    top = max(max(p[1]["tcp"] for p in points), none_tcp[1] - none_tcp[0] if none_tcp else 0) + 1
    ax.plot([0, top], [0, top], color=GRID, linewidth=0.8, zorder=0)
    ax.plot(x, [p[1]["video"] for p in points], color=MUTED, linewidth=1.0, marker="o", markersize=2.5,
            label="UDP video")
    ax.plot(x, [p[1]["tcp"] for p in points], color=RETUNE_COLOR, linewidth=1.2, marker="o", markersize=2.5,
            drawstyle="default", label="TCP transfer")
    if none_tcp:
        ax.plot([T2 - T1], [none_tcp[1] - none_tcp[0]], marker="s", markersize=4, color=NONE_COLOR,
                linestyle="none", label="no reaction (until $t_2$)")
        ax.plot([T2 - T1], [T2 - T1], marker="s", markersize=4, markerfacecolor="none", color=NONE_COLOR,
                linestyle="none")
    for k, t in enumerate((1, 3, 7, 15)):
        if t < T2 - T1 + 0.5:
            ax.axvline(t, color=GRID, linewidth=0.6, linestyle=":", zorder=0)
            ax.text(t, 1.0, f"RTO {k + 1}", color=MUTED, fontsize=5.5, ha="center", va="bottom",
                    transform=ax.get_xaxis_transform())
    ax.set_xlabel("optical outage: report to retuned lightpath [s]")
    ax.set_ylabel("application outage [s]")
    ax.set_xlim(0, T2 - T1 + 0.5)
    ax.set_ylim(0, top)
    ax.legend(loc="upper left", frameon=False)
    for o, app in points:
        print(f"optical {o:.2f} s: video {app['video']:.2f} tcp {app['tcp']:.2f}")


def plot_interference(results, output, minimum_margin):
    """(a) time series of the victim, (b) application against optical outage, side by side."""
    rc()
    fig = plt.figure(figsize=(7.1, 2.4))
    outer = fig.add_gridspec(1, 2, width_ratios=[1.25, 1], wspace=0.22)
    left = outer[0].subgridspec(4, 1, height_ratios=[1.2, 0.6, 0.85, 0.85], hspace=0.18)
    ax_m = fig.add_subplot(left[0])
    ax_u = fig.add_subplot(left[1], sharex=ax_m)
    ax_d = fig.add_subplot(left[2], sharex=ax_m)
    ax_t = fig.add_subplot(left[3], sharex=ax_m)
    for ax in (ax_m, ax_u, ax_d):
        ax.tick_params(labelbottom=False)
    ax_o = fig.add_subplot(outer[1])
    plot_time(results, (ax_m, ax_u, ax_d, ax_t), minimum_margin)
    plot_outage(results, ax_o)
    legend_above(fig, ax_m)
    fig.align_ylabels((ax_m, ax_u, ax_d, ax_t))
    renderer = fig.canvas.get_renderer()
    for ax, tag in ((ax_m, "(a)"), (ax_o, "(b)")):
        x0 = fig.transFigure.inverted().transform((ax.get_tightbbox(renderer).x0, 0))[0]
        fig.text(x0, ax.get_position().y1 + 0.06, tag, fontsize=7.5, fontweight="bold", ha="left", va="bottom")
    fig.savefig(output, bbox_inches="tight", dpi=300)
    print(f"wrote {output}")


def policy_table(results, output):
    rows = [("Interferer", "QoT-blind", "none"),
            ("InterfererAdmission", "QoT-aware", "none"),
            ("InterfererRetune", "QoT-blind", "retune")]
    lines = ["% generated by plot_interferer.py: admission & reaction & interferer admitted & "
             "victim optical, UDP and TCP outage [s]"]
    for config, admission, reaction in rows:
        for sca, vec in run_files(results, config):
            scalars, itervars = read_sca(sca)
            run = victim_run(vec)
            admitted = (find(scalars, CONTROLLER, "rejectedDemands") or 0) == 0
            gaps = [outage(run[k][0]) for k in ("video", "tcp")]
            optical = (run["retuneCompleted"][0] - T1 if run["retuneCompleted"]
                       else (gaps[0][1] - gaps[0][0] if gaps[0] else 0.0))
            cells = [admission, reaction, "yes" if admitted else "no", f"{optical:.1f}"]
            cells += [f"{g[1] - g[0]:.1f}" if g else "0.0" for g in gaps]
            lines.append(" & ".join(cells) + r" \\")
    with open(output, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    print(f"wrote {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--results", default="results/dyn")
    parser.add_argument("--outdir", default=".")
    parser.add_argument("--minimum-margin", type=float, default=2.0,
                        help="minimumOsnrMargins of the victim's mode (omnetpp.ini) [dB]")
    args = parser.parse_args()
    plot_interference(args.results, os.path.join(args.outdir, "uc_interference.pdf"), args.minimum_margin)
    policy_table(args.results, os.path.join(args.outdir, "uc_policies.tex"))


if __name__ == "__main__":
    main()
