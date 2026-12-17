#!/bin/bash
# dev-01 local Linux build (verification only). Uses the template's ubuntu-x86_64 preset
# against a locally built libobs 33.0.3 prefix. Everything stays under /tank.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
REF=$ROOT/ref
export TMPDIR=${TMPDIR:-/tank/userdata/codex-tmp}
cd "$ROOT"
cmake --preset ubuntu-x86_64 \
  -DCMAKE_PREFIX_PATH="$REF/libobs-33.0.3-prefix;$REF/localdeps/root/usr" \
  -DCMAKE_COMPILE_WARNING_AS_ERROR=ON \
  -DCMAKE_INSTALL_PREFIX="$ROOT/build_x86_64/install"
cmake --build build_x86_64 -j2 -- -v
cmake --install build_x86_64
