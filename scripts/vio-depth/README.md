[English](#english)

# VIO 与 US³Net 双目 AI 深度

SchurVINS 的实时 `--vio` 进程向[深度模块](../schurvins/modules/README.md)提供同步双目、原始时间戳和对应的视觉位姿。VIO 使用原始图像与 IMU。开关深度不会重启相机或重置 VIO。原生 ROS 2 版 SD 镜像内置这个模块，默认关闭。单独构建时，准备好[模型](#model)、TPU SDK 和 ROS 2 依赖后在 SDK 根目录执行以下命令。

```sh
SCHUR_BUILD_DEPTH=ON scripts/schurvins/build.sh
```

原来的 `scripts/vio-depth/build.sh` 也生成同一份 `schurvins-gcc11-native-dds-a53.tar`。部署到板端 `/mnt/data` 后保留本机标定。需要 C906 时，先按[固件说明](../c906-us3net/FIRMWARE.md)在线加载，保持 Linux TPU 驱动运行。然后用 TideConfigurator 打开 ROS 2、启动 VIO 和深度，或在板上运行以下命令。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
SCHUR_PREDICTION=0 SCHUR_DEPTH=1 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

在另一个终端用 `./run.sh --depth-ctl start 20` 设置目标频率，`status` 查看完成频率和实际卸载状态，`stop` 关闭深度。默认目标频率为 15 Hz，固件切换脚本启用 C906 后为 20 Hz。详见[实测结果](VALIDATION.md)。

电脑端使用相同的 USB 网络与 `ROS_DOMAIN_ID`，默认域为 0。以下命令测量接收频率并按采集时间戳精确配对。使用高频 IMU 预测位姿时加 `--predicted`，单独统计位姿频率。

```sh
source /opt/ros/humble/setup.bash
python3 scripts/vio-depth/receive.py --seconds 30 --require-tracking --require-hz 15
```

- `/tidesense/pose` 是 `odom` 下的机体位姿。仅跟踪有效时发布。
- `/tidesense/tracking` 为尽力传输的 `std_msgs/Bool`。初始化、退出跟踪或缺少同帧位姿时发送 false，深度和内参继续发布。此消息没有时间戳，不参与配对。在 `Tracking` 阶段，`Insufficient` 默认不影响位姿发布。与普通 VIO 一样，可显式设置 `SCHUR_HEALTH_GATE=1` 过滤低质量帧。

- `/tidesense/depth/image_raw` 是 320×200 的 `16UC1` 毫米深度图，0 表示无效。

- `/tidesense/depth/camera_info` 提供校正后的内参。融合位姿时需使用机体到 `depth_optical_frame` 的外参。

### 双目 AI 深度

双目深度只运行 US³Net，不调用传统 SAD、SGM 或近距 StereoBM。模型含 12,102 个参数，使用 KITTI 权重。它在网络内部比较左右图特征并预测像素视差。VIO 仍使用原始双目和 IMU。深度线程处理 320×200 校正图，将正视差参考图送入 `left`（这台板为物理右相机），另一幅送入 `right`。两路灰度复制为三通道，按 ImageNet 均值和标准差归一化后在顶部补 8 行零。输出裁去这 8 行，按 `深度毫米 = 校正焦距像素 × 基线毫米 / 视差像素` 转换。Linux TPU 运行 8 个 BF16 子图，C906 可接管双目校正、5 次插值、2 次采样及视差到毫米的转换。Linux TPU 的 TDMA 负责大张量搬运。A53 保留降采样、输入编码、调度及原生 ROS 2 发布。未启用或无法使用 C906 时，A53 执行相应的计算。

重复或纯色输入、无效视差和投影越界会得到 0。弱纹理、反光、遮挡和近处视野不重叠仍可能产生错误距离。模型没有输出置信度。不要把非零深度直接当作可靠距离，也不要把无效区域当作可通行空间。

## English

Native ROS 2 SchurVINS includes optional stereo depth. Build with `SCHUR_BUILD_DEPTH=ON` after [exporting the model](#model) or setting `TIDESENSE_US3NET_MODEL`. Deploy the single native DDS package with device calibration. See [module controls](../schurvins/modules/README.md#english) for runtime enable, stop and rate changes. The existing VIO process owns the camera, IMU and pose publication. A bounded worker queue drops stale inputs under load.

The Linux TPU runs the BF16 network. An optional [C906 firmware](../c906-us3net/FIRMWARE.md) handles stereo rectification, five interpolation and two grid sampling operators, and conversion from disparity to millimeters. Large tensors are transferred by the Linux TPU driver using TDMA. Without the firmware, the A53 executes these operators. US³Net estimates disparity from rectified stereo features. Depth in millimeters is rectified focal length in pixels times baseline in millimeters divided by disparity. The network has no confidence output. Zero means unknown. Occlusion and weak texture may still produce erroneous nonzero distances.

The receiver above checks the 320×200 `16UC1` image, rectified camera info and visual pose by exact acquisition stamp. Pass `--predicted` to check high-rate IMU poses separately. See [board results](VALIDATION.md).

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
