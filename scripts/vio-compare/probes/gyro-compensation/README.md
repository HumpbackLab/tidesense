[English](#english)

# OpenVINS 陀螺仪补偿

比较关闭补偿（`off`）、用旋转预测 LK 初值（`initial`）和重映射前帧（`warp`）。只改变时序 LK 输入，保持 FP64 后端和 RANSAC 坐标不变。

准备脚本所需的 FP64 基线、标定和回放数据。在 SDK 根目录运行，工作目录必须尚不存在。

```sh
python3 scripts/vio-compare/probes/gyro-compensation/build.py \
  --work install/openvins-gyro-compensation
python3 scripts/vio-compare/probes/gyro-compensation/run_experiment.py \
  --work install/openvins-gyro-compensation
```

比较耗时时计入积分、投影、重映射和金字塔构建。[验证记录](VALIDATION.md)

## English

Compare no compensation (`off`), gyro-based LK initialization (`initial`) and previous-frame remapping (`warp`). Only temporal LK inputs change. The FP64 backend and RANSAC coordinates stay fixed.

Prepare the FP64 baseline, calibration and replay data expected by the scripts. Run from the SDK root with a new work directory.

```sh
python3 scripts/vio-compare/probes/gyro-compensation/build.py \
  --work install/openvins-gyro-compensation
python3 scripts/vio-compare/probes/gyro-compensation/run_experiment.py \
  --work install/openvins-gyro-compensation
```

Include integration, projection, remapping and pyramid construction in timing comparisons. [Validation](VALIDATION.md)
