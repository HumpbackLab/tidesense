[English](#english)

# tide_cam

TideSense 的相机采集库，提供统一的 C 接口，输出 `mono8` 灰度图。以下构建命令在 SDK 根目录运行。

## 构建 SG2002

双目 OV9281 默认由 IMU 触发，约 20 Hz，分辨率 640×400。也支持 640×480 中央裁剪和 1280×800 全分辨率。

```sh
tide_cam/build.sh
```

将 `install/tide_cam/bin/tide_cam_capture` 部署到板端，分别测试硬件同步和自由运行。

```sh
./tide_cam_capture --frames 100
./tide_cam_capture --free-run --fps 30 --frames 100
```

高速主从同步需要开启 FSIN 输入事件，并以 `tidesense_fe_only=1` 加载 `cv181x_vi.ko`。支持 640×480 @ 180 fps 和 640×400 @ 210 fps。

## 构建 CV610

TideSense Nano 使用单颗 OV9281，默认 1280×800、60 fps 自由运行，也支持 640×400。

```sh
source scripts/nano/env.sh
bash "$TIDESENSE_SDK/scripts/nano/setup.sh"
bash "$TIDESENSE_SDK/scripts/nano/build.sh" sdk
bash "$TIDESENSE_SDK/tide_cam/build.sh"
```

将 `Hi3516CV610/output/tidesense_nano/tide_cam/usr/` 中所需文件部署到 Nano 的 `/usr/`，在板端测试。

```sh
tide_cam_capture --free-run --frames 100
```

## 接入应用

CMake 链接 `tide_cam::tide_cam`，包含 [tide_cam.h](include/tide_cam.h)。

1. 用 `tide_cam_config_init` 初始化配置，或用 `tide_cam_config_init_free_run` 指定自由运行。硬件触发时保持 `fps={0,0}`。

2. 用 `tide_cam_open` 打开相机，循环调用 `tide_cam_acquire` 取帧。图像默认保持安装方向，`inverted_cameras` 可按相机 ID 选择旋转 180°。

3. 所有消费者读完后调用 `tide_cam_release`。释放后帧数据失效。归还所有帧再调用 `tide_cam_close`。

## 主机测试

以下命令用模拟相机验证接口。实机测试见[验证记录](VALIDATION.md)。

```sh
cmake -S tide_cam -B /tmp/tide-cam-host \
  -DTIDE_CAM_BACKEND=TEST -DTIDE_CAM_BUILD_TESTS=ON
cmake --build /tmp/tide-cam-host
ctest --test-dir /tmp/tide-cam-host --output-on-failure
```

## English

The TideSense camera library exposes a common C API for `mono8` grayscale capture. Run build commands from the SDK root.

### Build for SG2002

The two OV9281 cameras default to IMU-triggered capture at about 20 Hz and 640×400. A 640×480 center crop and full 1280×800 capture are also available.

```sh
tide_cam/build.sh
```

Deploy `install/tide_cam/bin/tide_cam_capture` to the board. Test hardware sync and free running separately.

```sh
./tide_cam_capture --frames 100
./tide_cam_capture --free-run --fps 30 --frames 100
```

High-speed sensor sync requires FSIN input events and `cv181x_vi.ko` loaded with `tidesense_fe_only=1`. Supported modes are 640×480 at 180 fps and 640×400 at 210 fps.

### Build for CV610

TideSense Nano uses one OV9281. It defaults to 1280×800 at 60 fps in free-running mode and also supports 640×400.

```sh
source scripts/nano/env.sh
bash "$TIDESENSE_SDK/scripts/nano/setup.sh"
bash "$TIDESENSE_SDK/scripts/nano/build.sh" sdk
bash "$TIDESENSE_SDK/tide_cam/build.sh"
```

Deploy the required files from `Hi3516CV610/output/tidesense_nano/tide_cam/usr/` to `/usr/` on the Nano and test on the board.

```sh
tide_cam_capture --free-run --frames 100
```

### Application integration

Link `tide_cam::tide_cam` in CMake and include [tide_cam.h](include/tide_cam.h).

1. Initialize with `tide_cam_config_init` or use `tide_cam_config_init_free_run` for free running. Keep `fps={0,0}` for hardware triggers.

2. Open with `tide_cam_open` and call `tide_cam_acquire` in a loop. Images keep their original orientation by default. Set the corresponding camera ID bits in `inverted_cameras` to rotate images by 180°.

3. Call `tide_cam_release` once all readers finish. Frame data becomes invalid on release. Return all frames before calling `tide_cam_close`.

### Host tests

These tests exercise the API with simulated cameras. See [validation](VALIDATION.md) for board tests.

```sh
cmake -S tide_cam -B /tmp/tide-cam-host \
  -DTIDE_CAM_BACKEND=TEST -DTIDE_CAM_BUILD_TESTS=ON
cmake --build /tmp/tide-cam-host
ctest --test-dir /tmp/tide-cam-host --output-on-failure
```
