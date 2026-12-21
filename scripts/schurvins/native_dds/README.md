[English](#english)

# 原生 DDS 与 ROS 2 订阅

按 [SchurVINS 运行说明](../README.md#实时运行)启动板端 VIO。电脑与板端接入同一 USB 网络，使用相同的 `ROS_DOMAIN_ID`（默认 0），无需 Agent。

在电脑上加载 ROS 2 环境，分别在两个终端订阅。

```sh
ros2 topic echo /tidesense/pose geometry_msgs/msg/PoseStamped --qos-reliability best_effort
ros2 topic echo /tidesense/tracking std_msgs/msg/Bool --qos-reliability best_effort
```

位姿使用 `xyzw` 四元数，`frame_id` 为 `odom`、`odom_frd` 或 `odom_flu`。失去跟踪时只发 `tracking=false`。

新版 `start-vio.sh` 通过 `usb0` 组播发现。若发现失败，检查内核 `CONFIG_IP_MULTICAST` 和网卡。固定单播时编辑包内 `cyclonedds.xml`，设置 `CYCLONEDDS_URI` 并配置电脑端 peer。[验证记录](VALIDATION.md)

## English

Start [SchurVINS on the board](../README.md#live-operation). Connect the host to the same USB network and match `ROS_DOMAIN_ID` (default 0). Native DDS requires no Agent.

Source ROS 2 on the host and run each subscriber in a separate terminal.

```sh
ros2 topic echo /tidesense/pose geometry_msgs/msg/PoseStamped --qos-reliability best_effort
ros2 topic echo /tidesense/tracking std_msgs/msg/Bool --qos-reliability best_effort
```

Poses use `xyzw` quaternions with frame ID `odom`, `odom_frd` or `odom_flu`. When tracking is lost, only `tracking=false` is sent.

Recent `start-vio.sh` versions use multicast discovery over `usb0`. If discovery fails, check `CONFIG_IP_MULTICAST` and the network interface. For fixed unicast peers, edit the packaged `cyclonedds.xml`, set `CYCLONEDDS_URI` and configure the host peer. [Validation](VALIDATION.md)
