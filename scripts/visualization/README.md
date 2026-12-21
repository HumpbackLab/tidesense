[English](#english)

# 用 RViz2 显示 VIO 轨迹

先启动 [SchurVINS](../schurvins/README.md#实时运行) 或 [OpenVINS](../vio-compare/openvins/README-live.md) 的 ROS 2 输出。在电脑端仓库根目录执行以下命令，查看 `/tidesense/pose` 的轨迹和当前姿态。

```sh
scripts/visualization/run.sh
```

要显示其他里程计话题，将 RViz2 的 Fixed Frame 设为消息的 `header.frame_id`。

```sh
scripts/visualization/run.sh --input-type odometry --input-topic /odom
```

默认保留最近 6000 个点。若 VIO 重置了原点但坐标系名称未变，可在另一终端清空轨迹。

```sh
source scripts/calibration/ros2-env.sh
ros2 service call /tidesense/clear_path std_srvs/srv/Trigger '{}'
```

## English

Enable ROS 2 output in [SchurVINS](../schurvins/README.md#live-operation) or [OpenVINS](../vio-compare/openvins/README-live.md#english). From the repository root on the host, launch RViz2 to view the trajectory and current orientation from `/tidesense/pose`.

```sh
scripts/visualization/run.sh
```

For another odometry topic, set Fixed Frame in RViz2 to match the message’s `header.frame_id`.

```sh
scripts/visualization/run.sh --input-type odometry --input-topic /odom
```

The viewer keeps the last 6,000 points. If VIO resets its origin without changing the frame name, clear the path from another terminal.

```sh
source scripts/calibration/ros2-env.sh
ros2 service call /tidesense/clear_path std_srvs/srv/Trigger '{}'
```
