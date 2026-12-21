[English](#english)

# SC7U22 SPI 测试

在 SDK 根目录运行 `make -C scripts/sc7u22`，把 `run.sh` 和 `sc7u22_test` 放入板端 `/mnt/data/sc7u22-test/`。内核需启用 spidev。

停止其他 IMU 程序，保持设备静止。脚本查找 SPI2 并绑定 spidev，下面以 1 MHz 测试 10 秒。

```sh
cd /mnt/data/sc7u22-test
./run.sh 10 1000000
```

输出为芯片坐标系下的加速度（g）与角速度（°/s）。`captured_rate` 是软件取样率，不能代替传感器 ODR。[验证与限制](VALIDATION.md)

## English

Run `make -C scripts/sc7u22` from the SDK root. Copy `run.sh` and `sc7u22_test` to `/mnt/data/sc7u22-test/` on a board with spidev enabled.

Stop other IMU users and hold the device still. The script locates SPI2 and binds spidev. This test runs for 10 seconds at 1 MHz.

```sh
cd /mnt/data/sc7u22-test
./run.sh 10 1000000
```

The test reports acceleration (g) and angular rate (°/s) in sensor axes. `captured_rate` measures software throughput, not sensor ODR. [Validation and limits](VALIDATION.md)
