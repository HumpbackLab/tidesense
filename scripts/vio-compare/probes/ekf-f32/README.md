[English](#english)

# OpenVINS EKF 混合精度

仅对 EKF 的 `P Hᵀ` 乘法比较逐块双精度、打包双精度和打包单精度。状态与协方差仍用双精度。

在 SDK 根目录显式启用实验。

```sh
OPENVINS_EKF_MA_EXPERIMENT=1 scripts/vio-compare/build.sh openvins
```

将同一程序和输入部署到 A53。实验构建默认 `packed_float`，对照时显式选择模式。

```sh
OPENVINS_EKF_MA_MODE=original ./run_record config.yaml record_dir original.csv 0
OPENVINS_EKF_MA_MODE=packed_double ./run_record config.yaml record_dir double.csv 0
OPENVINS_EKF_MA_MODE=packed_float ./run_record config.yaml record_dir float.csv 0
```

`OPENVINS_EKF_MA_PROBE=1` 记录矩阵尺寸与耗时。[结果](VALIDATION.md)

## English

Compare blockwise double, packed double and packed float for the EKF `P Hᵀ` product. State and covariance storage remain double precision.

Enable the experiment from the SDK root.

```sh
OPENVINS_EKF_MA_EXPERIMENT=1 scripts/vio-compare/build.sh openvins
```

Deploy the program and inputs to A53. The experimental build defaults to `packed_float`. Select modes explicitly for comparison.

```sh
OPENVINS_EKF_MA_MODE=original ./run_record config.yaml record_dir original.csv 0
OPENVINS_EKF_MA_MODE=packed_double ./run_record config.yaml record_dir double.csv 0
OPENVINS_EKF_MA_MODE=packed_float ./run_record config.yaml record_dir float.csv 0
```

Set `OPENVINS_EKF_MA_PROBE=1` to log matrix sizes and timing. [Results](VALIDATION.md)
