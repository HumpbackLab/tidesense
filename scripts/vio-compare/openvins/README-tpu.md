[English](#english)

# OpenVINS LK 卸载

A53 构建灰度金字塔并运行 FP64 后端，C906 和 TPU 执行 LK。准备 SDK、[实时配置](README-live.md)和 [C906 重载](../../c906/README.md)后，从 SDK 根目录配套构建。

```sh
scripts/c906/build.sh --lk-probe
python3 scripts/vio-compare/openvins/build_tpu.py --arch a53
python3 scripts/vio-compare/openvins/build_live.py \
  --core-build install/openvins-c906-tpu/build-a53 \
  --output install/openvins-c906-tpu/live/bin/openvins_live --ros-backend native-dds
```

安装 `openvins_live.stripped` 为 `live/bin/openvins_live`。停止其他相机和 TPU 用户，在板端独占运行。

```sh
cd /mnt/data/openvins-c906-tpu/live
OPENVINS_ROS=0 ./with-tpu.sh ./run-live.sh \
  config/estimator_config.yaml /mnt/data/sensor_cfg.ini auto pose.csv 0
```

默认前瞻一帧，在 20 Hz 下增加约 50 ms 延迟。设 `OPENVINS_TPU_PIPELINE=0` 可关闭前瞻。[完整前端](README-frontend.md) · [性能验证](VALIDATION.md)

## English

A53 builds grayscale pyramids and runs the FP64 backend. C906 and TPU handle LK. Prepare the SDK, [live configuration](README-live.md#english) and [C906 reload](../../c906/README.md#english), then build the matching pair from the SDK root.

```sh
scripts/c906/build.sh --lk-probe
python3 scripts/vio-compare/openvins/build_tpu.py --arch a53
python3 scripts/vio-compare/openvins/build_live.py \
  --core-build install/openvins-c906-tpu/build-a53 \
  --output install/openvins-c906-tpu/live/bin/openvins_live --ros-backend native-dds
```

Install `openvins_live.stripped` as `live/bin/openvins_live`. Stop all other camera and TPU users before running on the board.

```sh
cd /mnt/data/openvins-c906-tpu/live
OPENVINS_ROS=0 ./with-tpu.sh ./run-live.sh \
  config/estimator_config.yaml /mnt/data/sensor_cfg.ini auto pose.csv 0
```

One frame of lookahead adds about 50 ms at 20 Hz. Set `OPENVINS_TPU_PIPELINE=0` to disable it. [Full frontend](README-frontend.md#english) · [Performance](VALIDATION.md)
