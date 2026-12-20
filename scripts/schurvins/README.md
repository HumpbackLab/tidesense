# TideSense SchurVINS

在 SG2002 的 Cortex-A53 上运行双目惯性 VIO。`tide_cam` 在进程内采集两路 OV9281，默认 640×400。SC7U22 的标称频率为 IMU 200 Hz、双目 20 Hz，LSM6DSO 为 IMU 208 Hz、双目 20.8 Hz。相机保留 VI 到达时间和原始图像方向，IMU 采用 INT1 中断时间戳。程序默认通过原生 ROS 2 DDS 发布位姿，也支持现场录制和离线回放。

原生 DDS 构建支持可选的左右 JPEG 图像发布：`SCHUR_JPEG_QUALITY=80` 开启，默认关闭。
由应用工作线程调用 `tide_cam` 直接编码 VI 原始缓冲，再发布两个 CompressedImage topic；
第一版不限制发送频率，慢消费者会拖慢采集。接口、topic 和时间戳约定见 [CAMERA.md](CAMERA.md#左右-jpeg-经原生-dds-发布)。

## 构建与部署

在 SDK 根目录运行：

```sh
JOBS=4 scripts/schurvins/build.sh
```

默认生成 `install/soc_sg2002_tidesense_arm64_sd/schurvins-gcc11-native-dds-a53.tar`。将包复制到设备并解压到 `/mnt/data`。`build_all` 也会构建并预装此版本。

七项 `SCHUR_OPT_*` 优化开关默认开启；需要逐项关闭时在构建前显式设置环境变量，并检查产物的 `BUILD-INFO`。

构建时可用 `SCHUR_ROS_BACKEND=native-dds|micro-ros|none` 选择通信后端；默认是原生 DDS。三种后端使用独立构建目录。源码版本和依赖由 [sources.lock](sources.lock) 固定，构建入口会准备所需的 OpenCV、yaml-cpp、glog 等静态依赖。原生 DDS 的部署方式见 [native_dds/README.md](native_dds/README.md)。

随包的 `schurvins.yaml` 仅适用于对应设备。换板后需使用该板的相机内参、双目及相机与 IMU 外参、IMU 内参和时间偏移。TideConfigurator 可生成并应用标定结果；参数说明见 [CALIBRATION.md](CALIBRATION.md)。

## 实时运行

先停止其他相机和 IMU 采集程序。在设备上运行：

```sh
cd /mnt/data/schurvins-gcc11-native-dds
SCHUR_PREDICTION=0 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

`auto` 查找 SPI2 上的 IIO IMU。最后的 `0` 表示持续运行，按 Ctrl-C 停止并释放 FSIN、相机和 IIO。`poses.csv` 保存视觉校正位姿。启动时保持设备静止，并让双目看到有纹理的场景。曝光上限从设备 `camera.conf` 读取，详情见 [tide_cam](../../tide_cam/README.md)。

原生 DDS 默认发布 `/tidesense/pose` 和 `/tidesense/tracking`，电脑端 ROS 2 可直接订阅，无需 Agent。若要关闭发布，设置 `SCHUR_ROS=0`。固定 peer 的可选配置见 [native_dds/README.md](native_dds/README.md)。

如需使用旧版 micro-ROS 后端，可显式构建 `SCHUR_ROS_BACKEND=micro-ros`，先在电脑上启动 Agent：

```sh
source scripts/calibration/ros2-env.sh
ros2 run micro_ros_agent micro_ros_agent udp4 -p 8888
```

随后在设备上指定电脑的 USB 网卡地址：

```sh
SCHUR_MICRO_ROS=1 SCHUR_MICRO_ROS_AGENT=192.168.123.2 \
  ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

`/tidesense/pose` 是 `geometry_msgs/msg/PoseStamped`，表示 IMU 或机体在所选局部坐标系中的位姿；`/tidesense/tracking` 是 `std_msgs/msg/Bool`。两个话题使用 best effort QoS。`SCHUR_PREDICTION=0` 时视觉校正约 20 Hz；设置为 `1` 可按 IMU 采样率发布预测位姿。通信和时间戳语义见 [MICRO-ROS.md](MICRO-ROS.md)。

## 共用输出坐标系与 UART1 串口

关闭预测时，视觉位姿直接进入输出层。开启预测时，预测器先用视觉结果校正状态，再用 IMU 样本推算到最新时刻，将预测位姿送入输出层。输出层按 `output_frame` 和安装角度转换一次，再将相同的位置和姿态分发给 ROS 2 与 MAVLink。估计器、预测器和板端 CSV 沿用原始坐标系。

| `output_frame` | ROS 2 `frame_id` | MAVLink 位姿 / 预测速度 | 轴方向 |
| --- | --- | --- | --- |
| `frd` | `odom_frd` | `LOCAL_FRD` / `BODY_FRD` | 前、右、下 |
| `flu` | `odom_flu` | `LOCAL_FLU` / `LOCAL_FLU` | 前、左、上 |

FRD 和 FLU 均沿用 VIO 原点，局部 X 轴固定在首个有效机头方向的水平投影上。FRD 速度相对机体轴表示，FLU 速度相对固定局部轴表示。部分 PX4 版本对 FLU 姿态的处理不完整，接 PX4 建议选择 FRD。安装角统一按机体 FRD 填写，切换输出坐标系时保持不变。

配置器会同时写入 `output_frame` 和 `mount_rpy_deg`。旧版串口配置只有安装角时沿用 FRD。没有配置机体安装方向的旧设备或离线回放仍按 `odom` 发布估计器的 IMU 位姿。

仅实时 `--vio` 模式读取 `/mnt/data/tide-configurator/mavlink.yaml`。默认文件不存在或 `enabled: false` 时不打开串口。配置与标定文件分开保存，重启 VIO 后生效。可用 `SCHUR_MAVLINK_CONFIG` 指定其他文件。显式指定的文件若不存在、配置无效或串口无法打开，启动会报错。

在板端从安装包复制 [mavlink.yaml.example](mavlink.yaml.example) 到上述路径，填写安装角度后启用。例如，左目朝前、图像正立且图像右方对应机体右方时使用以下设置。

```yaml
enabled: true
output_frame: frd
device: /dev/ttyS1
baud: 115200
system_id: 1
mount_rpy_deg: [0, 0, 0]
```

- U10 的 UART1 TX 接飞控所选 MAVLink 串口的 RX，两板共地，接线前确认电平兼容。UART0 用于系统控制台。串口为 8N1，无流控，波特率可选 115200、230400、460800、921600。PX4 端需使用相同波特率，启用 MAVLink 2。`system_id` 与飞控一致，组件 ID 固定为 197。
- 选择 FRD 或 FLU 时均须填写 `mount_rpy_deg`。将标定时左目图像对应的相机前、右、下坐标系旋转到机体前、右、下坐标系，按 [roll, pitch, yaw] 填角度，旋转矩阵为 Rz(yaw) Ry(pitch) Rx(roll)。相机朝下且图像上方朝机头时填 `[0, -90, 0]`。程序使用左目标定的 `T_B_C` 计算 IMU 与机体的旋转。位置和速度参考点为 TideSense IMU，飞控端按实际安装位置设置外部视觉传感器偏移。
- 发送 [MAVLink 2 ODOMETRY](https://mavlink.io/en/messages/common.html#ODOMETRY)。四元数按 wxyz 表示机体到所选局部坐标系的旋转。时间戳为采样时的板端单调时钟微秒，单向发送，不做双向时间同步。角速度和协方差未知，填 NaN，质量值为 0（未知）。
- ROS 和 MAVLink 共享 `SCHUR_PREDICTION`。设为 `0` 时不启动预测线程，两路都只发送视觉校正位姿（约 20 或 20.8 Hz），MAVLink 的 `vx`、`vy`、`vz` 均填 NaN。设为 `1` 时两路都使用 IMU 预测，MAVLink 同时发送预测速度，默认按 IMU 原始频率输出。单独设置 `SCHUR_ROS=0` 不影响串口。
- 开启预测后可用 `SCHUR_PREDICTION_HZ` 设置两路共同的目标输出频率，取值为 1 到 IMU 采样率之间的整数。按样本时间戳选帧，跟踪丢失和恢复立即通知输出端。预测器内部采样、`SCHUR_PREDICTION_CSV` 和视觉校正 CSV 均不受限频影响。关闭预测时忽略该设置。
- 例如 `SCHUR_PREDICTION=1 SCHUR_PREDICTION_HZ=40 SCHUR_HEALTH_GATE=1 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0`。每条串口消息约 244 字节，115200 波特率下建议设置 40 Hz，200 或 208 Hz 全速输出可选 921600。串口拥塞时丢帧，ROS 不等待串口。
- 两路共用原有跟踪判断。设置 `SCHUR_HEALTH_GATE=1` 可排除跟踪质量不足的帧。预测沿用原有的 500 ms 视觉校正超时。失去跟踪时暂停发送位姿，MAVLink 恢复时递增 `reset_counter`。
- 按 [PX4 外部视觉接入说明](https://docs.px4.io/main/en/ros/external_position_estimation) 配置接收端。先在拆桨台架上用 PX4 控制台 `listener vehicle_visual_odometry 5` 检查数据。选择 FRD 时，沿初始机头方向前移、向右移、向下移时，应分别看到 X、Y、Z 增大。核对姿态、延迟和跟踪丢失后的恢复行为，再单独验证 EKF2 融合。

在 SDK 根目录可用 QEMU 和安装了 `pymavlink` 的 Python 验证串口协议。先完成上面的默认构建，再运行以下命令。

```sh
core=install/schurvins-gcc11-static/core-native-dds
cmake --build "$core" --target schurvins_mavlink_test
python3 scripts/schurvins/tests/mavlink_output_test.py qemu-aarch64 "$core/schurvins_mavlink_test"
```

## 录制与回放

要保存实时 VIO 消费的输入，可在 `--vio` 命令末尾加 `--record NEW_DIR`。录制目录必须尚未存在；正常结束后可运行：

```sh
SCHUR_MICRO_ROS=0 ./run.sh --replay /mnt/data/vio-record /mnt/data/replay-poses.csv
```

只需录制数据集而不运行 VIO 时，使用 [独立录制器](../dataset/README.md)。录制文件和回放条件见 [RECORDING.md](RECORDING.md)。

程序也接受已配对图像与 IMU 的 CSV 输入：

```sh
./run.sh calibration.yaml stereo.csv imu.csv poses.csv
```

`stereo.csv` 行格式为 `timestamp_ns,left_image,right_image`；`imu.csv` 为 `timestamp_ns,gx,gy,gz,ax,ay,az`，单位依次为 rad/s 与 m/s²。时间戳必须属于同一时钟域、严格递增，IMU 覆盖完整相机区间。输入数据应匹配传入的标定和 `raw_si` IMU 模型。

相机、IMU 的硬件和接口细节分别见 [CAMERA.md](CAMERA.md)、[IMU.md](IMU.md)。性能实验与结果保存在 `bench/` 和 `tests/`，不作为默认运行参数。
