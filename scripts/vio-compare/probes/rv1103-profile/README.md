[English](#english)

# RV1103 上的 OpenVINS 性能分析

此实验仅适用于 RV1103 / Cortex-A7，默认使用 FP64。用 `build.sh` 构建回放程序、内核和 perf，用 `prepare-dataset.py` 转换数据。

**固件须整包更新。** Rockchip `update.img` 包含配套的内核和模块，不能作为 SD 卡裸镜像写入，也不要单独替换 boot。

板端先跑基准，确认 perf 能读取计数器后再采样。

```sh
echo performance > /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
sh /root/openvins-profile-20261025/run-board.sh baseline baseline
perf stat -e cycles,instructions -- sleep 1
sh /root/openvins-profile-20261025/run-board.sh perf perf
```

见[耗时与热点](RESULTS.md)、[RKIVE](RKIVE.md)、[轻量配置](LITE.md)、[后端](BACKEND.md)、[Schur](SCHUR.md)、[Schur FP32](SCHUR-FP32.md)及[镜像验证](VALIDATION.md)。

## English

This FP64 OpenVINS replay targets the RV1103 Cortex-A7. Use `build.sh` for the player, kernel and perf, then convert the dataset with `prepare-dataset.py`.

**Install the complete firmware package.** Rockchip `update.img` requires matching kernel and modules. Do not write it as a raw SD image or replace boot alone.

On the board, run the baseline and verify the performance counters before profiling.

```sh
echo performance > /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
sh /root/openvins-profile-20261025/run-board.sh baseline baseline
perf stat -e cycles,instructions -- sleep 1
sh /root/openvins-profile-20261025/run-board.sh perf perf
```

See [timings and hotspots](RESULTS.md), [RKIVE](RKIVE.md), [lightweight settings](LITE.md), [backend analysis](BACKEND.md), [Schur](SCHUR.md), [Schur FP32](SCHUR-FP32.md) and [image validation](VALIDATION.md).
