[English](#english)

# SchurVINS FPV 诊断

用 UZH-FPV 和 TideSense 数据排查视觉观测、IMU 积分和后端数值问题。已有主机依赖时，在 SDK 根目录构建并检查当前核心。

```sh
scripts/vio-compare/probes/fpv-diagnosis/build_host.sh SchurVINS install/schur-host
install/schur-host/schurvins_imu_intrinsics_test
install/schur-host/schurvins_stereo_registration_test
install/schur-host/schurvins_midpoint_pixel_test scripts/schurvins/synthetic.yaml
```

历史补丁和噪声参数仅用于复现。[诊断记录](VALIDATION.md) · [常规运行](../../../schurvins/README.md)

## English

Use UZH-FPV and TideSense data to diagnose visual observations, IMU integration and backend numerics. With host dependencies installed, build and check the current core from the SDK root.

```sh
scripts/vio-compare/probes/fpv-diagnosis/build_host.sh SchurVINS install/schur-host
install/schur-host/schurvins_imu_intrinsics_test
install/schur-host/schurvins_stereo_registration_test
install/schur-host/schurvins_midpoint_pixel_test scripts/schurvins/synthetic.yaml
```

Historical patches and noise settings are for reproduction only. [Diagnostics](VALIDATION.md) · [Normal operation](../../../schurvins/README.md#english)
