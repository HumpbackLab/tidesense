[English](#english)

# 双目深度

板端用 StereoBM 生成 320×200 深度图，通过 micro-ROS 发布。需要同时运行 VIO 时用[联合模式](../vio-depth/README.md)。

在电脑的 SDK 根目录构建并启动 Agent。将 `tidesense-depth-a53.tar` 解包到板端 `/mnt/data`，替换为本机标定。

```sh
SCHUR_WITH_MICRO_ROS=ON scripts/schurvins/build.sh
scripts/depth/build.sh
source scripts/calibration/ros2-env.sh
export FASTRTPS_DEFAULT_PROFILES_FILE="$PWD/scripts/schurvins/micro_ros/calibration-agent.xml"
ros2 run micro_ros_agent micro_ros_agent udp4 -p 8888
```

板端停止 VIO、录制和 UVC（用 UVC 的 `run.sh stop` 恢复触发频率），将下方地址换成电脑 IP。

```sh
cd /mnt/data/tidesense-depth
SCHUR_MICRO_ROS_AGENT=192.168.123.2 ./run.sh
```

另开电脑终端加载 ROS 2，运行 `python3 scripts/depth/receive.py --preview`。`/tidesense/depth/image_raw` 是 `16UC1` 光轴深度，单位毫米，0 无效。内参见 `/tidesense/depth/camera_info`。[性能](PERFORMANCE.md) · [验证](VALIDATION.md)

## English

StereoBM produces 320×200 depth images on the board and publishes them over micro-ROS. Use [combined mode](../vio-depth/README.md#english) to run VIO alongside depth.

Build and start the Agent from the SDK root on the host. Extract `tidesense-depth-a53.tar` under `/mnt/data` on the board and supply its own calibration.

```sh
SCHUR_WITH_MICRO_ROS=ON scripts/schurvins/build.sh
scripts/depth/build.sh
source scripts/calibration/ros2-env.sh
export FASTRTPS_DEFAULT_PROFILES_FILE="$PWD/scripts/schurvins/micro_ros/calibration-agent.xml"
ros2 run micro_ros_agent micro_ros_agent udp4 -p 8888
```

Stop VIO, recording and UVC on the board. Use the UVC `run.sh stop` to restore the trigger rate. Substitute the host IP below.

```sh
cd /mnt/data/tidesense-depth
SCHUR_MICRO_ROS_AGENT=192.168.123.2 ./run.sh
```

In another ROS 2 shell on the host, run `python3 scripts/depth/receive.py --preview`. `/tidesense/depth/image_raw` carries optical-axis depth in millimeters (`16UC1`, zero is invalid). Read intrinsics from `/tidesense/depth/camera_info`. [Performance](PERFORMANCE.md) · [Validation](VALIDATION.md)
