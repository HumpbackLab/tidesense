[English](#english)

# VIO 与 TPU 深度联合输出

A53 和 TPU 共用一对同步图像。请先停止占用相机或 IMU 的其他程序。

A53 直接通过原生 ROS 2（Cyclone DDS）发布。主机准备好 ROS 2 Humble 和 TPU SDK 后，在仓库根目录编译。

```sh
scripts/schurvins/build.sh
scripts/vio-depth/build.sh
```

将 `tidesense-vio-depth-a53.tar` 解包到板端 `/mnt/data`，保留本机标定，板端启动。

```sh
/mnt/data/tidesense-vio-depth/run.sh
```

电脑和板端使用相同的 `ROS_DOMAIN_ID`（默认 0），通过 USB 网络自动发现。电脑端按采集时间戳检查配对频率。

```sh
source /opt/ros/humble/setup.bash
python3 scripts/vio-depth/receive.py --seconds 30 --require-tracking --output /tmp/joint-result
```

- `/tidesense/pose` 是 `odom` 下的机体位姿。仅跟踪有效时发布。
- `/tidesense/tracking` 为尽力传输的 `std_msgs/Bool`。初始化、退出跟踪或缺少同帧位姿时发送 false，深度和内参继续发布。此消息没有时间戳，不参与配对。在 `Tracking` 阶段，`Insufficient` 默认不影响位姿发布。与普通 VIO 一样，可显式设置 `SCHUR_HEALTH_GATE=1` 过滤低质量帧。

- `/tidesense/depth/image_raw` 是 320×200 的 `16UC1` 毫米深度图，0 表示无效。

- `/tidesense/depth/camera_info` 提供校正后的内参。融合位姿时需使用机体到 `depth_optical_frame` 的外参。

联合模式与普通 VIO 共用默认配置，120 个特征、240 个种子、5 个关键帧、窗口 4，FAST 从第 0 层开始，阈值 10。目标频率为 20 Hz，轨迹精度仍待验证。见[板测记录](VALIDATION.md)。

## English

The A53 runs VIO and the TPU computes depth from the same stereo pair. Stop other camera and IMU users first.

The A53 publishes directly over native ROS 2 (Cyclone DDS). With ROS 2 Humble and the TPU SDK installed, build from the repository root.

```sh
scripts/schurvins/build.sh
scripts/vio-depth/build.sh
```

Extract `tidesense-vio-depth-a53.tar` under `/mnt/data` on the board. Keep the device calibration and run on the board.

```sh
/mnt/data/tidesense-vio-depth/run.sh
```

Use the same USB network and `ROS_DOMAIN_ID` (default 0). Check timestamp matches on the host.

```sh
source /opt/ros/humble/setup.bash
python3 scripts/vio-depth/receive.py --seconds 30 --require-tracking --output /tmp/joint-result
```

- `/tidesense/pose` gives the body pose in `odom`. It is published only during valid tracking.
- `/tidesense/tracking` carries an unstamped best-effort Bool. It reports false during initialization, after leaving tracking, or when the current pose is missing. Depth and camera info continue. As with standalone VIO, an `Insufficient` quality rating during `Tracking` suppresses the pose only if you set `SCHUR_HEALTH_GATE=1`.

- `/tidesense/depth/image_raw` contains 320×200 `16UC1` depth in millimeters. Zero means invalid.

- `/tidesense/depth/camera_info` provides rectified intrinsics. Combining poses and depth requires the extrinsic transform between the body and `depth_optical_frame`.

Joint and standalone VIO share the same defaults with 120 features, 240 seeds, 5 keyframes, a window of 4 and FAST starting at level 0 with threshold 10. The target rate is 20 Hz. Trajectory accuracy is still unverified. See [board tests](VALIDATION.md).
