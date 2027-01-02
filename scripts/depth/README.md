[English](#english)

# 双目深度

板端用 StereoBM 生成 320×200 深度图，由 A53 通过原生 ROS 2（Cyclone DDS）发布。需要同时运行 VIO 时用[联合模式](../vio-depth/README.md)。

在电脑的 SDK 根目录构建。将 `tidesense-depth-a53.tar` 解包到板端 `/mnt/data`，替换为本机标定。

```sh
scripts/schurvins/build.sh
scripts/depth/build.sh
```

板端停止 VIO、录制和 UVC（用 UVC 的 `run.sh stop` 恢复触发频率）。

```sh
cd /mnt/data/tidesense-depth
./run.sh
```

电脑与板端使用同一网络及相同的 `ROS_DOMAIN_ID`（默认 0）。电脑端执行 `source /opt/ros/humble/setup.bash`，运行 `python3 scripts/depth/receive.py --preview`。`/tidesense/depth/image_raw` 是 `16UC1` 光轴深度，单位毫米，0 无效。内参见 `/tidesense/depth/camera_info`。[性能](PERFORMANCE.md) · [验证](VALIDATION.md)

## English

StereoBM produces 320×200 depth images on the board and publishes them over native ROS 2 (Cyclone DDS). Use [combined mode](../vio-depth/README.md#english) to run VIO alongside depth.

Build from the SDK root on the host. Extract `tidesense-depth-a53.tar` under `/mnt/data` on the board and supply its own calibration.

```sh
scripts/schurvins/build.sh
scripts/depth/build.sh
```

Stop VIO, recording and UVC on the board. Use the UVC `run.sh stop` to restore the trigger rate.

```sh
cd /mnt/data/tidesense-depth
./run.sh
```

On the same network and `ROS_DOMAIN_ID` (default 0), source `/opt/ros/humble/setup.bash` on the host and run `python3 scripts/depth/receive.py --preview`. `/tidesense/depth/image_raw` carries optical-axis depth in millimeters (`16UC1`, zero is invalid). Read intrinsics from `/tidesense/depth/camera_info`. [Performance](PERFORMANCE.md) · [Validation](VALIDATION.md)
