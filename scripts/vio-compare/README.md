[English](#english)

# VIO 对比工具

在 SDK 根目录用 `scripts/schurvins/build.sh` 准备静态依赖，确认 Ceres 和 Boost 已构建，再同步[锁定的源码](sources.lock)并选择目标。

```sh
scripts/vio-compare/sync.sh
scripts/vio-compare/build.sh openvins
```

`openvins`、`mono` 和 `fusion` 构建 A53 回放程序，`ov-schurvins-host` 用于[电脑端对照](ov-schurvins/README.md)。比较时使用相同的录制、标定和图像方向。

[实时运行](openvins/README-live.md) · [离线回放](openvins/README.md) · [实验探针](probes/) · [结果](VALIDATION.md)

## English

Run `scripts/schurvins/build.sh` from the SDK root to prepare static dependencies. Build Ceres and Boost, then sync the [pinned sources](sources.lock) and choose a target.

```sh
scripts/vio-compare/sync.sh
scripts/vio-compare/build.sh openvins
```

`openvins`, `mono` and `fusion` build A53 replay programs. Use `ov-schurvins-host` for the [host comparison](ov-schurvins/README.md#english). Keep the recording, calibration and image orientation identical across runs.

[Live VIO](openvins/README-live.md#english) · [Offline replay](openvins/README.md#english) · [Probes](probes/) · [Results](VALIDATION.md)
