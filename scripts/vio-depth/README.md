[English](#english)

# VIO 与 US³Net 双目 AI 深度联合输出

A53 和 TPU 共用一对同步图像。请先停止占用相机或 IMU 的其他程序。

A53 直接通过原生 ROS 2（Cyclone DDS）发布。主机准备好 ROS 2 Humble 和 TPU SDK 后，先按下方[模型导出步骤](#model)准备模型，也可设置 `TIDESENSE_US3NET_MODEL` 指向已编译的 BF16 文件。随后在仓库根目录编译。

```sh
scripts/schurvins/build.sh
scripts/vio-depth/build.sh
```

将 `tidesense-vio-depth-a53.tar` 解包到板端 `/mnt/data`，保留本机标定，板端启动。

```sh
/mnt/data/tidesense-vio-depth/run.sh
```

电脑和板端使用相同的 `ROS_DOMAIN_ID`（默认 0），通过 USB 网络自动发现。电脑端按采集时间戳检查配对频率。

```sh
source /opt/ros/humble/setup.bash
python3 scripts/vio-depth/receive.py --seconds 30 --require-tracking --output /tmp/joint-result
```

- `/tidesense/pose` 是 `odom` 下的机体位姿。仅跟踪有效时发布。
- `/tidesense/tracking` 为尽力传输的 `std_msgs/Bool`。初始化、退出跟踪或缺少同帧位姿时发送 false，深度和内参继续发布。此消息没有时间戳，不参与配对。在 `Tracking` 阶段，`Insufficient` 默认不影响位姿发布。与普通 VIO 一样，可显式设置 `SCHUR_HEALTH_GATE=1` 过滤低质量帧。

- `/tidesense/depth/image_raw` 是 320×200 的 `16UC1` 毫米深度图，0 表示无效。

- `/tidesense/depth/camera_info` 提供校正后的内参。融合位姿时需使用机体到 `depth_optical_frame` 的外参。

### 双目 AI 深度

双目深度只运行 US³Net，不调用传统 SAD、SGM 或近距 StereoBM。模型含 12,102 个参数，使用 KITTI 权重。它在网络内部比较左右图特征并预测像素视差。VIO 仍使用原始双目和 IMU。深度线程处理 320×200 校正图，将正视差参考图送入 `left`（这台板为物理右相机），另一幅送入 `right`。两路灰度复制为三通道，按 ImageNet 均值和标准差归一化后在顶部补 8 行零。输出裁去这 8 行，按 `深度毫米 = 校正焦距像素 × 基线毫米 / 视差像素` 转换。Linux TPU 运行 BF16 子图，A53 处理校正、采样、插值和 ROS 2。无需切换 C906 固件。

- `--depth-hz 5` 默认异步推理，最多一帧在途，位姿独立发布。可选 1–20 Hz，实际频率取决于场景和负载。0 表示每帧同步等待，可能降低 VIO 频率。CSV 的 `depth_stamp_ns` 对应已完成深度的原始采集时间，0 表示该行没有结果。异步推理时这可能早于同一行 VIO 的 `ros_ns`。`match_ms` 是一次网络前向耗时。
- 可用 `--model FILE` 指定同一输入输出格式的模型。模型缺失或错误会启动失败。重复画面、单路纯色、无效视差或投影越界会输出 0。弱纹理、反光、遮挡和近处视野不重叠仍可能产生错误距离。模型没有输出可靠的置信度，不能把有值视为可信，也不能把无值视为可通行。
- 无其他程序使用 TPU 时，在板端安装目录执行 `./bin/us3net_test plane.yaml us3net.cvimodel` 验证合成平面。合成标定仅用于测试。

联合模式与普通 VIO 共用默认配置，120 个特征、240 个种子、5 个关键帧、窗口 4，FAST 从第 0 层开始，阈值 10。目标频率为 20 Hz，轨迹精度仍待验证。见[板测记录](VALIDATION.md)。

## English

The A53 runs VIO on the original stereo pair and IMU. US³Net compares learned features of both rectified views and predicts disparity. It uses the Linux TPU for BF16 inference and the A53 for sampling and interpolation. This mode requires no C906 firmware change and runs no classical block matcher. The model’s left input is the positive-disparity reference determined by calibration. The output uses rectified focal length times metric baseline divided by predicted disparity.

The default `--depth-hz 5` schedules one asynchronous inference at a time. Rates 1–20 are targets. Zero waits for depth on every VIO frame. In the CSV, use `depth_stamp_ns` to join completed results to their original pose. Zero means no result on this row. Duplicate or constant inputs are rejected. Occlusion and low texture can still yield plausible but incorrect distances. Check synthetic planes on the board with `./bin/us3net_test plane.yaml us3net.cvimodel`.

[Export the model](#model) or point `TIDESENSE_US3NET_MODEL` at the compiled BF16 file. Stop other camera and IMU users first.

The A53 publishes directly over native ROS 2 (Cyclone DDS). With ROS 2 Humble and the TPU SDK installed, build from the repository root.

```sh
scripts/schurvins/build.sh
scripts/vio-depth/build.sh
```

Extract `tidesense-vio-depth-a53.tar` under `/mnt/data` on the board. Keep the device calibration and run on the board.

```sh
/mnt/data/tidesense-vio-depth/run.sh
```

Use the same USB network and `ROS_DOMAIN_ID` (default 0). Check timestamp matches on the host.

```sh
source /opt/ros/humble/setup.bash
python3 scripts/vio-depth/receive.py --seconds 30 --require-tracking --output /tmp/joint-result
```

- `/tidesense/pose` gives the body pose in `odom`. It is published only during valid tracking.
- `/tidesense/tracking` carries an unstamped best-effort Bool. It reports false during initialization, after leaving tracking, or when the current pose is missing. Depth and camera info continue. As with standalone VIO, an `Insufficient` quality rating during `Tracking` suppresses the pose only if you set `SCHUR_HEALTH_GATE=1`.

- `/tidesense/depth/image_raw` contains 320×200 `16UC1` depth in millimeters. Zero means invalid.

- `/tidesense/depth/camera_info` provides rectified intrinsics. Combining poses and depth requires the extrinsic transform between the body and `depth_optical_frame`.

Joint and standalone VIO share the same defaults with 120 features, 240 seeds, 5 keyframes, a window of 4 and FAST starting at level 0 with threshold 10. The target rate is 20 Hz. Trajectory accuracy is still unverified. See [board tests](VALIDATION.md).

<a id="model"></a>

## 模型导出 / Model export

构建默认读取 `install/us3net-experiment/us3net_cv181x_bf16.cvimodel`。权重和模型未放入 Git。使用可信的 [US3Net](https://github.com/g830319ag/US3Net) 源码目录，含 `models/US3Net.py` 和 `US3Net_kitti_training.cpt`。导出脚本校验两份文件的 SHA256，再对比原模型和导出模型的 FP32 结果。发布镜像前需确认上游权重的使用和分发许可。

Use a trusted upstream checkout at `6dde99b0c039faf767273d17d44192bdb1129263` with the KITTI checkpoint. Weights are external. Check redistribution rights before sharing a built image. Tested with Python 3.10, PyTorch 1.13.1+cpu, NumPy 1.24.3, ONNX 1.17.0, ONNX Runtime 1.23.2 and TPU-MLIR 1.30.2. Run these commands from the SDK root in that environment. Use a separate output directory and set `TIDESENSE_US3NET_MODEL` if you already have an experiment you want to keep.

```sh
mkdir -p install/us3net-experiment
(
  set -e
  cd install/us3net-experiment
  python ../../scripts/vio-depth/export_us3net.py /path/to/US3Net
  model_transform.py --model_name us3net --model_def us3net.onnx \
    --input_shapes '[[1,3,208,320],[1,3,208,320]]' --test_input inputs.npz \
    --test_result onnx_outputs.npz --mlir us3net.mlir
  model_deploy.py --mlir us3net.mlir --quantize BF16 --chip cv181x \
    --test_input inputs.npz --test_reference onnx_outputs.npz \
    --model us3net_cv181x_bf16.cvimodel
)
```
