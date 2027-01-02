[English](#english)

# OpenVINS 像素前端卸载

C906 和 TPU 负责均衡、金字塔、角点检测与 LK，A53 保留 RANSAC 和 FP64 后端。支持 640×400 或 640×480 mono8，每目最多 120 点，关闭 CLAHE。

在 SDK 根目录配套构建固件与应用。先准备 [C906 重载](../../c906/README.md)和[实时配置](README-live.md)。

```sh
C906_FRONT_FASTMEM=ON C906_LK_DUAL_BATCH=ON scripts/c906/build.sh --frontend-probe
python3 scripts/vio-compare/openvins/build_tpu.py --frontend --early-pipeline --sparse-nms --lazy-mask --latest-intrinsics --lk-batch 16 --lk-roi-cache --lk-dual --qr7 --arch a53 --jobs 4
python3 scripts/vio-compare/openvins/build_live.py \
  --core-build install/openvins-c906-tpu/build-a53 \
  --output install/openvins-c906-frontend/live/bin/openvins_live --ros-backend native-dds
```

部署后停止其他相机和 TPU 程序，再在板端运行。`run-front.sh` 独占 TPU，正常退出恢复固件和驱动。

```sh
cd /mnt/data/openvins-c906-front/live
OPENVINS_ROS=0 ./run-front.sh \
  config/estimator_config.yaml /mnt/data/sensor_cfg.ini auto pose-front.csv 0
```

使用 `OPENVINS_TPU_PIPELINE=0` 关闭前瞻。对照原 CPU 路径可直接运行 `run-live.sh`。[IVE 实验](../probes/c906-ive/README.md) · [结果](VALIDATION.md)

## English

C906 and TPU handle equalization, pyramids, corner detection and LK. A53 retains RANSAC and the FP64 backend. Use 640×400 or 640×480 mono8 images with up to 120 points per camera and CLAHE disabled.

Prepare [C906 reload](../../c906/README.md#english) and the [live configuration](README-live.md#english). Build matching firmware and applications from the SDK root.

```sh
C906_FRONT_FASTMEM=ON C906_LK_DUAL_BATCH=ON scripts/c906/build.sh --frontend-probe
python3 scripts/vio-compare/openvins/build_tpu.py --frontend --early-pipeline --sparse-nms --lazy-mask --latest-intrinsics --lk-batch 16 --lk-roi-cache --lk-dual --qr7 --arch a53 --jobs 4
python3 scripts/vio-compare/openvins/build_live.py \
  --core-build install/openvins-c906-tpu/build-a53 \
  --output install/openvins-c906-frontend/live/bin/openvins_live --ros-backend native-dds
```

After deployment stop other camera and TPU users. On the board, `run-front.sh` takes exclusive control of the TPU and restores the firmware and driver on normal exit.

```sh
cd /mnt/data/openvins-c906-front/live
OPENVINS_ROS=0 ./run-front.sh \
  config/estimator_config.yaml /mnt/data/sensor_cfg.ini auto pose-front.csv 0
```

Set `OPENVINS_TPU_PIPELINE=0` to disable lookahead. Run `run-live.sh` directly for the CPU baseline. [IVE tests](../probes/c906-ive/README.md#english) · [Results](VALIDATION.md)
