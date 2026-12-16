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
| `400p50-ae` / `400p50-ae-lock` | 640×400 @50，RAW10 | 1280×400 | 双目同步自动曝光，可选灯光锁相 |
| [`events210`](#高速双目模拟事件) | 640×400 @210，RAW8 | 1280×400 | 固定曝光，PWM 同步，需前端 VI 模块 |
| [`events50`](#双目模拟事件预览) | 640×400 @50，RAW10 | 1280×400 | 双目模拟事件，自动曝光与灯光锁相 |
| `800p60` | 1280×800 @60，RAW10 | 2560×800 | 已验证，需带 FSIN 输入事件的内核 |
| `480p180` | 640×480 @180，RAW8 | 1280×480 | 需 FSIN 输入事件和 VI 前端模块 |
| `400p210` | 640×400 @210，RAW8 | 1280×400 | 需 FSIN 输入事件和 VI 前端模块 |

TideSense 可选的开机 UVC 档位均由右目输出 FSIN，左目跟随，默认选择 `400p40`。
命令行 `./run.sh start 400p40` 仍使用 IMU 触发。直接调用 `bin/tidesense_uvc`
并传入 `--master right` 时，`400p40` 也使用右目触发。采集库启用 SC7U22 IIO 的
`events/in_count0_change_rising_en`，将共用的 SG2002 引脚切到输入，并记录同步边沿。
连续档启动时须收到连续配对的双目帧，失败时 `run.sh` 回滚 USB 配置。
两个 RAW8 档需要 SDK 的 `osdrv` 编译出的 VI 模块。启动脚本在 VI 空闲时重新加载模块
并传入 `tidesense_fe_only=1`，停止后恢复 ISP 路径。RAW8 下两目各使用一条 MIPI 数据 lane。
USB 端点使用 1024 字节。
180 和 210 fps 档启动时读取相机设置里的最大曝光时间，把它作为固定曝光的上限。
实际曝光按传感器行时间向下取整，并受档位限制（分别约 5.31 和 4.53 ms）。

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

## 双目模拟事件预览

新增的 `events50` 档位用黑白轮廓显示左右眼捕捉到的亮度变化，方便观察运动方向。
例如，亮物体在深色背景上向右移动时，右侧新覆盖的区域变白，左侧露出的背景变黑。
亮度没有明显变化的区域保持灰色。

在设备上运行以下命令即可切换当前视频流，开机设置保持不变。

```sh
cd /mnt/data/tidesense-uvc
./run.sh apply-profile events50
```

USB 重连后，在电脑的相机应用中选择 **MJPEG 1280×400、50 fps**。左右画面各占 640×400。
设备会自动调节双目曝光，补偿整体亮度变化并过滤孤立噪点。启动时还会测量灯光频闪，
尝试将采集节奏与灯光同步。无法锁相时，自动曝光和事件预览仍可继续工作。
可用 `./run.sh phase-status` 查看当前档位和锁相状态，用 `./run.sh stop` 关闭预览。

该档位根据连续图像模拟事件，每帧保留同步时间和 IMU 数据，不提供单个事件的时间戳或计数。
需要灰度图像做 VIO 时，请切回普通图像档位。

## 高速双目模拟事件

`events210` 用于捕捉快速运动。双目以 210 fps 为目标，每隔约 4.76 ms 比较一次亮度，
每对输入各生成一张左右拼接事件图。亮度上升显示为白色，下降显示为黑色，变化不足时显示为灰色。
没有跨帧拖影叠加。帧中保留 FSIN 序号、帧时间戳、实际曝光时间和 IMU 数据。
UVC 最多缓存三帧以吸收短暂的调度延迟。新会话从最新帧开始，首帧只附带此前 10 ms 内的 IMU 样本。
每帧只能表示该采样周期内的净亮度变化，不能解析周期内单独事件的时间。

在 UVC 应用目录运行 `./run.sh apply-profile events210`。USB 重连后执行
`./run.sh phase-status`。成功时 `live_profile` 为 `events210`，`phase_status` 为 `idle`，
表示无需灯光锁相。切换期间为 `measuring`，失败时为 `failed`。切档不会保存开机配置。
可用 `./run.sh apply-profile events50` 恢复自动曝光与灯光锁相，或用 `./run.sh stop` 停止。

此档使用两路 RAW8 与板载 PWM 同步，需要与 400p210 相同的内核、VI 模块和接线。
请使用明亮稳定的光源。默认固定曝光 500 µs、JPEG 质量 30。可在启动时调整，
例如 `EVENTS210_EXPOSURE_US=1000 EVENTS210_QUALITY=25 ./run.sh apply-profile events210`。
曝光可设 50～4500 µs，传感器按行量化。曝光越长越容易产生运动模糊。
JPEG 质量范围 1～99。USB 高速模式每微帧 1024 字节，210 fps 下理论上限约 39 KB/帧，
协议与 IMU 还需占用部分带宽。运动区域密集时若出现跳帧，可先降低 JPEG 质量。

Windows 可用 `python events210.py --preview --seconds 30` 预览，默认显示上限 60 fps，
每个收到的原始帧均参与统计。用 `--save motion.mjpg` 保存原始流，再用
`python events210.py --file motion.mjpg --replay-fps 30` 逐帧慢放。实时采集需 FFmpeg
或 imageio-ffmpeg，显示图像还需 OpenCV 与 NumPy。仅分析文件时只需 Python 标准库。

## 50 fps 防频闪档

双目使用同一组曝光和增益，曝光上限为 19 ms。开启可选的灯光锁相后，设备自动测光并微调帧周期，
让拍摄时刻跟随约 100 Hz 的灯光亮度周期，减轻画面忽明忽暗。无法锁相时，继续以 50 fps 自动曝光输出。

可在 TideConfigurator 的「开机设置」立即启动或保存此档位。也可在板端 UVC 包目录运行
`./run.sh apply-auto` 启动自动曝光，或运行 `./run.sh apply-phase-ae` 启动自动曝光加锁相。
灯光锁相和网页测光需要支持 RAW8 前端采集的 VI 驱动。

## 数据格式

模拟事件帧使用 APP15 标志位 `0x40`，可通过 `decode.py` 返回的 `event_image` 字段与普通图像区分。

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
| 104–107（v2） | 曝光时长（ns），自动曝光档以 0 表示逐帧时长不可用 |
| 108–111（v2） | 保留 |
| 头之后 | IMU 样本，含序号、时间戳、六轴 int16 原始值和 32 位标志 |

头标志分别表示单调时钟、IMU 间隔或饱和、IMU 缓冲覆盖、双目配对丢弃及首次输出或重新开流。样本标志表示采样间隔过长或某轴饱和。若 USB 主机丢帧，该帧携带的 IMU 样本也可能丢失；接收端应检查图像与样本序号。

字段定义和解析实现见 [protocol.c](protocol.c)、[decode.py](decode.py)。板端验证记录见 [VALIDATION.md](VALIDATION.md)。
