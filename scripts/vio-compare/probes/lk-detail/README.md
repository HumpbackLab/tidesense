[English](#english)

# LK 与 RANSAC 分项计时

在 A53 上分别测量光流、去畸变和 RANSAC。补丁已包含 IMU 辅助 LK，请从 [sync.sh](../../sync.sh) 准备的干净源码开始，按实际路径调整。

```sh
cd install/vio-compare-20260924-121320/openvins/open_vins
git apply ../../../../scripts/vio-compare/probes/lk-detail/openvins-core.patch
cd ..
patch -p1 < ../../../scripts/vio-compare/probes/lk-detail/run_record.patch
cmake --build build-a53 --target run_record -j4
```

将程序命名为 `run_record.lkdetail`，与 PGM 数据和配置一起放到板端 `/mnt/data/vio-compare/openvins`。用 `run_a53.sh` 对比五组配置，再用 `analyze.py` 汇总下载的日志和轨迹。

单独回放时设置 `OPENVINS_LK_DETAIL=1` 输出耗时和点数。见[验证记录](VALIDATION.md)。

## English

Measure optical flow, undistortion and RANSAC separately on the A53. The patches include IMU-guided LK. Start with a clean [sync.sh](../../sync.sh) checkout and adjust the path as needed.

```sh
cd install/vio-compare-20260924-121320/openvins/open_vins
git apply ../../../../scripts/vio-compare/probes/lk-detail/openvins-core.patch
cd ..
patch -p1 < ../../../scripts/vio-compare/probes/lk-detail/run_record.patch
cmake --build build-a53 --target run_record -j4
```

Deploy the binary as `run_record.lkdetail` with the PGM data and configuration in `/mnt/data/vio-compare/openvins` on the board. Run `run_a53.sh` to compare five configurations, then use `analyze.py` on the downloaded logs and trajectories.

For a single replay, set `OPENVINS_LK_DETAIL=1` to log timings and point counts. See [validation](VALIDATION.md).
