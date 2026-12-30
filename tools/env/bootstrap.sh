#!/bin/sh
#
# Installs the project's Python packages (demand_generator/, ml/, tools/) and their
# dependencies in the venv. Idempotent: it is also the command to reload that code
# after editing it.
#
#   sh tools/env/bootstrap.sh [--no-doctor]
#
# It must run inside "opp_env shell". The interpreter, the venv, GNPy and its compatibility
# with nix's numpy 2.x belong to tools/env/install.sh (or to the opp_env recipe,
# build_simon), not to this script: they create the venv, install GNPy, patch it and then
# call this script. What nix provides, what the venv provides, and why, is in
# tools/env/constraints.txt.

set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
VENV="$ROOT/.venv"
CONSTRAINTS="$ROOT/tools/env/constraints.txt"

cd "$ROOT"

command -v python3 >/dev/null 2>&1 || {
    echo 'ERROR: there is no python3 in the PATH. Are you inside "opp_env shell"?' >&2
    exit 1
}

# install.sh sets up the venv and GNPy. Without them this script would install into the
# wrong interpreter, so it stops here.
if [ ! -x "$VENV/bin/python3" ] || ! "$VENV/bin/python3" -c 'import gnpy' 2>/dev/null; then
    echo "ERROR: $VENV is missing or GNPy does not import. To set them up, inside \"opp_env shell\":" >&2
    echo '  bash tools/env/install.sh' >&2
    exit 1
fi

echo "Installing dependencies..."
"$VENV/bin/pip" install --quiet --disable-pip-version-check \
    -c "$CONSTRAINTS" pytest pytest-xdist "$ROOT/demand_generator" "$ROOT/ml" "$ROOT/tools"

# The local packages are installed NON-editable: the interpreter the simulator embeds gets
# the venv through PYTHONPATH, and site.py does not process .pth files in those paths, so a
# "pip install -e" would be invisible to the inference workflow. As they are not editable,
# pip would not see changes in the code: they are always reinstalled (without resolving
# dependencies, it takes seconds).
"$VENV/bin/pip" install --quiet --disable-pip-version-check \
    --force-reinstall --no-deps "$ROOT/demand_generator" "$ROOT/ml" "$ROOT/tools"

echo

# The diagnosis is printed but does not decide the exit code: the opp_env recipe calls this
# script as the first half of its build_commands, when there is no compiled library yet, so
# a fatal doctor would abort the installation before make. The recipe runs
# it again as a smoke test, when it does have to pass, and install.sh skips it here
# (--no-doctor) and runs it at the end.
[ "${1:-}" = --no-doctor ] || "$VENV/bin/ons" doctor || true
