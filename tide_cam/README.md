# tide_cam

面向 TideSense 的进程内相机采集公共库。

## 构建 CV610

CV610 后端用于 TideSense Nano 的单颗 OV9281，默认 **1280×800 mono8、60 fps 自由运行**。
也可选择原生 640×400 全视场采样模式。
内核提供 LSM6DSO `fsin_enable` 时，可显式选择 `TIDE_CAM_SYNC_HARDWARE` 和
`fps={0,0}`。使用 208 Hz 陀螺仪配置，中断十次分频得到约 20 Hz 的 FSIN。
`tide_cam` 在退出时关闭 FSIN。
`tide_cam_query_caps()` 返回 1 颗相机和这两种模式。`tide_cam_acquire()` 交付一帧，
`camera_count == 1`，`frames[0].camera_id == 0`，行步长等于图像宽度。
独立构建和 Nano 共享录制器默认使用 ISP 处理 RAW10 并输出 YUV，库把 Y 平面交付为 mono8。VI 帧号保存在
`sensor_sequence`，以每个源帧加一的方式计数。VI PTS 映射到 `CLOCK_MONOTONIC` 纳秒。

CV610 支持 `exposure_max_us` 和 `left_inverted`。曝光上限默认 500 µs，按传感器整行周期向下取整，
最低接受 10 µs。自动曝光调节 OV9281 的曝光行数和模拟增益，并使用 ISP 数字增益。ISP 使用 OV9281
的标称黑电平和 SDK 默认 Gamma 曲线。关闭 ISP 锐化，避免高增益时放大标记边缘的噪声。
图像旋转在复制 Y 平面时处理。共享录制器的 MJPEG 预览使用 Q90，录制的 mono8 帧不经过 JPEG 编码。

CV610 ISP 路径按 SDK 的 `sample_comm_vi` 顺序启动 MIPI、VI 和 ISP，使用离线 VI、RAW10 行压缩、
深度为 2 的 YUV 通道，关闭 VI 3DNR。OV9281 在 ISP 传感器初始化回调中进入自由运行或外部触发模式。
Nano 只有 I²C0。构建时用`src/cv610/sensor_i2c_hal.h` 编译 SDK 的 `sensor_i2c.c` 和
`sensor_i2c_init.c`，让 ISP 通过 SDK 单总线模块写入曝光和模拟增益。

使用旧的 `scripts/dataset` 构建目录时，检查 CMake 缓存中的 `TIDE_CAM_CV610_ISP`。传入
`-DTIDE_CAM_CV610_ISP=ON` 恢复 ISP。需要做 RAW 对照时可显式传入 `-DTIDE_CAM_CV610_ISP=OFF`。
此时 VI 直接输出 RAW10，录制保存其高 8 位，曝光受 `exposure_max_us` 限制，ISP 自动曝光和增益停用。
只有 MJPEG 预览会扣除 16 级黑电平并应用 sRGB 曲线。同步和硬件 JPEG 编码保持启用。

其他尺寸和帧率、双目 JPEG 会返回 `TIDE_CAM_UNSUPPORTED`。单目仅支持倒置位 0，选择右目会返回 `TIDE_CAM_INVALID`。
采集需要在 Nano 上使用 root 运行。它和单目预览共用相机锁，并通过 SDK 的同一套
MPP 组件、OV9281 寄存器表和驱动交接流程访问相机。

在 TideSense 工作区加载 CV610 工具链。`src/cv610/` 包含相机、ISP、I²C 适配、寄存器表和加载脚本。工作区内的 Hi3516CV610 SDK 提供 MPP 头文件、ISP sensor_i2c 源码、库和与内核匹配的模块。
`recording/cv610/live-imu.h` 同时供录制器和 OpenVINS 使用，按陀螺仪时间戳插值加速度，输出 `ImuSample`（纳秒、rad/s、m/s²）。录制器可独立于 OpenVINS 编译。

```sh
source scripts/nano/env.sh
bash "$TIDESENSE_SDK/scripts/nano/setup.sh"
bash "$TIDESENSE_SDK/scripts/nano/build.sh" sdk
bash "$TIDESENSE_SDK/tide_cam/build.sh"
```

构建将库、头文件、CMake 包、示例和 MPP 运行文件放在
`Hi3516CV610/output/tidesense_nano/tide_cam/usr/`。将所需内容部署到 Nano 的
`/usr/` 后，用已有的 `tide_cam_capture` 入口运行。

```sh
tide_cam_capture --free-run --frames 100
```

CMake 子项目可设置 `TIDE_CAM_BACKEND=CV610` 和指向 Hi3516CV610 的
`TIDE_CAM_SDK_ROOT`，使用 `cmake/cv610-musl.cmake` 工具链，
再链接 `tide_cam::tide_cam`。从安装目录调用 `find_package(tide_cam CONFIG REQUIRED)`
时，交叉链接主机需要能访问构建时的 SDK 库路径。
如果应用自行设置运行环境，可用 `LD_LIBRARY_PATH=/usr/lib/tidesense-nano` 提供 MPP 动态库路径。

主机合同测试通过模拟采集验证能力查询、帧元数据、相机互斥和 FIFO 丢帧报告。

```sh
cmake -S tide_cam -B /tmp/tide-cam-host \
  -DTIDE_CAM_BACKEND=TEST -DTIDE_CAM_BUILD_TESTS=ON
cmake --build /tmp/tide-cam-host
ctest --test-dir /tmp/tide-cam-host --output-on-failure
```

## SG2002

当前 SG2002 后端支持双 OV9281，camera 0 为左相机，camera 1 为右相机；
图像默认保持原始安装方向。以下尺寸均输出 mono8，支持硬件同步和自由运行：

| 尺寸 | 传感器取景方式 |
| --- | --- |
| 640×400（默认） | 全视场子采样 |
| 640×480 | 中央窗口裁剪，不是对 640×400 拉伸 |
| 1280×800 | 全分辨率 |

模式能力通过 `tide_cam_query_caps()` 查询，不支持的尺寸/帧率明确返回
`TIDE_CAM_UNSUPPORTED`。`mode` 仅指定尺寸和像素格式，不包含帧率。

- **IMU 触发**（`TIDE_CAM_SYNC_HARDWARE`）：帧率由触发源决定。当前 SG2002 板级触发为 IMU 200 Hz / 10，
  名义 20 Hz，通过只读 `caps.hardware_sync_fps` 查询；调用方没有同步帧率设置。
  config 的 `fps` 必须保持 `{0,0}`，传入其他值会在启动硬件前明确报错。
- **自由运行**：使用独立的 `config.fps = {分子, 分母}` 设置。
  当前三个尺寸均接受名义 **1.67..60 fps**，默认 20 fps；通过
  `caps.free_run_fps_min/max/default` 查询。支持整数及有理数，如 `{30,1}`、`{30000,1001}`。
  库通过 ISP/驱动调整传感器帧长，没有在采集后抽帧。
- **传感器主同步**：在配置中选择 `TIDE_CAM_SYNC_SENSOR_MASTER`，设置主摄 ID 和有理数帧率，
  再调用 `tide_cam_open()`。分辨率由 `config.mode` 配置。TideSense 的 ID 0 为左目，1 为右目。
  两目共用 FSIN，由选定的主摄输出，SG2002 记录边沿并据此配对双目。
  普通速率沿用 60 fps 以内的 ISP 路径。当前高速组合为 640×480 @180 和 640×400 @210，
  使用 VI 前端 DMA 输出 mono8，需要启用 FSIN 输入事件，且加载 `cv181x_vi.ko` 时传入
  `tidesense_fe_only=1`。功能由 SDK 的 `osdrv/interdrv/vi/chip/cv181x` 提供。
  普通速率使用模块的默认 ISP 后端模式。

### 采集与时间戳

默认要求完整双目。诊断预览可设置 `config.allow_partial=1`，此时每组只包含本次收到的图像，
通过 `camera_count` 和每帧的 `camera_id` 判断左右相机；缺失相机不会阻塞另一侧。
该模式不能与直接 VI JPEG 编码同时启用，录制和 VIO 应保留默认的完整双目要求。

```text
SG2002 VI → 缓存失效 → 一次复制到库的缓冲池 → 帧引用 → 调用方
```

每颗相机的 `timestamp_ns` 为 `CLOCK_MONOTONIC` 纳秒。普通路径记录 VI 到达时间，
高速前端 DMA 路径记录 VI 帧起始时间（`TIDE_CAM_TIMESTAMP_VI_SOF`）。这个时间由内核在处理
VI 帧起始中断时读取 `CLOCK_MONOTONIC`，并非硬件锁存时间，可能受中断延迟影响。
帧组时间取左目的 VI 时间，保留两路各自时间戳；`sensor_sequence` 保留各路 VI `u32TimeRef`，
组 `sequence` 从 1 递增。

默认硬件同步由 IMU 的 INT1 每 10 次中断触发 FSIN。SC7U22 为 200 Hz IMU 和 20 Hz 双目，
LSM6DSO 为 208 Hz IMU 和 20.8 Hz 双目。库通过 SPI2 IIO 节点发现触发能力和帧率。
传感器主同步通过同一 IIO 节点接收 FSIN 输入事件。
可选择 `TIDE_CAM_SYNC_NONE` 自由运行，此时仅按到达时间近邻配对，不保证曝光同步。
`sync` 表示配置的同步方式，不是独立测量的同步精度。

传感器主同步交付完整双目，`fsin_sequence` 和 `fsin_timestamp_ns` 标识配对使用的边沿，
`exposure_ns` 是两目共同的曝光时长。主摄选择与帧数组顺序独立。
帧有效期与现有 `acquire/release` 相同。并排布局由调用方处理；现有 JPEG 接口返回同一帧组的左右独立 JPEG。

## 使用

```c
#include <tide_cam.h>

tide_cam_config config;
tide_cam_config_init(&config, sizeof(config)); /* 默认 IMU 触发，帧率由触发源决定 */
/* 可选：config.mode.width = 1280; config.mode.height = 800; */

tide_cam *camera = NULL;
char error[256];
int status = tide_cam_open(&config, &camera, error, sizeof(error));
if (status != TIDE_CAM_OK) {
    /* 处理 status 和 error。 */
    return status;
}

const tide_cam_frame_set *frames;
status = tide_cam_acquire(camera, &frames, 1000);
if (status == TIDE_CAM_OK) {
    /* 读取 frames->frames[i]，data 在 release 前持续有效。 */
    /* 在此完成处理，或持有整组引用到异步处理结束。 */
    tide_cam_release(camera, frames);
}
tide_cam_close(camera);
```

### 可选的双目硬件 JPEG

`config.jpeg_quality` 默认 `0`（关闭）；设置为 `1..99` 启用左右独立、原尺寸的 JPEG 编码。
采集帧率仍由原来的硬件触发或自由运行配置决定，没有 JPEG 限速器。

```c
config.jpeg_quality = 80; /* 在 tide_cam_open 前设置 */

/* 在应用自己的 JPEG 工作线程中调用，与 mono8 消费线程并行。 */
const tide_cam_jpeg_pair *pair = NULL;
int status = tide_cam_get_jpeg(camera, &pair);
if (status == TIDE_CAM_OK) {
    /* pair->frames[0/1].data 和 size 是左右各一张完整 JPEG 的只读视图。
     * 在这里发送、序列化或使用；库不提供 ROS、DDS、HTTP 或文件输出。
     * 异步发送必须等外部发送者不再引用这些字节，才能 release。 */
    tide_cam_release_jpeg(camera, pair);
}
```

编码由 `get_jpeg()` 的调用线程执行；库不额外创建编码线程。
SG2002 后端直接将仍被持有的 VI YUV420 物理帧描述符提交 VENC，不拼图、缩放，
不从 mono8/OpenCV 图像复制回来。返回地址直接引用 VENC 的连续码流，库不再复制 JPEG。
当前驱动每张 JPEG 返回一个 packet；左右使用两个独立编码通道及各自的 ES 缓冲。
若系统配置了共享 ES 缓冲（`bSingleEsBuf=1`），开启 JPEG 会明确拒绝，不修改全局编码配置。

一组结果包含 `sequence` 和 `frames[2]`；每张图保留 `camera_id`、尺寸及各自原始 VI 时间戳。
组编号与 mono8 的同源帧组一致。JPEG 时间仍是 monotonic VI arrival，不做标定补偿或 ROS 时间换算。

只允许一个逻辑 JPEG 消费者、一次借出一组。重复取用返回 `TIDE_CAM_BUSY`；
未归还前阻塞下一次采集，不主动替换或丢 JPEG。调用者负责让“编码、发送、归还”整条支路足够快；
慢消费者会拖慢 mono8/VIO，VI 的有限缓冲也可能积压或丢失输入，不能依靠此接口保存无限历史。
编码失败作为相机会话错误上报，不静默降级。

停止时由应用的控制线程调用 `tide_cam_stop()`，阻塞等待新 JPEG 的线程会被唤醒，
返回 `TIDE_CAM_STOPPED`（若已有采集错误则返回该错误）。已经借出的 JPEG 在 stop 后仍有效。
stop 会取消尚未开始编码的输入，停止阶段不保证交付最后一组 JPEG。
归还并结束 JPEG 线程后再 close。存在借用或编码调用时，close 返回 BUSY。
JPEG 开启时，stop 只停止采集，VENC/SYS 资源保留到 close，防止释放应用正在读取的码流。
各 stop/close 调用仍必须由调用方串行化。

自由运行的初始化与频率设置：

```c
tide_cam_config config;
tide_cam_config_init_free_run(&config, sizeof(config)); /* 自由运行，默认 20 fps */
config.fps = (tide_cam_rate){30, 1};
/* 后续 open/acquire/release/close 与同步模式一致。 */
```

### 构建 SG2002

在工程根目录执行：

```sh
tide_cam/build.sh
```
默认产物：

```text
install/tide_cam/
  include/tide_cam.h
  lib/libtide_cam.a
  lib/cmake/tide_cam/
  bin/tide_cam_capture
```

也可在已生成 SDK archives 后，用 GCC 11 构建全静态应用：

```sh
cmake -S tide_cam -B install/tide_cam-gcc11-static \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/tide_cam/cmake/sg2002-gcc11.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXE_LINKER_FLAGS=-static \
  -DTIDE_CAM_BUILD_BOARD_TESTS=ON
cmake --build install/tide_cam-gcc11-static -j4
```

同一 CMake 工程可使用：

```cmake
add_subdirectory("$ENV{TIDESENSE_SDK}/tide_cam" tide_cam-build)
target_link_libraries(my_app PRIVATE tide_cam::tide_cam)
```

或将 `install/tide_cam` 加入 `CMAKE_PREFIX_PATH` 后 `find_package(tide_cam CONFIG REQUIRED)`。
`TIDE_CAM_BUILD_DIR`、`TIDE_CAM_INSTALL_DIR`、`TIDE_CAM_TOOLCHAIN`
可调整 build.sh 的构建目录、安装目录和工具链。

### SG2002 设备运行
将 `tide_cam_capture` 复制到板端，例如：

```sh
./tide_cam_capture --frames 100
./tide_cam_capture --frames 100 --fifo
./tide_cam_capture --width 640 --height 480 --frames 100
./tide_cam_capture --width 1280 --height 800 --frames 100 --fifo
./tide_cam_capture --width 1280 --height 800 --frames 100 --free-run
./tide_cam_capture --free-run --fps 30 --frames 100
./tide_cam_capture --free-run --fps 30000/1001 --frames 100
./tide_cam_capture --sensor-master right --width 1280 --height 800 --fps 60 --fifo
./tide_cam_capture --sensor-master right --width 640 --height 400 --fps 210 --fifo --buffers 16
./tide_cam_capture --frames 0  # Ctrl-C 后在主线程正常关闭
```

`--sensor-master` 需要 `--fps`，`--free-run` 可选 `--fps`。默认 IMU 触发模式由触发源决定帧率。

从 C API 选择传感器主同步时，复用上面的 `config` 和帧租借接口。

```c
config.sync = TIDE_CAM_SYNC_SENSOR_MASTER;
config.master_camera_id = 1;
config.fps = (tide_cam_rate){60, 1};
int status = tide_cam_open(&config, &camera, error, sizeof(error));
```

`tide_cam_config_init()` 记录调用方的配置结构体大小。后续字段追加在尾部，
新库读取已发布的结构体版本并为缺少的字段使用默认值。
旧库收到无法识别的较大结构体时返回 `TIDE_CAM_UNSUPPORTED`。

`config.inverted_cameras` 按相机 ID 选择倒置，`1u << camera_id` 表示把对应相机
旋转 180°。单目使用 bit 0，默认值为 `0`。设备配置文件的 `left_inverted` 和
`right_inverted` 由 `tide_cam_config_load_file()` 分别映射到 bit 0 和 bit 1。

传感器主同步的 `tide_cam_stop()` 停止采集，SDK 系统资源保留到
`tide_cam_close()`。如果调用方使用 SDK 编码器，先释放自己的编码器和缓冲。

验证记录与测试命令见 [VALIDATION.md](VALIDATION.md)。
