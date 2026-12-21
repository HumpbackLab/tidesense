[English](#english)

# TideSense 数据集录制

`build_all` 预装 `tidesense_record`，也可在 SDK 根目录运行 `scripts/dataset/build.sh`。默认录制 640×400 无损双目图像与同步 IMU，长时间录制建议保持此尺寸。

板端先停止其他采集程序，使用新目录。按 Ctrl+C 停止，等待写盘完成。

```sh
cd /mnt/data/tidesense-dataset
./run.sh --output /mnt/data/dataset-001
```

确认出现 `COMPLETE` 后将整个目录复制到电脑的 SDK 根目录。`INCOMPLETE` 表示录制未完成。

```sh
python3 -m venv .venv-dataset
.venv-dataset/bin/pip install PyYAML numpy zstandard rosbags==0.9.23
.venv-dataset/bin/python scripts/dataset/export.py dataset-001 dataset-export --bag
```

导出器校验数据并生成 EuRoC 目录和 ROS 1 `dataset.bag`。图像时间为 VI 到达时间。用于[标定](../calibration/README.md)时加 `--time-offset-ns 0`，回放时使用本机标定。[验证记录](VALIDATION.md)

## English

`build_all` installs `tidesense_record`. To build separately, run `scripts/dataset/build.sh` from the SDK root. The default 640×400 mode records lossless stereo images and synchronized IMU data and is recommended for long sessions.

Stop other capture processes on the board. Use a new output directory. Press Ctrl+C to stop and wait for writes to finish.

```sh
cd /mnt/data/tidesense-dataset
./run.sh --output /mnt/data/dataset-001
```

Once `COMPLETE` appears, copy the entire directory to the SDK root on the host. `INCOMPLETE` marks an unfinished recording.

```sh
python3 -m venv .venv-dataset
.venv-dataset/bin/pip install PyYAML numpy zstandard rosbags==0.9.23
.venv-dataset/bin/python scripts/dataset/export.py dataset-001 dataset-export --bag
```

The exporter checks the data and writes a EuRoC directory and ROS 1 `dataset.bag`. Image timestamps record VI arrival. Add `--time-offset-ns 0` for [calibration](../calibration/README.md#english) and use device-specific calibration for replay. [Validation](VALIDATION.md)
