#!/usr/bin/env bash
#
# Installs SimON in this clone: Python environment, GNPy, build files and simulator.
#
#   bash tools/env/install.sh           # release build
#   MODE=debug bash tools/env/install.sh
#
# Run it inside "opp_env shell inet-4.7.0 omnetpp-6.4.0". Everything it creates stays in the
# clone, in ignored files. It can be run again: it repairs the environment and rebuilds what
# changed.
#
# Until SimON is an official opp_env project, this script does what its recipe will do, with
# two differences: the Python packages the recipe takes from nix and the INET shell does not
# have (pybind11, networkx, openpyxl, tabulate, xlrd) come from pip, and the environment
# variables are set by ./setenv.

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
VENV="$ROOT/.venv"
cd "$ROOT"

step() { printf '\n==> %s\n' "$*"; }
fail() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

# ---- Checks -------------------------------------------------------------------------------

[ -n "${OMNETPP_ROOT:-}" ] && [ -n "${INET_ROOT:-}" ] ||
    fail 'OMNeT++ or INET not found. Run "opp_env shell inet-4.7.0 omnetpp-6.4.0" first.'
command -v opp_makemake >/dev/null || fail "opp_makemake is not on the PATH. Is OMNeT++ built?"
compgen -G "$INET_ROOT/src/libINET*" >/dev/null ||
    fail "INET is not built in $INET_ROOT. Run build_inet."
# From the shell, before the venv exists or while it is broken
BASE_PYTHON=$(PATH="${PATH//"$VENV/bin:"/}" command -v python3) || fail "python3 is not on the PATH."

# ---- Python environment -------------------------------------------------------------------

step "Python environment (.venv)"
# A venv made with another Python cannot be reused: opp_env updates change the interpreter
if [ ! -x "$VENV/bin/python3" ] || [ "$("$VENV/bin/python3" -V 2>&1)" != "$("$BASE_PYTHON" -V 2>&1)" ]; then
    rm -rf "$VENV"
    "$BASE_PYTHON" -m venv --system-site-packages "$VENV"
fi

# shellcheck source=../../setenv
source "$ROOT/setenv"

python3 -c 'import numpy, scipy, pandas, matplotlib' ||
    fail "numpy, scipy, pandas and matplotlib must come from opp_env, and one does not import."
# The numeric stack is opp_env's: a second copy in the venv would only cause conflicts
for package in numpy scipy pandas matplotlib; do
    PYTHONPATH= "$VENV/bin/pip" uninstall --quiet -y "$package" >/dev/null 2>&1 || true
done

step "GNPy and pybind11"
echo "(pip may report that gnpy requires numpy<2: expected, GNPy is patched for numpy 2)"
pip_install() { "$VENV/bin/pip" install --quiet --disable-pip-version-check "$@"; }
# GNPy 2.14 requires numpy<2, which has no Python 3.13 wheel: it is installed without its
# dependencies, and they are installed separately. pip reports the numpy conflict every time.
pip_install --no-deps "gnpy==2.14" "oopt-gnpy-libyang>=0.0.14" "pbr>=6,<7"
pip_install "pybind11==3.0.4" "networkx>=3.1,<4" "openpyxl>=3.1.5,<4" "tabulate>=0.9,<1" "xlrd>=2.0.1,<3"
# Names numpy 2.x removed: trapz is now trapezoid, and reshape's newshape is shape (GNPy uses
# it in the ggn_approx NLI model)
find "$VENV/lib" -path '*/site-packages/gnpy/core/science_utils.py' \
    -exec sed -i -e 's/\btrapz\b/trapezoid/g' -e 's/\bnewshape=/shape=/g' {} +
python3 -c 'import gnpy.core.science_utils, gnpy.tools.json_io' || fail "GNPy does not import."

step "Project packages (ons, demand_generator, lightpath_clf)"
sh "$ROOT/tools/env/bootstrap.sh" --no-doctor

# ---- Build --------------------------------------------------------------------------------

step "Build files"
if [ ! -f makemakefiles ]; then
    cp makemakefiles.base makemakefiles
elif ! cmp -s makemakefiles.base makemakefiles; then
    echo "makemakefiles differs from makemakefiles.base: keeping yours."
    echo "If you did not edit it, delete it and run this script again."
fi
# .oppbuildspec is the OMNeT++ IDE's copy of the build options
PY_INCLUDE=$(python3 -c 'import sysconfig; print(sysconfig.get_config_var("INCLUDEPY"))')
PY_LDLIB=$(python3 -c 'import sysconfig; print("python" + sysconfig.get_config_var("LDVERSION"))')
PYBIND11_INCLUDE=$(python3 -c 'import pybind11; print(pybind11.get_include())')
sed -e "s|[$]{PYTHON_H_PATH}|$PY_INCLUDE -I$PYBIND11_INCLUDE|g" -e "s|[$]{PYTHON_LDLIB}|$PY_LDLIB|g" \
    .oppbuildspec.base > .oppbuildspec
make makefiles

step "Build (${MODE:-release})"
make -j"${JOBS:-$(getconf _NPROCESSORS_ONLN)}" MODE="${MODE:-release}"

step "Check"
ons doctor || fail "the installation has the problems marked above."

cat <<END

SimON is installed. In every new shell:

  opp_env shell inet-4.7.0 omnetpp-6.4.0
  cd $ROOT && source setenv
END
