[English](#english)

# A53 CPU 热点采样

先构建 [SchurVINS](../README.md)，确认板端有 perf 和 SSH 访问权限。在 `/mnt/data/schur-profile/` 放入 `calib.yaml`、`stereo.csv`，图像路径使用板端绝对路径，IMU 路径见 [record-ram.sh](record-ram.sh)。

在 SDK 根目录串行运行，避免其他负载。同配置结果会被覆盖。

```sh
./scripts/schurvins/profile/build.sh align
./scripts/schurvins/profile/record-ram.sh align
./scripts/schurvins/profile/decode.sh align
```

`align` 开启四项优化，`all` 关闭 align2D，`base` 全关。保留同次链接的未剥离 ELF 以解析符号。[热点分析](HOTSPOTS-ALIGN2D.md) · [验证](VALIDATION.md)

## English

Build [SchurVINS](../README.md#english) and verify perf and SSH access on the board. Put `calib.yaml` and `stereo.csv` in `/mnt/data/schur-profile/`. Use absolute board paths for images and check [record-ram.sh](record-ram.sh) for the IMU path.

Run serially from the SDK root on an idle board. Existing results for the same configuration will be overwritten.

```sh
./scripts/schurvins/profile/build.sh align
./scripts/schurvins/profile/record-ram.sh align
./scripts/schurvins/profile/decode.sh align
```

`align` enables all four optimizations, `all` omits align2D and `base` disables all four. Keep the matching unstripped ELF for symbol resolution. [Hotspots](HOTSPOTS-ALIGN2D.md) · [Validation](VALIDATION.md)
