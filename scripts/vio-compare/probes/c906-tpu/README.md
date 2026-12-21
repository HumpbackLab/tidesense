[English](#english)

# C906 直接访问 TPU

在 SDK 根目录运行 `scripts/c906/build.sh --tpu-probe`。按[重载说明](../../../c906/README.md)部署 `install/c906-reload/` 的工具、模块与固件。

板端停止相机、推理和邮箱任务。TPU 由 C906 独占。

```sh
cd /mnt/data/c906-reload
./c906-reload load ./cvirtos-reload-tpu.bin
/sbin/rmmod cv181x_tpu
/sbin/insmod ./c906_tpu_bridge.ko
./c906-tpu-host read
./c906-tpu-host copy 100 5
./c906-tpu-host affine 100 5
```

测试完成后恢复驱动和固件。

```sh
/sbin/rmmod c906_tpu_bridge
/sbin/insmod /mnt/system/ko/cv181x_tpu.ko
./c906-reload load ./cvirtos-reload-base.bin
```

[实测](VALIDATION.md) · [LK 原型](README-LK.md)

## English

Run `scripts/c906/build.sh --tpu-probe` from the SDK root. Follow the [reload guide](../../../c906/README.md#english) to deploy tools, modules and firmware from `install/c906-reload/`.

Stop camera, inference and mailbox users on the board. C906 needs exclusive TPU access.

```sh
cd /mnt/data/c906-reload
./c906-reload load ./cvirtos-reload-tpu.bin
/sbin/rmmod cv181x_tpu
/sbin/insmod ./c906_tpu_bridge.ko
./c906-tpu-host read
./c906-tpu-host copy 100 5
./c906-tpu-host affine 100 5
```

Restore the driver and firmware after testing.

```sh
/sbin/rmmod c906_tpu_bridge
/sbin/insmod /mnt/system/ko/cv181x_tpu.ko
./c906-reload load ./cvirtos-reload-base.bin
```

[Measurements](VALIDATION.md) · [LK prototype](README-LK.md#english)
