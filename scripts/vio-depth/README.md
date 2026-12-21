[English](#english)

# VIO 与 TPU 深度联合输出

A53 和 TPU 共用一对同步图像。请先停止占用相机或 IMU 的其他程序。

主机准备好 SchurVINS、micro-ROS 和 TPU SDK 后，在仓库根目录编译并启动 Agent。

```sh
scripts/vio-depth/build.sh
source scripts/calibration/ros2-env.sh
export FASTRTPS_DEFAULT_PROFILES_FILE="$PWD/scripts/schurvins/micro_ros/calibration-agent.xml"
ros2 run micro_ros_agent micro_ros_agent udp4 -p 8888
```

将 `tidesense-vio-depth-a53.tar` 解包到板端 `/mnt/data`，把示例 IP 换成电脑地址后在板端启动。

```sh
SCHUR_MICRO_ROS_AGENT=192.168.123.100 /mnt/data/tidesense-vio-depth/run.sh
```

在电脑另开终端，按时间戳检查三路消息的配对频率。

```sh
source scripts/calibration/ros2-env.sh
python3 scripts/vio-depth/receive.py --seconds 30 --output /tmp/joint-result
```

- `/tidesense/pose` 是 `odom` 下的机体位姿。初始化或跟踪不足时只发布深度和相机信息。

- `/tidesense/depth/image_raw` 是 320×200 的 `16UC1` 毫米深度图，0 表示无效。

- `/tidesense/depth/camera_info` 提供校正后的内参。融合位姿时需使用机体到 `depth_optical_frame` 的外参。

目标频率为 20 Hz。联合模式降低了特征数和窗口大小，轨迹精度仍待验证。见[板测记录](VALIDATION.md)。

## English

The A53 runs VIO and the TPU computes depth from the same stereo pair. Stop other camera and IMU users first.

With SchurVINS, micro-ROS and the TPU SDK installed on the host, build and start the agent from the repository root.

```sh
scripts/vio-depth/build.sh
source scripts/calibration/ros2-env.sh
export FASTRTPS_DEFAULT_PROFILES_FILE="$PWD/scripts/schurvins/micro_ros/calibration-agent.xml"
ros2 run micro_ros_agent micro_ros_agent udp4 -p 8888
```

Extract `tidesense-vio-depth-a53.tar` under `/mnt/data` on the board. Replace the example IP with the host address and run on the board.

```sh
SCHUR_MICRO_ROS_AGENT=192.168.123.100 /mnt/data/tidesense-vio-depth/run.sh
```

In a second host terminal, check how often all three messages arrive with matching timestamps.

```sh
source scripts/calibration/ros2-env.sh
python3 scripts/vio-depth/receive.py --seconds 30 --output /tmp/joint-result
```

- `/tidesense/pose` gives the body pose in `odom`. Only depth and camera info are published during initialization or poor tracking.

- `/tidesense/depth/image_raw` contains 320×200 `16UC1` depth in millimeters. Zero means invalid.

- `/tidesense/depth/camera_info` provides rectified intrinsics. Combining poses and depth requires the extrinsic transform between the body and `depth_optical_frame`.

The target rate is 20 Hz. Trajectory accuracy with the reduced feature count and window size is still unverified. See [board tests](VALIDATION.md).
