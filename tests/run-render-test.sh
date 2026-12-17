#!/bin/bash
# Build and run the headless render test under Xvfb (dev-01, Linux only).
# Requires: build-aux/local-linux-build.sh done, libobs + libobs-opengl built in ref/.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
REF=$ROOT/ref
OBSB=$REF/obs-studio-33.0.3/build_libobs
RUNDIR=$OBSB/rundir/RelWithDebInfo
OUT=$ROOT/build_x86_64/tests
export TMPDIR=${TMPDIR:-/tank/userdata/codex-tmp}
mkdir -p "$OUT"
cc -std=gnu17 -O1 -g -Wall -Wextra -o "$OUT/render-test" "$ROOT/tests/render-test.c" \
  -I"$REF/libobs-33.0.3-prefix/include/obs" -I"$REF/localdeps/root/usr/include" \
  -L"$REF/libobs-33.0.3-prefix/lib" -lobs -lX11 -Wl,-rpath,"$REF/libobs-33.0.3-prefix/lib"
cd "$RUNDIR"   # libobs looks up share/obs/libobs relative to cwd
export LD_LIBRARY_PATH="$OBSB/libobs-opengl:$RUNDIR/lib:$REF/libobs-33.0.3-prefix/lib"
exec timeout 120 xvfb-run -a -s "-screen 0 640x480x24" \
  "$OUT/render-test" "$ROOT/build_x86_64/privacy-mosaic-spike.so" "$ROOT/build_x86_64/rundir/RelWithDebInfo/privacy-mosaic-spike" "$OUT"
