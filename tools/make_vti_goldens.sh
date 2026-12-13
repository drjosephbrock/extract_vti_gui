#!/bin/sh
# Regenerates tests/data/f90_*.vti from the Fortran format spec (ADR 0001).
# Needs gfortran. Usage: tools/make_vti_goldens.sh [path/to/vti_writer.f90]
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
spec=${1:-$root/docs/vti_writer.f90}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# The spec file also holds a demo program; keep only the module.
sed -n '1,/^end module vti_writer/p' "$spec" > "$work/vti_writer_module.f90"
gfortran -O0 -o "$work/driver" "$work/vti_writer_module.f90" "$root/tools/vti_golden_driver.f90" -J "$work"
(cd "$work" && ./driver)
cp "$work"/f90_*.vti "$root/tests/data/"
ls -l "$root"/tests/data/f90_*.vti
