#!/bin/sh
# Build and run the E2 unit test; the header is taken from the extension patch (single source of truth).
set -eu
EXE=${EXE:-}
HERE=$(cd "$(dirname "$0")" && pwd -P)
PATCH=$HERE/../../patches_ext/0011-ext-e2-startup-calibration.patch
T=${TMPDIR:-/tmp}/e2unit.$$
mkdir -p "$T"
awk '/^new file mode/{f=1;next} f&&/^\+\+\+ /{g=1;next} g&&/^diff --git/{exit} g&&/^@@/{next} g&&/^\+/{print substr($0,2)}' "$PATCH" > "$T/ibv_ext_e2.h"
${CC:-cc} -Wall -Wextra -O1 -I"$T" -o "$T/unit$EXE" "$HERE/e2_decision_unit.c" -lm
"$T/unit$EXE"
rc=$?
rm -rf "$T"
exit $rc
