#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build the MOPE-1 host simulator (the whole app on this machine) into build/host/mope_host, and the
# SMK-37's (BOARD_SMK37: its pads, faders, wheels and outer keys too) into build/host/mope_host_smk.
# Same sources as the firmware, -ffp-contract=off like the device (no fused multiply-add).
set -e
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
[ -f build/gen/felucca_font.h ] || "$PY" tools/gen_font.py build/gen/felucca_font.h >/dev/null
for b in fm1 smk; do
    out=build/host/mope_host; def=""
    [ $b = smk ] && { out=build/host/mope_host_smk; def="-DBOARD_SMK37=1"; }
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
        -DOM_HOST $def -Ifirmware/src -Ifirmware/src/dsp -Ibuild/gen -o $out host/mope_host.c \
        firmware/src/dsp/synth.c -lm
    echo "host: $out"
done
