[English](#english)

# TideSense UVC

双目图像横向拼接为一路 USB MJPEG，保留 RNDIS 网络。默认 `400p40`，每目 640×400。启动前停止 VIO、录制器、深度和其他相机或 IMU 程序。

单独更新时从 SDK 根目录运行 `scripts/uvc/build.sh`，将 `tidesense-uvc-a53.tar` 解包到板端 `/mnt/data`。需配套内核和 VI 模块。

## 启动与停止

在板端执行。USB 切换时会短暂断开，重新连接后在电脑选择 MJPEG。使用完运行 `./run.sh stop` 恢复 RNDIS 和原 IMU 频率。

```sh
/etc/init.d/S21imu_priority start
cd /mnt/data/tidesense-uvc
./run.sh start 400p40
./run.sh status
```

## 双目模拟事件预览

在板端包目录运行 `./run.sh apply-profile events50`，电脑选择 1280×400、50 fps。白色表示变亮，黑色表示变暗，灰色表示无明显变化。这是帧间变化图，没有逐事件时间戳。

`events50` 支持自动曝光和灯光锁相，用 `./run.sh phase-status` 检查。普通灰度画面可用 `./run.sh apply-auto` 开启 50 fps 自动曝光，或用 `./run.sh apply-phase-ae` 同时开启灯光锁相。

## 高速双目模拟事件

`./run.sh apply-profile events210` 由右目同步左目，采用固定曝光，帧率为 210 fps，适合光照充足的快速运动场景。临时切换不改变开机设置。
使用旧固件时，请升级到包含 [RAW 队列恢复](https://github.com/HumpbackLab/osdrv/commit/786eb250b7c5b13da4abc50321d2257c10dd004e) 的完整 SG2002 镜像。单独更新 UVC 应用不会更新驱动。

## IMU 数据

保留原始 MJPEG 才能用 [decode.py](decode.py) 提取 IMU。USB 丢帧也会丢样本，请检查序号。[协议](protocol.c) · [档位验证](VALIDATION.md)

## English

TideSense combines stereo images side by side into one USB MJPEG stream and keeps RNDIS networking. The default `400p40` mode uses 640×400 per camera. Stop VIO, recording, depth and other camera or IMU users first.

For a separate update, run `scripts/uvc/build.sh` from the SDK root and extract `tidesense-uvc-a53.tar` under `/mnt/data` on the board. Use the matching kernel and VI modules.

### Start and stop

Run on the board. USB may disconnect briefly. After reconnection, select MJPEG on the host. Run `./run.sh stop` when finished to restore RNDIS-only mode and the original IMU rate.

```sh
/etc/init.d/S21imu_priority start
cd /mnt/data/tidesense-uvc
./run.sh start 400p40
./run.sh status
```

### Stereo event preview

Run `./run.sh apply-profile events50` in the package directory and select 1280×400 at 50 fps on the host. White pixels got brighter, black pixels got darker, and gray pixels changed little. The preview shows frame differences without per-event timestamps.

`events50` uses auto exposure and attempts lighting phase lock. Check `./run.sh phase-status`. For grayscale video at 50 fps, run `./run.sh apply-auto` for auto exposure or `./run.sh apply-phase-ae` to add phase locking.

### High-speed stereo events

`./run.sh apply-profile events210` uses the right sensor to synchronize both cameras at 210 fps with fixed exposure for fast motion under bright light. Temporary profile changes leave boot settings intact.
For older devices, install a full SG2002 image with [RAW queue recovery](https://github.com/HumpbackLab/osdrv/commit/786eb250b7c5b13da4abc50321d2257c10dd004e). Updating the UVC app alone leaves the driver unchanged.

### IMU samples

Keep the original MJPEG stream to extract IMU samples with [decode.py](decode.py). Check sequence numbers because USB frame drops can also lose samples. [Protocol](protocol.c) · [Profile tests](VALIDATION.md)
