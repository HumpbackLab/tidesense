# TideSense 数据集录制

`tidesense_record` 独立录制同步双目图像和 IMU。图像由 `tide_cam` 在同一进程采集并无损压缩，保留左右 VI 到达时间戳和 IMU 中断时间戳。采集模式为 640×400（默认）、640×480 和 1280×800 mono8。SC7U22 的标称频率为 IMU 200 Hz、双目 20 Hz，LSM6DSO 为 IMU 208 Hz、双目 20.8 Hz。1280×800 对写盘带宽要求较高，当前板卡仅验证了短时录制，持续录制应使用较低分辨率。

录制的原始数据可用于相机与 IMU 标定、SchurVINS 回放，或导出为 EuRoC 风格目录及 ROS 1 bag。TideConfigurator 提供网页预览、录制和取回流程。

## 构建与部署

`build_all` 会构建并预装录制器。单独构建时，在 SDK 根目录运行：

```sh
scripts/dataset/build.sh
```

生成 `install/soc_sg2002_tidesense_arm64_sd/tidesense-dataset-a53.tar`，在设备 `/mnt/data` 解包。首次构建需先准备 `scripts/schurvins/build.sh` 生成的 GCC 11、OpenCV 和 yaml-cpp 依赖；录制器本身不链接 VIO。

## 录制

启动前停止其他相机或 IMU 消费者，确认数据分区有足够空间。在设备上运行：

```sh
cd /mnt/data/tidesense-dataset
./run.sh --output /mnt/data/dataset-001
```

输出目录必须不存在。Ctrl-C 正常停止，排空写入队列并保存完成标记。常用参数：

| 参数 | 作用 |
| --- | --- |
| `--seconds 120` | 到时自动停止；省略时手动停止 |
| `--width 640 --height 480` | 选择受支持的采集尺寸 |
| `--queue-pairs N` | 调整图像与压缩包的总待写容量，范围 1–128 |
| `--calibration SCHUR.yaml` | 随录制保存标定；首次标定可省略 |

相机曝光上限和左右目倒置可通过设备 `/mnt/data/tide-configurator/camera.conf` 调整，修改后重启采集生效。录制保留传感器输出方向及尺寸，并保存未经去畸变的图像。IMU 保存标称 SI 单位，不预先应用 VIO 的 IMU 内参。

录制器的 `--camera-profile` 报告板端支持的采集尺寸、默认模式和相机与 IMU 采样率。预览编码和 IMU 探测由 `tide_cam` 的录制接口处理。Nano 使用 CV610 VENC，TideSense 使用 SG2002 VPSS/VENC。

## 文件与完整性

主要输出包括 `frames.bin`、`imu.csv`、`camera-config.yaml`、`imu-source.yaml` 和 `metadata.yaml`。每组图像经逐行 uint8 差分和 Zstandard 无损压缩后写入 `frames.bin`，附带校验和。压缩和写盘在独立线程执行。写盘队列耗尽时会报错并留下 `INCOMPLETE`。

`COMPLETE` 表示录制已结束并完成刷盘；它不代表整段存储文件已从 SD 卡重新读取。取回电脑或开始标定时仍需校验压缩帧、图像尺寸、数量和相机与 IMU 连续性。录制器保存的图像时间是 VI 到达时间，不是曝光中心；算法回放应使用匹配该设备的时空标定。

`frames.bin` 的文件头为 `TIDESENSE_ZST_V1\n`。每段包含 4 字节小端压缩长度及一个独立的 Zstandard 帧。解压后是 56 字节 CameraHeader，紧接每路 `width × height` 字节的差分图像。`tidesense-dataset-v3` 元数据明确记录 `camera_count`。头部的图像计数以一帧为一个单位，元数据分别记录采集漏帧和采集队列丢帧。旧录制仍可用 [export.py](export.py) 读取。

## 导出

在电脑上安装导出依赖，并将录制目录取回本地：

```sh
python3 -m venv .venv-dataset
.venv-dataset/bin/pip install PyYAML numpy zstandard rosbags==0.9.23
.venv-dataset/bin/python scripts/dataset/export.py dataset-001 dataset-export --bag
```

导出结果包括各相机的 `mav0/camN/data/`、`mav0/imu0/data.csv`、`imu.csv` 和可选的 `dataset.bag`。双目录制另生成供 SchurVINS 使用的 `stereo.csv`。有匹配标定时生成 `replay.yaml`。图像保留录制时的方向。

`dataset.bag` 是 ROS 1 bag。单目包含 `/cam0/image_raw` 和 `/imu0`，双目还包含 `/cam1/image_raw`。使用 OpenVINS 或其他算法时，应提供本设备的内参、畸变、外参、IMU 噪声和时间偏移。历史验证记录见 [VALIDATION.md](VALIDATION.md)。
