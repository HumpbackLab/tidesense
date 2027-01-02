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
- `/tidesense/tracking` 为尽力传输的 `std_msgs/Bool`。初始化、退出跟踪或缺少同帧位姿时发送 false，深度和内参继续发布。此消息没有时间戳，不参与配对。跟踪质量为 `Insufficient` 时也会发送 false，并暂停发布位姿。

- `/tidesense/depth/image_raw` 是 320×200 的 `16UC1` 毫米深度图，0 表示无效。

- `/tidesense/depth/camera_info` 提供校正后的内参。融合位姿时需使用机体到 `depth_optical_frame` 的外参。

目标频率为 20 Hz。联合模式降低了特征数和窗口大小，轨迹精度仍待验证。见[板测记录](VALIDATION.md)。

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
- `/tidesense/tracking` carries an unstamped best-effort Bool. It reports false during initialization, after leaving tracking, or when the current pose is missing. Depth and camera info continue. An `Insufficient` quality rating also suppresses the pose and reports false.

- `/tidesense/depth/image_raw` contains 320×200 `16UC1` depth in millimeters. Zero means invalid.

- `/tidesense/depth/camera_info` provides rectified intrinsics. Combining poses and depth requires the extrinsic transform between the body and `depth_optical_frame`.

The target rate is 20 Hz. Trajectory accuracy with the reduced feature count and window size is still unverified. See [board tests](VALIDATION.md).
