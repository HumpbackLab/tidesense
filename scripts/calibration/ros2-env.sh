#!/usr/bin/env bash
# Source in each host ROS 2 preview/record terminal; does not start any processes.
if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
  echo 'Use: source scripts/calibration/ros2-env.sh' >&2
  exit 1
fi
_tidesense_sdk=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
source "$_tidesense_sdk/scripts/schurvins/native_dds/host-env.sh" || return 1
unset _tidesense_sdk
