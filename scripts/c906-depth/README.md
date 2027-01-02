# TideSense 双目深度卸载到 C906 和 TPU

适用于双目 SG2002。A53 继续运行 SchurVINS，C906 在 FreeRTOS 上独占 TPU。仅保留作传统匹配对照实验。使用 [US³Net 深度模块](../schurvins/modules/README.md) 时请保留 Linux TPU 驱动。

## 构建和部署

先按[联合模式](../vio-depth/README.md)准备 SDK、SchurVINS、原生 ROS 2 和 TPU 依赖。内核构建输出和符号表需要与目标板匹配。首次使用的设备按 [C906 在线重载说明](../c906/README.md)准备支持重载的启动固件，仅支持非 fast-image 的 0x8ff40000 内存布局。构建和运行脚本均不会写启动分区。

在仓库根目录执行以下命令。

```sh
scripts/c906-depth/build.sh
scp -O install/c906-depth.tar root@192.168.123.99:/mnt/data/
```

在板端解包。实验包自带相机和 IMU 助手，默认使用 `/mnt/data/schurvins-gcc11-native-dds/schurvins.yaml`。可以通过 `VIO_DEPTH_DIR` 或 `DEPTH_CALIBRATION` 覆盖目录或标定。使用本机实际标定，合成测试的 plane.yaml 仅供测试。

```sh
cd /mnt/data
tar -xf c906-depth.tar
/mnt/data/tidesense-uvc/run.sh status
```

先停用其他相机、邮箱和 TPU 任务。如果 UVC 正在运行，执行 `/mnt/data/tidesense-uvc/run.sh stop`，等待 USB 重新枚举并重连 SSH。如原先为右目主同步 400p40，结束后用 `TIDESENSE_UVC_SENSOR_SYNC=1 /mnt/data/tidesense-uvc/run.sh start 400p40` 恢复该档位。

## 验证和使用

```sh
cd /mnt/data/c906-depth
./run.sh check
./run.sh live --no-ros --frames 600 --profile /tmp/c906-depth.csv
C906_DEPTH_MATCHER=sad ./run.sh live
```

- `check` 在 Linux TPU 驱动下采集 12 对原始图像，为 SAD 和 SGM 分别计算 80 对合成图和同一批实拍图的参考结果，再切换到 C906 并逐像素比较毫米深度。任一不一致均返回失败。临时图像在退出时清理。
- `./run.sh live` 默认使用 `C906_DEPTH_MATCHER=sgm`。这是手动启动的传统匹配实验。tide_conf 的启动深度按钮已改用 Linux TPU 上的 US³Net，无需加载 C906 深度固件。用上面的 `sad` 命令可切回原匹配策略。此配置只影响 C906 联合模式。共享缓冲区布局已更新，升级时请将本包的深度固件、测试程序和联合程序一起替换。
- `live` 每帧只采集一次，A53 和 C906 并行处理这一对图像。与普通 VIO 共用默认配置，120 个特征、240 个种子、5 个关键帧、窗口 4，FAST 从第 0 层开始，阈值 10。可追加 `--features` 等选项。
- 在 `Tracking` 阶段，当前帧的位姿即使标记为 `Insufficient` 也默认发布。退出跟踪或缺少同帧位姿时，跟踪状态为 false。与普通 VIO 一样，可显式设置 `SCHUR_HEALTH_GATE=1` 过滤低质量帧。
- 板端运行 `./run.sh live` 时，A53 直接通过原生 ROS 2 发布深度图、CameraInfo、有效位姿和跟踪状态。电脑端使用[联合模式的接收脚本](../vio-depth/README.md)，两端的 `ROS_DOMAIN_ID` 需一致（默认 0）。`--no-ros` 可关闭发布。
- 运行脚本先检查 `echo=0` 和 `reload=1`，再卸载 Linux TPU 驱动、在线加载深度固件和桥接模块。正常结束或应用返回非零状态后自动恢复基础重载固件和 Linux TPU 驱动。不要强制卸载正在使用的模块。遇到硬件超时、恢复失败、进程被强制终止或残留锁时重启设备。

### 近距离深度

`live` 开启 ROS 时，A53 在收到 C906 完成通知后读取同帧校正图，缩小到 160×100，在发布线程使用双向 StereoBM 补充约 12–25 cm 的深度。主匹配和近距结果融合后再发布。距离范围随标定变化。`check` 只检查 C906 主匹配，`--no-ros` 不运行近距补算。

## 数据通路

A53 通过 8 MiB 缓存 ION 区共享数据。启动时生成双目校正映射、有效区域、Q4 深度查找表和可复用的 TPU 命令。每帧只传原始图和控制信息，等待一次邮箱往返并检查序号、状态和完成数。TPU 命令生成与 [Linux 路径](../depth/tpu-match/tpu_sad.cpp)共用实现。

C906 调度 TPU 完成 2×2 平均池化和 15×15 SAD 匹配，视差范围 D32。C906 执行定点双线性校正、XSobel、纹理与唯一性筛选、亚像素插值、反向一致性检查、连通域散斑过滤和毫米换算。输出为 320×200 的 16UC1 光轴深度，0 表示未知。参考相机由标定确定。

SGM 模式在上述流程中加入双向水平路径聚合。TPU 每隔 8 列、6 行保留一个位置的完整 32 个 SAD 代价，形成 35×31 的采样网格。C906 从左往右、从右往左各计算一次路径代价。聚合结果只帮助确认原分辨率的局部候选，不直接填充空洞。新增匹配须在局部代价、候选差距和视差一致性上通过检查，同时要求该点或相邻采样行的匹配代价明显低于其他视差的平均水平。图像边缘、遮挡区和无纹理区仍可能输出 0。避障时应将这些区域保留为未知。

CSV 中 `depth_cpu_ms` 仅统计 A53 深度工作线程的 CPU 时间。五个阶段列来自 C906 计时器，未计入所有缓存同步和唤醒开销。联合处理墙钟时间使用 `end_ns - begin_ns`，采集到板端完成的时延可用 `end_ns - left_ns` 估算。程序同步等待同帧结果，超过帧周期时可能跳过后续采集。详见[实测记录](VALIDATION.md)。
