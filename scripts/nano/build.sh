#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$here/env.sh"
cd "$TIDESENSE_SDK"
target=${1:-all}
case "$target" in
    all) bash "$here/setup.sh" ;;
    sdk|image|openvins|ros2|package) ;;
    *) echo "Usage: $0 [all|sdk|image|openvins|ros2|package]" >&2; exit 2 ;;
esac

export JOBS=${JOBS:-4}
export HOME="$NANO_BUILD/home" TMPDIR="$NANO_BUILD/tmp" XDG_CACHE_HOME="$NANO_BUILD/home/.cache"
export PYTHONNOUSERSITE=1
export PATH="$NANO_BIN:$NANO_BUILD/host/usr/bin:/usr/sbin:/usr/bin:/sbin:/bin"
unset CROSS_COMPILE CV610_CROSS CC CXX CFLAGS CXXFLAGS LDFLAGS CMAKE_GENERATOR CMAKE_TOOLCHAIN_FILE
unset AMENT_PREFIX_PATH COLCON_PREFIX_PATH PKG_CONFIG_LIBDIR CPATH CPLUS_INCLUDE_PATH LIBRARY_PATH
unset PYTHONPATH LD_LIBRARY_PATH CMAKE_PREFIX_PATH PKG_CONFIG_PATH TIDESENSE_ROOT
unset DEPS_WORK OPENVINS_ARM_BUILD OPENVINS_ZLIB_INCLUDE OPENVINS_ROS2_ARMV7_PREFIX OPENVINS_ROS2_BUILD_DIR
unset TIDE_CAM_SDK_ROOT TIDE_CAM_BUILD_DIR TIDE_CAM_INSTALL_DIR TIDE_CAM_TOOLCHAIN
mkdir -p "$HOME" "$TMPDIR" "$NANO_BUILD/logs"
board="$CV610_SDK_DIR/boards/tidesense_nano"
vio="$NANO_BUILD/openvins"

if [[ $target == all || $target == sdk ]]; then
    (
        export PATH="$NANO_BUILD/venv/bin:$PATH"
        cd "$CV610_SDK_DIR/build"
        bash build.sh tidesense_nano all "$NANO_BUILD_MODE"
    )
fi
if [[ $target == all || $target == image ]]; then
    bash "$here/recorder-deps.sh"
    bash scripts/dataset/build-nano.sh
    bash "$here/package-image.sh"
fi
if [[ $target == all || $target == openvins ]]; then
    "$OPENVINS_ROOT/tools/build-deps.sh"
    bash "$board/openvins/build.sh" "$vio"
fi
if [[ $target == all || $target == ros2 ]]; then
    bash scripts/schurvins/native_dds/build.sh --prepare-only
    bash "$board/openvins/build-ros2.sh" "$TIDESENSE_SDK" "$vio/ros2"
fi
if [[ $target == all || $target == package ]]; then
    bash "$TIDESENSE_SDK/tide_configurator/boards/tidesense_nano/package-openvins.sh" \
        "$vio/bundle" "$vio/ros2" "$vio/bundle/config" "$NANO_BUILD/openvins-nano.tar.gz"
    PYTHONPATH="$TIDESENSE_SDK/tide_configurator/backend" python3 -B - "$NANO_BUILD/openvins-nano.tar.gz" <<'PYTHON'
from pathlib import Path
import sys
from tide_configurator.boards import load_board
from tide_configurator.vio import validate_package

validate_package(Path(sys.argv[1]), load_board("tidesense_nano"))
PYTHON
    (
        cd "$NANO_BUILD"
        sha256sum openvins-nano.tar.gz > openvins-nano.tar.gz.sha256
        # Keep the standalone OpenVINS packaging path for builds without firmware.
        if [[ $target == package && ! -e tidesense-nano-nor.tar.gz ]]; then
            echo "Built openvins-nano.tar.gz only. Run image then package for the Nano release."
            exit 0
        fi

        # Stage the verified NOR archive so stray files in image/ cannot enter the release.
        sha256sum -c tidesense-nano-nor.tar.gz.sha256
        stage=$(mktemp -d "$TMPDIR/release.XXXXXXXX")
        trap 'rm -rf -- "$stage"' EXIT
        tar -xzf tidesense-nano-nor.tar.gz -C "$stage" image
        (cd "$stage/image" && sha256sum -c SHA256SUMS)
        install -m 0644 "$here/release.txt" "$stage/README.txt"
        tar -czf "$stage/tidesense-nano.tar.gz" openvins-nano.tar.gz openvins-nano.tar.gz.sha256 \
            -C "$stage" image README.txt
        mv "$stage/tidesense-nano.tar.gz" .
        sha256sum tidesense-nano.tar.gz > tidesense-nano.tar.gz.sha256
    )
fi
