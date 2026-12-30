"""
Command-line interface of the generator.

`--ned` is required: the module is installed in site-packages and does not know the
paths of the repository. The output goes to demands/<topology>/<id>/ under
$DEMAND_GENERATOR_HOME or the working directory (see `store`), or under
--demands-dir if given.
"""

import argparse
from pathlib import Path

from demand_generator.store import DEMANDS_XML, generate


def main():
    parser = argparse.ArgumentParser(
        description="Demand generator for optical network simulations"
    )
    parser.add_argument("--ned", type=Path, required=True,
                        help="NED file of the topology to generate demands for")
    parser.add_argument("--demands-dir", type=Path, default=None,
                        help="Root folder of the demands (default: <home>/demands)")
    parser.add_argument("--duration", "-d", type=float, default=100.0,
                        help="Total duration of the simulation, in seconds")
    parser.add_argument("--arrival-rate", "-a", type=float, default=2.0,
                        help="Arrival rate of the demands (Poisson lambda)")
    parser.add_argument("--holding-time", "-t", type=float, default=8.0,
                        help="Mean holding time")
    parser.add_argument("--seed", "-s", type=int, default=42,
                        help="Random seed")

    args = parser.parse_args()

    parent = args.demands_dir / args.ned.stem if args.demands_dir else None
    folder = generate(args.ned, args.duration, args.arrival_rate, args.holding_time,
                      args.seed, parent=parent)

    print(f"Demand set {folder.name} of {folder.parent.name} → {folder}")
    print(f"  {DEMANDS_XML} and parameters.yml")


if __name__ == "__main__":
    main()
