[English](#english)

# OpenVINS 实时运行

在 SG2002 上运行 FP64 双目 VIO。先[同步源码](../README.md)，在 SDK 根目录构建并转换本板的 SchurVINS 标定。

```sh
scripts/schurvins/build.sh
JOBS=2 scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp64
python3 scripts/vio-compare/openvins/build_live.py
python3 scripts/vio-compare/openvins/make_live_config.py \
  --schur /path/to/this-board-schurvins.yaml \
  --output-dir install/openvins-live-fp64/config --num-pts 150
```

不要重复旋转右图或补偿时间。把 `install/openvins-live-fp64/` 中的 `native-env.sh`、`lib/`、`licenses/`、`run-live.sh`、`config/` 和 `bin/` 复制到板端同名目录，将 `bin/openvins_live.stripped` 安装为 `bin/openvins_live`。

停止其他相机和 IMU 程序，板端执行。最后的 `0` 表示持续运行，只使用初始化后跟踪有效的位姿。

```sh
cd /mnt/data/openvins-live-fp64
OPENVINS_ROS=0 ./run-live.sh config/estimator_config.yaml \
  /mnt/data/sensor_cfg.ini auto /mnt/data/openvins-poses.csv 0
```

需要 ROS 2 时设 `OPENVINS_ROS=1`，确保主机与板端的 `ROS_DOMAIN_ID` 一致。以 best effort 订阅 `/tidesense/pose` 和 `/tidesense/tracking`。[LK 卸载](README-tpu.md) · [完整前端](README-frontend.md)

## English

Run FP64 stereo VIO on SG2002. [Sync the sources](../README.md#english), then build and convert this board’s SchurVINS calibration from the SDK root.

```sh
scripts/schurvins/build.sh
JOBS=2 scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp64
python3 scripts/vio-compare/openvins/build_live.py
python3 scripts/vio-compare/openvins/make_live_config.py \
  --schur /path/to/this-board-schurvins.yaml \
  --output-dir install/openvins-live-fp64/config --num-pts 150
```

Apply the right-image rotation and time offset only once. Copy `native-env.sh`, `lib/`, `licenses/`, `run-live.sh`, `config/` and `bin/` from `install/openvins-live-fp64/` to the board directory below. Install `bin/openvins_live.stripped` as `bin/openvins_live`.

Stop other camera and IMU users and run on the board. The final `0` runs continuously. Use poses only after initialization and while tracking is valid.

```sh
cd /mnt/data/openvins-live-fp64
OPENVINS_ROS=0 ./run-live.sh config/estimator_config.yaml \
  /mnt/data/sensor_cfg.ini auto /mnt/data/openvins-poses.csv 0
```

For native ROS 2 set `OPENVINS_ROS=1` on the board and use the same `ROS_DOMAIN_ID` on the host. Subscribe to `/tidesense/pose` and `/tidesense/tracking` with best-effort QoS. [LK offload](README-tpu.md#english) · [Full frontend](README-frontend.md#english)
