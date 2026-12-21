[English](#english)

# C906 固件在线重载

在 SDK 根目录完成整板构建后运行 `scripts/c906/build.sh`，将 `install/c906-reload/` 的工具、模块和固件复制到板端 `/mnt/data/c906-reload/`。

**首次启用**需备份原 FIP，仅替换 `BLCP_2ND` 并重启。仅适用于非 fast-image 布局（`0x8ff40000`，768 KiB）和带 `TS_C906_RELOAD_V1` 的兼容平坦二进制固件。

停止相机、推理和其他邮箱任务。在板端确认 `status` 返回 `echo=0 reload=1` 后再执行 `load`。

```sh
cd /mnt/data/c906-reload
[ -e /dev/c906-loader ] || /sbin/insmod ./c906_loader.ko
./c906-reload status
./c906-reload load ./cvirtos-reload-base.bin
./c906-reload status
```

`result=0 phase=3` 表示成功。重载仅在本次开机有效。失败时不要强制卸载模块，重启整板，必要时恢复原 `fip.bin`。[验证与恢复](VALIDATION.md)

## English

After building the board SDK, run `scripts/c906/build.sh` from the SDK root. Copy the tools, module and firmware from `install/c906-reload/` to `/mnt/data/c906-reload/` on the board.

**First use** requires backing up the original FIP, replacing only `BLCP_2ND` and rebooting. Use a compatible flat binary marked `TS_C906_RELOAD_V1` with the non-fast-image layout (`0x8ff40000`, 768 KiB).

Stop the camera, inference and other mailbox users. On the board, check that `status` reports `echo=0 reload=1` before running `load`.

```sh
cd /mnt/data/c906-reload
[ -e /dev/c906-loader ] || /sbin/insmod ./c906_loader.ko
./c906-reload status
./c906-reload load ./cvirtos-reload-base.bin
./c906-reload status
```

Success is `result=0 phase=3`. A reboot reloads the boot FIP. If reloading fails, never force-unload the module. Reboot the board and restore the original `fip.bin` if needed. [Validation and recovery](VALIDATION.md)
