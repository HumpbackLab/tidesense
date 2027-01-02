# Use the host ROS installation directly. No Agent workspace is required.
_tide_dds_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.." && pwd)
source "$_tide_dds_root/scripts/ros2-setup.sh"
tidesense_source_ros2 || return 1
if [[ -f "/opt/ros/$ROS_DISTRO/lib/librmw_cyclonedds_cpp.so" ]]; then
  export RMW_IMPLEMENTATION=${RMW_IMPLEMENTATION:-rmw_cyclonedds_cpp}
fi
unset _tide_dds_root
