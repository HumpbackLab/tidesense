# TideSense 实时 IMU + 双目

实时入口将双目图像和六轴惯性数据送入 SchurVINS。默认采集尺寸为 640×400。
纯视觉 `--camera` / `--camera-smoke`、离线 CSV 和合成自检入口仍可使用。

## 设备运行

```sh
cd /mnt/data/schurvins-gcc11-static-micro-ros
# 独立检查 IMU 频率、数据递增和静止重力模长，测试时保持板子静止
./run.sh --imu-test auto 10
# 真实双目 + IMU 输入测试，使用占位标定，不输出位姿
./run.sh --vio-smoke auto 120
# 安装镜头、完成实际双目/惯性标定后运行；0 表示持续运行
./run.sh --vio schurvins.yaml auto /tmp/vio-poses.csv 0
```

以上使用默认 SD 镜像路径及随包的当前测试板参数；其他硬件需换成本板标定。
关闭 micro-ROS 编译的独立包目录为 `/mnt/data/schurvins-gcc11-static`。

`auto` 在物理 SPI2 控制器 `0x041a0000` 下查找 `sc7u22` 或 `lsm6dso`。
也可直接指定对应的 `/dev/iio:deviceN`。

## LSM6DSO

- `tidesense_imu` 在启动时读取 WHO_AM_I 自动识别，注册一个六轴 IIO 节点。LSM6DSO 的寄存器配置与数据解码在 `tidesense_lsm6dso.c` 中。
- LSM6DSO 以 208 Hz 交付六轴样本，布局与 SC7U22 一致。每条样本携带 INT1 硬中断的单调时钟时间戳。每 10 个 INT1 边沿产生一次双目 FSIN，标称 20.8 Hz。
- 加速度计量程为 ±16 g，陀螺仪为 ±2000°/s。录制器从 IIO 读取对应的 SI 换算尺度。由旧版 ±2 g / ±250°/s 数据得到的 IMU 噪声和内参应在新量程下复核。
- 通过 IIO 节点的 `diagnostics` 和 `fsin_diagnostics` 查看驱动状态。正式 VIO 使用本机联合标定和 `imu_rate: 208`。
- 400 Hz IMU 的 UVC 配置适用于 SC7U22。LSM6DSO 可使用数据集录制器采集双目和 IMU。

## SC7U22 采集与融合

- `sc7u22.c` 处理 Silan 芯片的寄存器和数据格式。`tidesense_imu_core.c` 管理 SPI2、IIO 和 INT1。
  INT1 接 SG2002 pin 53 / SD1_D1 / PWR_GPIO20，推挽高有效、上升沿中断。
- VIO 使用默认 **200 Hz**、加速度 ±16g、陀螺仪 ±2000°/s、`NORM_AVG4` 带宽模式。
  这是 200 Hz 主数据通道支持的最少平均模式：加速度计平均 2 次、陀螺仪平均 4 次；
  不能在此通道完全关闭滤波。与此前 OSR4 的录制相比，需重新测量 IMU 噪声并标定相机–IMU 时间偏移。
  使用具名寄存器/位定义构造配置，启动时回读验证；量程属性只读。
  新内核允许在 IIO 缓冲和 FSIN 均停止时，将两路采样率一起切换为 200 或 400 Hz；
  VIO 仍明确检查 200 Hz。独立 [UVC 模式](../uvc/README.md) 使用 400/40 Hz，正常退出恢复原频率。
- INT1 路由陀螺仪数据就绪。硬中断入口首先调用 `ktime_get_ns()` 保存 **CLOCK_MONOTONIC**
  纳秒时间；线程化中断读取六轴并检查两路数据就绪。用户态不重新打时间戳。
  先启用 GPIO IRQ、再路由传感器 DRDY，避免启动丢边沿。首次路由可能对应启动期间
  保留的数据，该首条中断数据会被丢弃。
- SPI mode 3、1 MHz；保留本板已验证的事务前 WHO_AM_I 预读。
  SPI 消息线程通过内核 `spi->rt` 机制设为实时优先级。板级启动脚本
  `/etc/init.d/S21imu_priority` 进一步将 SC7U22 IRQ 线程设为 `SCHED_FIFO 95`、SPI2
  消息线程设为 `SCHED_FIFO 94`，均高于 ISP/VPSS 的 90；每次开机自动应用，
  按线程名称和物理控制器定位。运行该脚本的 `status` 可读回设置。
- FIFO 关闭、BDU 开启；每次中断连续读取状态及六轴寄存器。读取耗时达到一个采样周期（200Hz 为 5ms，400Hz 为 2.5ms）时
  丢弃并统计，不把可能已更新的数据配上旧时间。没有硬件序号，所以不能声称能精确统计所有丢样。
  无数据时消费者超时报错，没有轮询传感器的兜底路径。
- IIO scan：6 个 little-endian int16，顺序 accel XYZ / gyro XYZ，偏移 12–15 是 padding，
  偏移 16 是 little-endian int64 时间戳，共 24 字节。应用验证 scan 布局、频率、时钟，
  并从 IIO scale 属性换算为 rad/s 和 m/s²，保留芯片轴方向。
- 用户态 `poll()` 等待的是 IIO 文件描述符可读，**不是轮询传感器寄存器**。
  IIO 内核缓冲 512 条；每次图像处理前消费全部未交付 IMU，包含第一条晚于图像的样本。
  用户态历史最多 2000 条；时间倒退、间隔达到 15 ms、溢出、饱和或中断流停滞均报错。
- 正常退出/Ctrl-C 禁用 IIO 缓冲；只有 FSIN 也已关闭时才停止传感器测量。SIGKILL 无法执行清理；异常退出后先确认
  无消费者，再手动 `echo 0 > /sys/bus/iio/devices/iio:deviceN/buffer/enable`，同时向相应 IIO 目录的 `fsin_enable` 写入 0 停止遗留的相机触发，然后重新启动。
- 诊断：`cat /sys/bus/iio/devices/iio:deviceN/diagnostics`。
  包含硬中断数、入队数、SPI 错误、未就绪、超时丢弃、内核缓冲丢弃、间隔异常、
  最大中断线程调度延迟及最大中断到读取完成时间，均为本次驱动加载以来累计值。
  这些是软件可观测指标，不能替代外部仪器测得的中断边沿延迟。

## 标定与时间

### 单级 IMU 内参

LiveImu 只把芯片数据换算为 rad/s 和 m/s²，不读取任何外部校准文件。
标定采集和录制保存这些标称 SI 值；运行 VIO 时由完整 `schurvins.yaml` 中的
`imu_params` 一次性补偿加速度计和陀螺仪。配置格式和公式见
[运行说明](README.md#实时运行)。

配置以 `input_domain: raw_si` 标明输入域，支持 `accel_inverse_matrix`、
`gyro_inverse_matrix`、`gyro_accel_matrix` 和两个三维输出偏移。
偏移表示固定输入变换，VIO 仍估计当前运行的残余零偏。
Kalibr 导出不会把某次采集拟合的零偏固定为长期偏移。
新的内参必须与相机–IMU 外参、坐标系和时间偏移配套使用。

新录制的 `imu-source.yaml` 保存采样率、IIO 单位尺度和 `imu_value_domain: raw_si`，
不再保存第二套校准系数。读取测试输出标称 SI 数据；判断标定精度应使用经过统一模型的 VIO 数据。
数值检查目标为 `schurvins_imu_intrinsics_test`，覆盖完整矩阵、输出偏移、交叉敏感项和重复补偿防护。

`--vio` 要求两路尺寸相同的真实双目标定（640×400、640×480 或 1280×800）及 `imu_params` / `imu_initialization`。SC7U22 使用 `imu_rate: 200`，LSM6DSO 使用 `imu_rate: 208`。
`T_B_C` 的 B 必须是上述芯片 IMU 坐标系，不能把原来相机坐标系的双目标定直接当成惯性外参。
需要实际测定噪声、偏置、相机—IMU 外参与时间偏移。

左 VI PTS 和 IMU 都使用单调时钟，但 VI PTS 是图像到达时间，IMU 是硬中断响应时间。
INT 时间不包含用户态调度和 SPI 读取延迟，但仍存在 GPIO/CPU 中断响应延迟和传感器内部滤波延迟。
这不等于曝光中心和惯性物理测量时刻已精确对齐；需要重新标定相机–IMU 时间偏移。
标定使用 `tidesense_record` 保存原始双目、IMU 数据与中断时间戳。详见 [联合标定说明](CALIBRATION.md)。
可在 YAML 顶层填入已标定的 `live_camera_time_offset_ns`（有符号整数）：

```yaml
# t_image_for_estimator = left_vi_pts_ns + live_camera_time_offset_ns
live_camera_time_offset_ns: 0
imu_params:
  delay_imu_cam: 0.0
  imu_rate: 200
  # 其余参数使用完整的实际标定文件
```

默认偏移 0 不代表已经同步标定。入口要求 `delay_imu_cam=0`，避免重复应用时间修正。
FSIN 由 IMU INT1 中断分频产生，同步两颗相机；VI 到达时间与 IMU 测量时刻仍需标定对齐。
`--vio-smoke` 使用 `camera-smoke.yaml` 占位参数，只验证输入和融合调用链；未装镜头时不能验证 VIO 精度。

## 构建、部署与回退

在 SDK 根目录：

```sh
source build/envsetup_soc.sh
defconfig sg2002_tidesense_arm64_sd
build_kernel
clean_osdrv
build_osdrv
SCHUR_WITH_MICRO_ROS=ON scripts/schurvins/build.sh
```

需配套更新 SD 第一分区的 `boot.sd` 和根文件系统 `/mnt/system/ko/` 下的模块，
再重启。**SD 第一分区必须复制 `install/soc_sg2002_tidesense_arm64_sd/rawimages/boot.sd`**
（FIT 魔数 `d0 0d fe ed`），不能复制上一级带 `CIMG` 升级头的同名文件，否则 U-Boot 无法启动。
仅替换应用无法提供 IIO 中断时间戳。SchurVINS 的 ON/OFF micro-ROS 版本都使用 IIO。
本次板端旧启动镜像与旧模块备份在 `/mnt/data/sc7u22-iio-backup/boot.sd.before-iio`
和 `/mnt/data/sc7u22-iio-backup/ko.before-iio.tar`。
回退时将旧 `boot.sd` 复制回挂载的 SD 第一分区，恢复匹配的模块，再同步并重启。
旧版用户态 spidev 程序只适用于旧内核；不要在 IIO 驱动运行时强制解绑去运行旧程序。

寄存器依据：[士兰微 SC7U22TH 说明书 1.0](https://docs.gtai-tech.com/static-file/a72e4498-eb87-4ec6-8b93-e7b5dff71aee/4be0b73b-7008-472b-9730-a0415d090127.pdf)
5.9、5.40、5.42、5.48；初始化协议的 PX4 授权见 `LICENSE.PX4-SC7U22`。

## IIO / INT1 实板验证（2026-09-20）

新内核、设备树、厂商模块与两种 SchurVINS 程序已部署到当前 TideSense。
配置为 200 Hz，实际速率约 199.53 Hz；没有人为按 5 ms 补造时间戳。

| 测试 | 结果 |
| --- | --- |
| 连续启停 | 20 次，每次 1 秒，全部通过 |
| 独立 IMU 约 10 秒 | 2004 条，199.534 Hz；间隔 4.995–5.028 ms |
| 双目＋IMU | 120 对全部融合；12020 条 IMU，199.531 Hz，最大间隔 5.079 ms |
| 每帧额外处理延迟 100 ms | 40 对全部融合；5832 条 IMU，199.528 Hz，最大间隔 5.076 ms |
| Ctrl-C | 正常退出，IIO buffer/enable=0、FSIN enable=0 |
| 互斥与错误输入 | 第二个 IIO 打开被内核 EBUSY 拒绝；缺失 IMU、占位生产标定被拒绝 |
| micro-ROS ON / OFF | A53 GCC11 全静态构建通过；两种二进制 QEMU 合成自检均为 6 帧融合通过 |

最终累计 24313 次硬中断、24289 条入队；差值 24 为每次启动主动丢弃的第一条数据。
SPI 错误、未就绪、超时读取丢弃、内核缓冲丢弃、异常间隔计数均为 0。
最大硬中断到线程开始延迟 3.086 ms，最大硬中断到读取完成 4.513 ms。
时间戳取自此前的硬中断，不取这些延迟之后的读取完成时间。
独立测试中用户态最大接收滞后约 40.6 ms，但记录的采样间隔仍约 5 ms；
这说明缓冲消费延迟没有被写成采样时间。以上均为本次测试观测值，不保证最坏实时延迟。

修复并验证了两项启用问题：板级 GPIO 缺少 `#interrupt-cells`；
先路由 DRDY、后启用 IRQ 可能丢掉首次上升沿。最终顺序是先启用 IRQ 再路由 DRDY。

静止加速度模长约 **9.02 m/s²**，偏离标准重力；仍需校准尺度/零偏并检查传感器精度，
不能把读取和时序测试通过解释为惯性测量准确。VIO 测试使用占位标定，不验证位姿精度。
相机 VI 到达时刻与 IMU 数据就绪时刻之间的偏移仍需 cam–IMU 标定；
标定模式可用 `--imu auto` 录制图像和 IMU，之后通过 Kalibr 求解外参与时间偏移。

原始记录：主机 `install/sc7u22-iio/board-restarts.log`、
`install/sc7u22-iio/results/sc7u22-iio-acceptance/`；
板端 `/mnt/data/sc7u22-iio-acceptance/`。

## 历史实板验证（2026-09-18，旧 spidev 轮询实现）

以下数据不适用于本次 IIO/INT1 实现；新实现的中断时序需要单独验证。

完整回归脚本：`./bin/test-imu-board.sh "$PWD"`。
默认日志目录 `/tmp/schurvins-imu-test`；测试会使用两路相机与 IMU，结束后停止采集。

| 测试 | 最终结果 |
| --- | --- |
| 独立 IMU 10 秒 | 2005 条，200.48Hz，最大间隔 5.44ms，静止重力模长 10.04m/s² |
| 双目＋IMU | 120 对均 `imu_fused`，加入 1384 条 IMU；200.47Hz，最大间隔 9.06ms |
| 额外 100ms 图像处理延迟 | 处理 40 对、替换 88 对旧图像，加入 1224 条 IMU，软件惯性队列未丢样 |
| 纯视觉 / 离线合成自检 | 分别 30 对无 IMU、6 对均 IMU 融合，通过 |
| 互斥、错误标定、缺失 IMU | 拒绝并返回非零，通过 |
| Ctrl-C 清理 | 58 对均融合后正常退出；最终 FSIN 关闭，SPI 线程恢复 SCHED_OTHER/0 |

并发采集仍有软件时间戳抖动（最终 120 对测试有 8 个间隔超过 7.5ms），不等于硬件同步精度。
未装镜头、使用占位标定；以上仅验证数据接入、融合调用和清理，不验证位姿精度。
测试摘要见 `board-test-imu.log`，原始日志保存在主机
`install/schurvins-gcc11-static/imu-results/schur-imu-acceptance/`。
部署前设备程序备份在主机 `install/schurvins-gcc11-static/backup-before-imu-20260918/board-app.tar`。

## INT1 分频触发相机

当前内核支持 PWR_GPIO0 FSIN：开启后每 10 次 INT1 硬中断触发一次（约 20 Hz），
上升沿在读取 SPI 之前直接写 GPIO，100 µs 后由硬高精度定时器拉低。
启用 FSIN 会自动维持 200 Hz IMU，即使没有 IIO 消费者也会读取并清除 DRDY。
相机先启动、IIO 后启动不会重置分频；相机停止后已有 IIO 消费者仍能继续读取。
接口与软件延迟统计见 [OV9281 说明](../ov9281/README.md)。
