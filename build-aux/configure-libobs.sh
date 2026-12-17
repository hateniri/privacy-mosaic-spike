#!/bin/bash
# Configure libobs 33.0.3 locally (dev-01). All outputs under /tank.
set -u
REF=/tank/userdata/obs-privacy-filter-spike/ref
R=$REF/localdeps/root/usr
export TMPDIR=/tank/userdata/codex-tmp
export PKG_CONFIG_PATH=$R/lib/x86_64-linux-gnu/pkgconfig
cd $REF/obs-studio-33.0.3
cmake -S . -B build_libobs -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DOBS_CMAKE_VERSION=3.0.0 -DENABLE_PLUGINS=OFF -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF \
  -DENABLE_PULSEAUDIO=OFF -DENABLE_WAYLAND=OFF -DOBS_VERSION_OVERRIDE=33.0.3 \
  -DECM_DIR=$R/share/ECM/cmake \
  -DCMAKE_PREFIX_PATH=$R -DCMAKE_INCLUDE_PATH=$R/include -DCMAKE_LIBRARY_PATH=$R/lib/x86_64-linux-gnu \
  -DCMAKE_INSTALL_PREFIX=$REF/libobs-33.0.3-prefix
