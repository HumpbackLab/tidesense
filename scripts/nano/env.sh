#!/usr/bin/env bash
# Source from Bash. TIDESENSE_SDK is the product checkout, not the vendor SDK.
if [[ -z ${BASH_VERSION:-} ]]; then
    echo 'Run source scripts/nano/env.sh in Bash' >&2
    return 1
fi
TIDESENSE_SDK=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P) || return 1
export TIDESENSE_SDK
export CV610_SDK_DIR="$TIDESENSE_SDK/Hi3516CV610"
export OPENVINS_ROOT="$TIDESENSE_SDK/openvins"
export TIDE_CAM_DIR="$TIDESENSE_SDK/tide_cam"
export NANO_BUILD="$TIDESENSE_SDK/install/nano"
export NANO_BUILD_MODE=${NANO_BUILD_MODE:-debug}
case "$NANO_BUILD_MODE" in
    debug|release) ;;
    *) echo 'NANO_BUILD_MODE must be debug or release' >&2; return 1 ;;
esac
export TIDE_CAM_BACKEND=CV610
export ARMHF_PREFIX="$OPENVINS_ROOT/deps/armhf"
export DATASET_NANO_DEPS="$NANO_BUILD/src"
export NANO_TOOLCHAIN="$CV610_SDK_DIR/prebuilts/gcc-10.3-arm-musl-x86-linux-26.06.1"
export NANO_BIN="$NANO_TOOLCHAIN/arm-v01c02-linux-musleabi-gcc/bin"
case ":$PATH:" in
    *":$NANO_BIN:"*) ;;
    *) export PATH="$NANO_BIN:$NANO_BUILD/host/usr/bin:$PATH" ;;
esac
