# Sourced by the three A53 depth builders. Use the same target ROS workspace
# and compiler/loader as the native SchurVINS package.
native="$sdk/scripts/schurvins/native_dds"
prefix="$sdk/install/native-dds/ws/install"
if [[ ! -f "$prefix/lib/librmw_cyclonedds_cpp.so" ]]; then
  "$native/build.sh"
fi
set +u
source "$sdk/scripts/ros2-setup.sh"
tidesense_source_ros2
set -u
export AMENT_PREFIX_PATH="$prefix:${AMENT_PREFIX_PATH:-}"
export CMAKE_PREFIX_PATH="$prefix:${CMAKE_PREFIX_PATH:-}"
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp

package_depth_runtime() {
  local dir=$1 binary=$2
  # These package directories may have been produced by an older SDK.
  rm -rf -- "$dir/licenses/micro-ROS" "$dir/licenses/micro-ros"
  python3 "$native/package-runtime.py" "$dir/lib" --binary "$binary"
  mkdir -p "$dir/licenses/native-dds"
  cp -a "$sdk/install/native-dds/licenses/." "$dir/licenses/native-dds/"
  cp "$sdk/scripts/depth/native-env.sh" "$dir/"
}
