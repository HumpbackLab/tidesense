[English](#english)

# TideSense OpenVINS

板端部署见[实时模式](README-live.md)。先用 [make_live_config.py](make_live_config.py) 转换本机标定。CPU、[LK 卸载](README-tpu.md)和[完整前端](README-frontend.md)使用独立构建。

## 离线回放

在目标平台编译 [run_record.cpp](run_record.cpp)，A53 二进制不能在 x86 上直接运行。最后的 `0` 表示处理全部帧。

```sh
run_record estimator_config.yaml /path/to/dataset trajectory.csv 0
```

数据集包含 `stereo.csv`、`imu.csv` 和相对路径的 8 位 PGM 图像（640×400 或 640×480）。纳秒时间戳同源递增，IMU 覆盖全部图像。默认右图旋转 180°。只比较 `trajectory.csv` 中初始化成功后的位姿。

## English

For board deployment, see [live mode](README-live.md#english). Convert the board calibration with [make_live_config.py](make_live_config.py). CPU, [LK offload](README-tpu.md#english) and [full frontend](README-frontend.md#english) use separate builds.

### Offline replay

Build [run_record.cpp](run_record.cpp) for the target platform. An A53 binary cannot run directly on x86. The final `0` processes all frames.

```sh
run_record estimator_config.yaml /path/to/dataset trajectory.csv 0
```

Supply `stereo.csv`, `imu.csv` and relative paths to 8-bit PGM images (640×400 or 640×480). Use increasing nanosecond timestamps on one clock with IMU coverage across all images. The right image rotates 180° by default. Compare only initialized poses in `trajectory.csv`.
