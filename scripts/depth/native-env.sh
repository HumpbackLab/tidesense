# Sourced by the board launchers. Honor explicit network profiles, including
# fixed unicast peers on kernels without multicast.
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
if [ -z "${CYCLONEDDS_URI:-}" ] && [ -r /proc/net/igmp ]; then
    network=usb0
    if [ -s /run/tidesense-wifi/interface ]; then
        read -r network < /run/tidesense-wifi/interface
    fi
    case "$network" in *[!a-zA-Z0-9_.-]*|'') echo 'Invalid ROS interface' >&2; exit 1 ;; esac
    export CYCLONEDDS_URI="<CycloneDDS><Domain><General><Interfaces><NetworkInterface name=\"$network\"/></Interfaces><AllowMulticast>spdp</AllowMulticast><DontRoute>true</DontRoute><MaxMessageSize>1400B</MaxMessageSize><FragmentSize>1200B</FragmentSize></General><Discovery><ParticipantIndex>auto</ParticipantIndex></Discovery></Domain></CycloneDDS>"
fi
