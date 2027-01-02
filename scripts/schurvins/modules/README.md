[English](#english)

# 实时 VIO 扩展模块

深度和普通 VIO 共用 `schurvins_stereo --vio`、标定和相机。启动、停止深度或改变推理频率都保留现有的 VIO 状态。模型加载或推理抛出异常时，模块将报告错误并释放资源，可以修正问题后重试。VIO 与深度共享进程，模块无法隔离底层驱动崩溃或进程内存耗尽。

## 构建与使用

准备好 TPU SDK、原生 ROS 2 和[双目模型](../../vio-depth/README.md#model)后，在 SDK 根目录运行以下命令。

```sh
SCHUR_BUILD_DEPTH=ON TIDESENSE_US3NET_MODEL=/path/to/us3net.cvimodel scripts/schurvins/build.sh
```

将包解到板端并应用本机标定。只支持两路 640×400 灰度输入。以下示例在第一个终端启动 VIO。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
SCHUR_PREDICTION=0 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

在第二个终端控制同一进程。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
./run.sh --depth-ctl start 15
./run.sh --depth-ctl status
./run.sh --depth-ctl start 20
./run.sh --depth-ctl stop
```

- 运行时默认关闭。为 VIO 进程设置 `SCHUR_DEPTH=1` 可以随 VIO 启动。可选 `SCHUR_DEPTH_HZ=1..20`（默认 15，使用固件切换脚本启用 C906 后为 20）和 `SCHUR_DEPTH_MODEL`（默认程序包下的 `us3net.cvimodel`）。目标频率受采集、VIO 和推理负载限制。
- 本地控制接口仅在启用原生 ROS 2 的实时 VIO 模式提供。默认套接字为 `/run/tidesense-depth.sock`，权限 0600。覆盖路径时，为服务和控制命令设置相同的 `SCHUR_DEPTH_SOCKET`。
- 深度发布至 `/tidesense/depth/image_raw`（320×200，16UC1，毫米，0 表示无效）和 `/tidesense/depth/camera_info`。图像和内参共用采集时间。跟踪丢失期间深度仍可用，内部同帧位姿被标记为无效。需要和 ROS 视觉位姿按原始时间戳精确配对时，使用 `SCHUR_PREDICTION=0`。高频 IMU 预测位姿有自己的时间戳。
- 模型推理和发布均在 VIO 线程之外。输入和输出各自最多保留一个待处理项，过载时优先新帧。状态里的 `actual_hz` 统计推理完成频率，`queued` 表示发布线程接受的帧数，接收频率需在订阅端另测。使用 `SCHUR_DEPTH_PROFILE_CSV=/tmp/depth.csv` 记录原始帧号、时戳、线程 CPU 毫秒和各处理阶段耗时。`latency_ms` 从左目原始采集时间到深度计算结束，不含 ROS 网络发送。

### 性能统计

执行 `./run.sh --depth-ctl status`。第一帧完整推理后，`c906=1 image_io=1 tdma=1` 分别表示网络算子卸载、图像校正和视差转换卸载、大张量 DMA 搬运已生效。可按[固件说明](../../c906-us3net/FIRMWARE.md)更新旧固件。

`cpu_ms` 为本次启用或调频以来每张深度图的平均 A53 线程 CPU 时间。20 Hz 的目标帧周期为 50 ms。若平均 3.7 ms，则深度计算线程使用单核约 7.4%。等待硬件、VIO、发布线程以及驱动后台任务需分别统计。

设置 `SCHUR_DEPTH_PROFILE_CSV` 后，`depth_cpu_ms` 记录单帧总计，`downsample_cpu_ms`、`rectify_cpu_ms`、`encode_cpu_ms`、`forward_cpu_ms` 和 `convert_cpu_ms` 依次记录降采样、校正、输入编码、模型前向与深度换算的线程 CPU 时间。原来的 `downsample_ms` 等字段包含等待和被抢占的时间。各段分别计时，总和与总计可能有少量差异。

## 新增模块

1. 在 [module.hpp](module.hpp) 的 `Module` 基类上实现 `onFrame` 或 `onDepth`。在 [stereo.cpp](../stereo.cpp) 启动阶段注册，首帧到达后不再修改模块列表。
2. 回调只接收只读视图。需要延长图像生命周期时复制 `cv::Mat` 头，写入前深拷贝。推理和 I/O 放在工作线程，可复用 [Latest](latest.hpp) 的非阻塞单槽队列。必须保留全部样本的录制等业务另选队列。
3. `FrameInfo` 随计算结果传递，保存原始帧号、采集和 ROS 时间戳、视觉校正得到的 IMU 机体位姿 `T_W_B`。它与串口安装角变换、IMU 预测无关。下游要检查 `pose.valid` 和数据时效。不能用计算完成时的最新位置覆盖该位姿。
4. `onFrame` 和 `onDepth` 分别从 VIO 与深度线程调用，可能并发。回调不能抛异常或阻塞，`stop()` 负责停止并等待本模块的生产线程。退出时所有消费者保留到全部生产线程结束。
5. 在主机运行 `scripts/schurvins/tests/modules_test.sh`。测试使用替身模拟 TPU 和 ROS，验证真实模块的限频、忙时覆盖、跟踪丢失、资源释放和故障恢复。

## English

Build with `SCHUR_BUILD_DEPTH=ON` and point `TIDESENSE_US3NET_MODEL` at the compiled stereo model. The module requires native DDS and a calibrated 640×400 stereo pair. Use the commands above to start VIO and change depth rate or stop inference from a second shell. The estimator and camera stay active. Set `SCHUR_DEPTH=1` on the VIO process to enable the module on startup. The default target is 15 Hz, or 20 Hz after enabling the [C906 firmware](../../c906-us3net/FIRMWARE.md) with the switch script. Run the control commands as the VIO user.

The module publishes a 320×200 image (16UC1, mm, zero invalid) and camera info using the original acquisition time. Use `SCHUR_PREDICTION=0` for exact timestamp joins with visual poses. Predicted poses use IMU timestamps. Tracking loss invalidates the internal pose but does not suppress depth.

Register consumers before streaming. The frame and depth callbacks may overlap, must return promptly and must never modify shared images. Copy the frame metadata along with any retained image handles. Use a bounded worker queue for asynchronous tasks. The reported `actual_hz` measures completed inferences and `queued` counts publisher submissions. Verify network delivery separately at the receiver.

After the first complete inference, check `c906=1 image_io=1 tdma=1` in the status reply. `cpu_ms` averages depth worker CPU time per frame since activation or the last rate change. The five CSV fields ending in `_cpu_ms` for each stage exclude hardware waits and time spent off the CPU. Publication and VIO run separately.
