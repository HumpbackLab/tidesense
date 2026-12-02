# TideSense UVC

将两路 OV9281 图像横向拼接为一路 MJPEG，通过 USB UVC 输出。每帧 JPEG 同时携带标称 400 Hz 的 SC7U22 IMU 样本。USB 复合设备保留 RNDIS 网络接口，设备地址为 `192.168.123.99`。

连续同步档通过 `tide_cam` 采集双目灰度图。UVC 程序负责横向拼接、硬件 MJPEG 编码和 USB 传输，
与 VIO、录制器及深度程序互斥。

## 设备要求

- SG2002 内核启用 UVC configfs gadget，以及 SC7U22 的 200/400 Hz 切换和 FSIN 支持。
- `dwc2.ko` 以 `gadget_desc_dma=0` 加载，`CONFIG_USB_UVCG_SG_TRANSFER` 关闭。
- 启动前 USB gadget 只有 SDK 的 `rndis.usb0` function；其他相机和 IMU 采集程序已停止。

每次启动向 USB High Speed 主机公布所选的一档 MJPEG。启动和停止会使 USB 重新枚举，SSH 连接可能短暂中断。

| 档位 | 单目采集 | 主机拼接尺寸 | TideSense 板端状态 |
| --- | --- | --- | --- |
| `400p40`（默认） | 640×400 @40，RAW10 | 1280×400 | 已验证 |
| `400p50-ae` | 640×400 @50，RAW10 | 1280×400 | 自动曝光/增益，50 Hz 自动防频闪 |
| `400p50`（命令行实验） | 640×400 @50，RAW10 | 1280×400 | 固定短曝光，可传入相位计划 |
| `800p60` | 1280×800 @60，RAW10 | 2560×800 | 已验证，需带 FSIN 输入事件的内核 |
| `480p180` | 640×480 @180，RAW8 | 1280×480 | 需 FSIN 输入事件和 VI 前端模块 |
| `400p210` | 640×400 @210，RAW8 | 1280×400 | 需 FSIN 输入事件和 VI 前端模块 |

TideSense 可选的开机 UVC 档位均由右目输出 FSIN，左目跟随，默认选择 `400p40`。
命令行 `./run.sh start 400p40` 仍使用 IMU 触发。直接调用 `bin/tidesense_uvc`
并传入 `--master right` 时，`400p40` 也使用右目触发。采集库启用 SC7U22 IIO 的
`events/in_count0_change_rising_en`，将共用的 SG2002 引脚切到输入，并记录同步边沿。
连续档启动时须收到连续配对的双目帧，失败时 `run.sh` 回滚 USB 配置。
两个 RAW8 档需要 SDK 的 `osdrv` 编译出的 VI 模块。启动脚本在 VI 空闲时重新加载模块
并传入 `tidesense_fe_only=1`，停止后恢复 ISP 路径。USB 端点使用 1024 字节。

## 构建与部署

在 SDK 根目录运行：

```sh
scripts/uvc/build.sh
```

生成 `install/soc_sg2002_tidesense_arm64_sd/tidesense-uvc-a53.tar`。将包复制到设备并解压到 `/mnt/data`。内核缺少上述功能时，还需部署对应的内核镜像、`dwc2.ko` 和 osdrv 模块；应用包不能代替内核更新。

## 使用

在设备上运行：

```sh
/etc/init.d/S21imu_priority start
cd /mnt/data/tidesense-uvc
./run.sh start 800p60
./run.sh status
./run.sh stop
```

`start` 和 `stop` 在后台完成 USB 模式切换；运行日志位于包目录的 `uvc.log`。停止后恢复纯 RNDIS 模式和启动前的 IMU 频率。

不切换 USB 时，可以将有限帧写入文件：

```sh
./run.sh capture /tmp/tidesense.mjpg 400 800p60
```

复制文件到电脑后，可用 `decode.py` 提取图像与元数据：

```sh
python3 scripts/uvc/decode.py tidesense.mjpg --output /tmp/tidesense-decoded --extract
```

Linux 主机可通过 `v4l2-ctl --list-devices` 查找 UVC 视频节点。普通摄像头软件可显示拼接画面；读取 IMU 元数据需要保留原始 MJPEG 数据。

## 50 fps 自动曝光

网页「开机启动 → UVC 档位」使用 `640×400 @50 fps（自动曝光）`，替换原来的短曝光锁相档。
两目仍由右目输出 FSIN，同步采集；各自的 ISP 自动调整曝光和增益。曝光上限为 19 ms，
固定帧率策略防止低照度时降低帧率。开启 50 Hz 自动防频闪，亮场允许缩短曝光以避免过曝；
因此自动曝光不等于任意灯光下都完全消除频闪。
网页「立即启动 50 fps 自动曝光」切换当前输出，「保存开机设置」供下次开机使用。
旧配置中的 `400p50-lock` 读取/保存时兼容转换为 `400p50-ae`。
UVC v2 元数据的 `exposure_ns=0` 表示自动曝光、两目曝光时长不固定，不应解释为零曝光时间。

## 用相机测光和命令行相位试验

独立的「灯光测量与曝光仿真」模块仍先只启动左目，以 640×32 RAW8、实测约 990 fps
采集 3400 条亮度与真实 FSIN 时间戳。测光使用固定短曝光，不受视频自动曝光影响。
测光结束后恢复此前的 UVC 档位，包括 50 fps 自动曝光。
命令行 `400p50` 和相位计划供相位试验使用，网页不再将其作为开机视频档位。

拟合会跳过不稳定的亮区，继续检查其他分区，保持信号质量、幅度和相位一致性的门槛。
失败时保留最近一次测量到 `phase-last-failure/`，具体原因记录在 `uvc.log`。
高速程序需要 `cv181x_vi.ko tidesense_fe_only=1`；自动流程负责切换并恢复该模块。
相位控制通过右目 OV9281 的帧长寄存器微调硬件 FSIN，左目跟随。可用
`uvc.log` 中的 `phase trim error_ns` 观察对计划相位的跟踪误差。
计划来自短时实测的灯光，换灯、灯光频率漂移或板子重启后需重新测量。

## 数据格式

每帧是合法 JPEG，SOI 后的 APP15 段以 `TIDESNS\0` 开头。IMU 触发的 `400p40` 使用 96 字节头的版本 1。传感器主同步档使用版本 2，头长 112 字节。两版每条 IMU 样本均为 32 字节，单帧最多 1024 条。多字节整数字段为小端，JPEG 段长度为大端。

固定头包含图像对序号、左右 VI 时间戳和 TimeRef、图像与 IMU 标称频率、样本数、丢帧计数及 IMU 量程系数。样本包含序号、时间戳、加速度和角速度六轴原始计数及状态标志。VI 到达、FSIN 输入中断和 IMU 数据就绪中断都使用设备的 `CLOCK_MONOTONIC`。版本 2 的图像对序号对应 FSIN 边沿，曝光时长由传感器行数换算。估算曝光中心仍需要标定 FSIN 边沿到曝光的偏移和 IMU 的有效延迟。

| 头内偏移 | 字段 |
| --- | --- |
| 0–13 | 8 字节标识、16 位版本、头长、样本长 |
| 14 | 16 位状态标志 |
| 16–47 | 图像对序号、左右 VI 时间戳（ns）及 TimeRef |
| 48–59 | 图像频率、IMU 频率、样本数 |
| 60–75 | IMU 环形缓冲覆盖数、输出端跳过的图像对数 |
| 76–91 | 加速度和角速度换算系数，两个 IEEE 754 binary64 |
| 92–95 | 保留 |
| 96–103（v2） | FSIN 上升沿时间戳（ns） |
| 104–107（v2） | 曝光时长（ns） |
| 108–111（v2） | 保留 |
| 头之后 | IMU 样本，含序号、时间戳、六轴 int16 原始值和 32 位标志 |

头标志分别表示单调时钟、IMU 间隔或饱和、IMU 缓冲覆盖、双目配对丢弃及首次输出或重新开流。样本标志表示采样间隔过长或某轴饱和。若 USB 主机丢帧，该帧携带的 IMU 样本也可能丢失；接收端应检查图像与样本序号。

字段定义和解析实现见 [protocol.c](protocol.c)、[decode.py](decode.py)。板端验证记录见 [VALIDATION.md](VALIDATION.md)。
