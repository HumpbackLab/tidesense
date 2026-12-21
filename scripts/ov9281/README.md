[English](#english)

# OV9281 双目测试

左相机 `0x10`、2 lane，右相机 `0x60`、1 lane。默认 640×400，测试配置见板端 `/mnt/data/sensor_cfg.ini`。更换尺寸或裁剪后需匹配标定。

在 SDK 根目录构建并上传工具。

```sh
scripts/ov9281/build.sh
ssh root@192.168.123.99 'mkdir -p /mnt/data/ov9281-update'
scp -O install/ov9281-test/capture install/ov9281-test/mode_check \
  install/ov9281-test/fsin.sh root@192.168.123.99:/mnt/data/ov9281-update/
```

在板端停止其他相机程序后测试。`mode_check` 只检查驱动回调，`capture` 才实际采图。

```sh
mkdir -p /tmp/ov9281-test
cd /tmp/ov9281-test
/mnt/data/ov9281-update/mode_check
/mnt/data/ov9281-update/capture /mnt/data/sensor_cfg.ini --fsin-test
```

FSIN 引脚由内核独占。手动触发时先 `prepare`，初始化双目后 `start 20`，关相机前 `stop`。[采集接口](../../tide_cam/README.md) · [模式验证](VALIDATION.md)

## English

The left camera uses `0x10` and two lanes. The right uses `0x60` and one lane. The default is 640×400. See `/mnt/data/sensor_cfg.ini` on the board and match calibration to the selected size and crop.

Build and upload the tools from the SDK root.

```sh
scripts/ov9281/build.sh
ssh root@192.168.123.99 'mkdir -p /mnt/data/ov9281-update'
scp -O install/ov9281-test/capture install/ov9281-test/mode_check \
  install/ov9281-test/fsin.sh root@192.168.123.99:/mnt/data/ov9281-update/
```

Stop other camera programs on the board. `mode_check` checks driver callbacks. Use `capture` to acquire images.

```sh
mkdir -p /tmp/ov9281-test
cd /tmp/ov9281-test
/mnt/data/ov9281-update/mode_check
/mnt/data/ov9281-update/capture /mnt/data/sensor_cfg.ini --fsin-test
```

The kernel owns the FSIN pin. With `fsin.sh`, run `prepare` before camera initialization, `start 20` after it, and `stop` before shutdown. [Capture API](../../tide_cam/README.md#english) · [Mode tests](VALIDATION.md)
