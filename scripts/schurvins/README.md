[English](#english)

# TideSense SchurVINS

SG2002 上的双目惯性里程计。默认采集 640×400 图像，通过原生 DDS 发布 ROS 2 位姿，也可同时从 U10 发送 MAVLink。

## 构建与部署

`build_all` 生成的镜像已包含 SchurVINS。单独构建时，在 SDK 根目录加载 ROS 2 环境后运行下列命令，将生成的 `schurvins-gcc11-native-dds-a53.tar` 解包到板端 `/mnt/data`。

```sh
JOBS=4 scripts/schurvins/build.sh
```

换板后用 TideConfigurator 应用[本机标定](CALIBRATION.md)。只需要无 ROS 的估计器时可设置 `SCHUR_ROS_BACKEND=none`。

## 实时运行

先停止其他采集程序。让双目对准有纹理的场景，初始化时保持静止。板端执行以下命令，按 Ctrl+C 停止。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
SCHUR_PREDICTION=0 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

电脑端按[原生 DDS 说明](native_dds/README.md)订阅 `/tidesense/pose` 和 `/tidesense/tracking`。`SCHUR_JPEG_QUALITY=80` 开启[双目 JPEG](CAMERA.md)，`SCHUR_ROS=0` 关闭 ROS 输出，串口不受影响。

启用[双目深度模块](modules/README.md)的版本可在 VIO 运行期间使用 `./run.sh --depth-ctl start 15` 和 `./run.sh --depth-ctl stop` 开关深度。

## 坐标系与串口

按[接收指南](https://github.com/HumpbackLab/tidesense_docs/blob/master/vio-output.md)在 TideConfigurator 中选择安装角和输出坐标系。安装角始终按机体 FRD 填写。ROS 2 和 MAVLink 共用局部坐标系，X 沿首次有效机头方向的水平投影。FRD 为前、右、下，FLU 为前、左、上。位置参考点是 IMU。

U10 TX 接飞控 RX，确认电平兼容、共地，匹配波特率与系统 ID。重启 VIO 后读取 `/mnt/data/tide-configurator/mavlink.yaml`，启用后通过 `/dev/ttyS1` 发送 MAVLink 2 `ODOMETRY`。

`SCHUR_PREDICTION=0` 输出视觉校正位姿（约 20 Hz），串口速度字段为 NaN。设为 `1` 时两路都输出 IMU 预测位姿，串口附带预测速度。115200 波特率建议 `SCHUR_PREDICTION_HZ=40`。失去跟踪时暂停位姿输出。

接入 [PX4](https://docs.px4.io/main/en/ros/external_position_estimation) 建议使用 FRD。先拆桨，在控制台用 `listener vehicle_visual_odometry 5` 核对位置、姿态、延迟和跟踪恢复，再验证融合。

## 录制与回放

在实时命令末尾加 `--record /mnt/data/vio-record`，使用新目录。正常退出后在同一程序目录下[回放](RECORDING.md)。

```sh
SCHUR_ROS=0 ./run.sh --replay /mnt/data/vio-record /mnt/data/replay-poses.csv
```

## English

SchurVINS runs stereo visual-inertial odometry on SG2002. It captures 640×400 images and publishes ROS 2 poses over native DDS by default. U10 can send MAVLink at the same time.

### Build and deploy

`build_all` includes SchurVINS. For a separate build, load the ROS 2 environment and run this command from the SDK root. Extract `schurvins-gcc11-native-dds-a53.tar` under `/mnt/data` on the board.

```sh
JOBS=4 scripts/schurvins/build.sh
```

Use TideConfigurator to apply [calibration for your board](CALIBRATION.md). Set `SCHUR_ROS_BACKEND=none` at build time to omit ROS support.

### Live operation

Stop other capture programs. Aim both cameras at a textured scene and hold still during initialization. Run on the board and press Ctrl+C to stop.

```sh
cd /mnt/data/schurvins-gcc11-native-dds
SCHUR_PREDICTION=0 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

Follow the [native DDS guide](native_dds/README.md#english) to subscribe to `/tidesense/pose` and `/tidesense/tracking`. Set `SCHUR_JPEG_QUALITY=80` for [stereo JPEG](CAMERA.md) or `SCHUR_ROS=0` to disable ROS while keeping serial output available.

Builds with the [stereo depth module](modules/README.md#english) support `./run.sh --depth-ctl start 15` and `./run.sh --depth-ctl stop` while VIO runs.

### Frames and serial output

Follow the [receiver guide](https://github.com/HumpbackLab/tidesense_docs/blob/master/en/vio-output.md) to set the mounting angles and output frame in TideConfigurator. Enter angles in body FRD for either output. ROS 2 and MAVLink share a local frame with X along the first valid horizontal heading. FRD means forward, right, down. FLU means forward, left, up. Position refers to the IMU.

Check voltage compatibility, connect U10 TX to autopilot RX and share ground. Match the baud rate and system ID. Restart VIO to load `/mnt/data/tide-configurator/mavlink.yaml`. When enabled, UART `/dev/ttyS1` sends MAVLink 2 `ODOMETRY`.

`SCHUR_PREDICTION=0` sends visually corrected poses at about 20 Hz with MAVLink velocity fields set to NaN. Set it to `1` for IMU-predicted poses on both outputs and predicted velocity on serial. At 115200 baud use `SCHUR_PREDICTION_HZ=40`. Pose output pauses when tracking is lost.

Use FRD for [PX4](https://docs.px4.io/main/en/ros/external_position_estimation). Remove propellers and run `listener vehicle_visual_odometry 5` on the PX4 console. Check position, attitude, latency and tracking recovery before testing fusion.

### Recording and replay

Append `--record /mnt/data/vio-record` to the live command using a new directory. After a clean stop, [replay](RECORDING.md) from the same program directory.

```sh
SCHUR_ROS=0 ./run.sh --replay /mnt/data/vio-record /mnt/data/replay-poses.csv
```
