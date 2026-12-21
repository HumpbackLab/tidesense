[English](#english)

# IMU 辅助 LK 与协方差计时

这是 A53 回放实验。先用 [sync.sh](../../sync.sh) 准备独立源码，按实际工作目录调整路径。

```sh
cd install/vio-compare-20260924-121320/openvins/open_vins
git apply ../../../../scripts/vio-compare/probes/imu-lk-cov/openvins-core.patch
cd ..
patch -p1 < ../../../scripts/vio-compare/probes/imu-lk-cov/run_record.patch
cmake --build build-a53 --target run_record -j4
```

板端回放时，设置 `OPENVINS_IMU_LK=1` 用陀螺仪旋转估计 LK 初值，取消该变量即可跑基准。`OPENVINS_LK_PROBE` 和 `OPENVINS_COV_PROBE` 分别记录匹配与协方差耗时。见[验证记录](VALIDATION.md)。

## English

This A53 replay experiment uses a separate checkout prepared with [sync.sh](../../sync.sh). Adjust the working directory as needed.

```sh
cd install/vio-compare-20260924-121320/openvins/open_vins
git apply ../../../../scripts/vio-compare/probes/imu-lk-cov/openvins-core.patch
cd ..
patch -p1 < ../../../scripts/vio-compare/probes/imu-lk-cov/run_record.patch
cmake --build build-a53 --target run_record -j4
```

On the board, set `OPENVINS_IMU_LK=1` to initialize LK with gyro rotation. Unset it for the baseline. Use `OPENVINS_LK_PROBE` and `OPENVINS_COV_PROBE` to time matching and covariance operations. See [validation](VALIDATION.md).
