#!/usr/bin/env bash
set -eo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
sdk=$(cd -- "$here/../../.." && pwd)
work="$sdk/install/native-dds"
source "$sdk/scripts/ros2-setup.sh"
tidesense_source_ros2
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
export AMENT_PREFIX_PATH="$work/ws/install:$AMENT_PREFIX_PATH"
export CMAKE_PREFIX_PATH="$work/ws/install:${CMAKE_PREFIX_PATH:-}"
cmake -S "$here" -B "$work/bench-build" \
 -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DRMW_IMPLEMENTATION=rmw_cyclonedds_cpp -DRCL_LOGGING_IMPLEMENTATION=rcl_logging_noop
cmake --build "$work/bench-build" -j4
cross="$sdk/host-tools/gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
mkdir -p "$work/package/lib"
cp "$work/bench-build/native_bench" "$work/package/"
python3 "$here/package-runtime.py" "$work/package/lib" --binary "$work/package/native_bench"
"${cross}strip" --strip-unneeded "$work/package/native_bench" "$work/package/lib/"*.so*
"${cross}readelf" -dW "$work/package/native_bench" > "$work/native-needed.txt"
echo "$work/package"
