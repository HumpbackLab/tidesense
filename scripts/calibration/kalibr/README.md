[English](#english)

# Kalibr 标定工具

安装 Podman 和 catatonit，在 SDK 根目录以普通用户运行。输入可用 ROS 1 bag 文件或 ROS 2 bag 目录。

```sh
scripts/calibration/kalibr/build.sh
scripts/calibration/kalibr.sh /path/to/ros2-bag \
  --lens fisheye --target /path/to/target.yaml \
  --topics /left/image_raw /right/image_raw --output cali/cameras
```

默认使用 6×4 AprilGrid 和 `wide` 模型。按实际镜头和话题修改示例，输出目录必须是新目录。双目时间戳须一致。

联合标定读取 `stereo-camchain.yaml` 和实测 IMU 参数，完整步骤见[标定流程](../README.md)。静止数据可单独分析噪声。

```sh
scripts/calibration/kalibr.sh cali/static.bag --allan --imu-topic /imu0
```

检查 `imu.yaml` 的拟合结果，含 `null` 的参数不能用于求解。[模型与验证](VALIDATION.md)

## English

Install Podman and catatonit. Run Kalibr from the SDK root as a regular user with a ROS 1 bag file or ROS 2 bag directory.

```sh
scripts/calibration/kalibr/build.sh
scripts/calibration/kalibr.sh /path/to/ros2-bag \
  --lens fisheye --target /path/to/target.yaml \
  --topics /left/image_raw /right/image_raw --output cali/cameras
```

The defaults are a 6×4 AprilGrid and the `wide` model. Adjust the example to match your lenses and topics. Use a new output directory and synchronized stereo timestamps.

Joint calibration uses `stereo-camchain.yaml` and measured IMU parameters. See the [calibration workflow](../README.md#english). To estimate noise from stationary data, run the following command.

```sh
scripts/calibration/kalibr.sh cali/static.bag --allan --imu-topic /imu0
```

Review the fit in `imu.yaml`. Resolve any `null` values before calibration. [Models and validation](VALIDATION.md)
