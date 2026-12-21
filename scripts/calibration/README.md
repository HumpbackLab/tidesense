[English](#english)

# TideSense 双目与 IMU 标定

按 100% 打印 [A4 AprilGrid](tidesense-aprilgrid-a4-6x4-32mm.pdf)，核对 100 mm 尺标，使用[配套参数](tidesense-aprilgrid-a4-6x4-32mm.yaml)。焦距、分辨率、裁剪和图像方向应与实际运行一致。

在板端停止预览和其他采集程序，录到新目录。首尾静止几秒，中间沿各轴平移、转动，让两路相机都能看到清晰的标签。

```sh
cd /mnt/data/tidesense-dataset
./run.sh --output /mnt/data/calib-motion --seconds 120
```

在电脑的 SDK 根目录按[录制器说明](../dataset/README.md)安装导出依赖，取回录制并保留原始时间戳。

```sh
mkdir -p cali
scp -O -r root@192.168.123.99:/mnt/data/calib-motion cali/
.venv-dataset/bin/python scripts/dataset/export.py \
  cali/calib-motion cali/calib-export --time-offset-ns 0 --bag
```

用实测采样率和噪声填写 [IMU 模板](sc7u22-imu.yaml.example)，保存为 `cali/sc7u22-imu.yaml`。以下示例使用鱼眼镜头，普通广角改用 `--lens wide`。

```sh
scripts/calibration/kalibr/build.sh
scripts/calibration/kalibr.sh cali/calib-export/dataset.bag \
  --lens fisheye --output cali/cameras
scripts/calibration/kalibr.sh cali/calib-export/dataset.bag \
  --imu-cam --cam cali/cameras/stereo-camchain.yaml \
  --imu cali/sc7u22-imu.yaml --output cali/imucam
scripts/calibration/kalibr.sh --export-schurvins cali/imucam
```

检查角点覆盖、残差与时间偏移，再部署 `cali/imucam/schurvins.yaml`。保持 `delay_imu_cam: 0`，避免重复补偿。[Kalibr 选项](kalibr/README.md) · [验证记录](VALIDATION.md)

## English

Print the [A4 AprilGrid](tidesense-aprilgrid-a4-6x4-32mm.pdf) at 100%, verify the 100 mm scale and use the [matching target file](tidesense-aprilgrid-a4-6x4-32mm.yaml). Match the focus, resolution, crop and image orientation used at runtime.

Stop preview and other capture processes on the board. Record to a new directory. Hold still at both ends of the recording. In between, translate and rotate along all axes while keeping the tags sharp in both cameras.

```sh
cd /mnt/data/tidesense-dataset
./run.sh --output /mnt/data/calib-motion --seconds 120
```

On the host, install the [recorder export dependencies](../dataset/README.md#english). From the SDK root, download the recording and export it with the original timestamps.

```sh
mkdir -p cali
scp -O -r root@192.168.123.99:/mnt/data/calib-motion cali/
.venv-dataset/bin/python scripts/dataset/export.py \
  cali/calib-motion cali/calib-export --time-offset-ns 0 --bag
```

Fill in the [IMU template](sc7u22-imu.yaml.example) with measured sample rate and noise values. Save it as `cali/sc7u22-imu.yaml`. This example uses fisheye lenses. For wide-angle lenses use `--lens wide`.

```sh
scripts/calibration/kalibr/build.sh
scripts/calibration/kalibr.sh cali/calib-export/dataset.bag \
  --lens fisheye --output cali/cameras
scripts/calibration/kalibr.sh cali/calib-export/dataset.bag \
  --imu-cam --cam cali/cameras/stereo-camchain.yaml \
  --imu cali/sc7u22-imu.yaml --output cali/imucam
scripts/calibration/kalibr.sh --export-schurvins cali/imucam
```

Check corner coverage, residuals and time offsets before deploying `cali/imucam/schurvins.yaml`. Keep `delay_imu_cam: 0` to avoid applying the offset twice. [Kalibr options](kalibr/README.md#english) · [Validation](VALIDATION.md)
