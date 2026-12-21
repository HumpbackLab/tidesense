[English](#english)

# C906 与 TPU 的 LK 原型

A53 提交一次金字塔和初值，C906 驱动 TPU 完成多层 LK。需先准备[在线重载](../../../c906/README.md)、OpenCV、Eigen 和 [A53 FP32 构建](../backend-f32/README.md)的链接清单。

在 SDK 根目录运行 `scripts/c906/build.sh --lk-probe`。将 `install/c906-reload/` 的配套程序、桥接模块和固件复制到板端。停止相机、VIO 和推理程序，确保 TPU 独占。

```sh
cd /mnt/data/c906-reload
[ -e /dev/c906-loader ] || /sbin/insmod ./c906_loader.ko
./c906-reload load ./cvirtos-reload-tpu-lk.bin
/sbin/rmmod cv181x_tpu
/sbin/insmod ./c906_tpu_bridge.ko
./c906-tpu-lk synthetic 150 3 synthetic.csv
```

测试后恢复 Linux 驱动和原固件。

```sh
/sbin/rmmod c906_tpu_bridge
/sbin/insmod /mnt/system/ko/cv181x_tpu.ko
./c906-reload load ./cvirtos-reload-base.bin
```

[性能与精度](VALIDATION.md) · [OpenVINS 集成](../../openvins/README-tpu.md)

## English

A53 submits pyramids and initial estimates once. C906 drives TPU iterations across LK levels. Prepare [online reload](../../../c906/README.md#english), OpenCV, Eigen and the link manifest from the [A53 FP32 build](../backend-f32/README.md#english).

Run `scripts/c906/build.sh --lk-probe` from the SDK root. Copy the matching program, bridge and firmware from `install/c906-reload/` to the board. Stop the camera, VIO and inference programs for exclusive TPU access.

```sh
cd /mnt/data/c906-reload
[ -e /dev/c906-loader ] || /sbin/insmod ./c906_loader.ko
./c906-reload load ./cvirtos-reload-tpu-lk.bin
/sbin/rmmod cv181x_tpu
/sbin/insmod ./c906_tpu_bridge.ko
./c906-tpu-lk synthetic 150 3 synthetic.csv
```

Restore the Linux driver and base firmware after testing.

```sh
/sbin/rmmod c906_tpu_bridge
/sbin/insmod /mnt/system/ko/cv181x_tpu.ko
./c906-reload load ./cvirtos-reload-base.bin
```

[Performance and accuracy](VALIDATION.md) · [OpenVINS integration](../../openvins/README-tpu.md#english)
