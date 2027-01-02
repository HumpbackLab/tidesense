# US³Net 的 C906 算子固件

此固件仅处理 320×200 双目模型的 5 个插值和 2 个采样子图。Linux 保持对 TPU 的独占，A53 继续运行现有模型调度。无需卸载 Linux TPU 驱动或加载 `c906_tpu_bridge.ko`。

## 构建

适用于 TideSense SG2002 非 fast-image 配置，FreeRTOS 保留区从 `0x8ff40000` 开始，大小 768 KiB。先按 SDK 常规流程完成整板构建，确保当前板型的 FreeRTOS 构建目录、Linux 内核和邮箱模块符号均已生成。在 SDK 根目录执行：

```sh
scripts/c906/build.sh
scripts/c906/build.sh --us3net
scripts/c906-us3net/test-kernels.sh
```

前两步分别生成可恢复的基础固件和 US³Net 固件。将 `install/c906-reload/` 下的 `c906-reload`、`c906_loader.ko`、`cvirtos-reload-base.bin`、`cvirtos-reload-us3net.bin` 和 `us3net-switch.sh` 一起复制到板端同名目录。可通过 `C906_OUT` 指定其他输出目录。

`test-kernels.sh` 使用宿主 GCC、ASan 和 UBSan 逐值比较七种 FP32 张量，包含边缘、补零、亚像素、非有限坐标和非法请求测试。已安装 QEMU 用户态工具时可加 `--qemu`，使用 SDK 的 RV64 和 AArch64 交叉编译器复测。该测试模拟计时和缓存操作，邮箱和实际缓存一致性需通过板上模型对比验证。

## 在板上切换

首次使用先查阅[在线重载说明](../c906/README.md)检查启动固件和内核版本。停止预览、VIO、推理及其他邮箱任务后，在板端执行以下命令。

```sh
cd /mnt/data/c906-reload
./us3net-switch.sh enable
```

脚本获取相机锁，检查 Linux TPU 驱动及在线重载状态。只有 `echo=0` 且 `reload=1` 时才继续。重载成功后创建 `/run/tidesense-c906-us3net.ready`，下一次从 SchurVINS 包的 `run.sh` 启动 VIO 即可使用 C906。启用深度后等待第一帧，执行 `./run.sh --depth-ctl status` 确认 `c906=1`。每次完整前向应看到插值 5 次、采样 2 次。开关深度不需要再次重载。

恢复时先停止 VIO 和其他使用邮箱的进程，再执行 `/mnt/data/c906-reload/us3net-switch.sh restore`。重载只影响本次开机，不改 FIP。若重载失败，停止测试，重启设备恢复启动固件，避免强制卸载模块。

## 协议和计时

[shared.h](shared.h) 定义 ABI。复用 FreeRTOS 的 IP_SYSTEM 命令 0x4e 和其物理地址范围检查，编译时单独选择 CPU 算子处理入口。US³Net 固件不包含操作 TPU 寄存器的探针路径。A53 将一个 1 MiB 缓存 ION 块的物理地址交给邮箱。头、输入、网格和输出均从独立的 64 字节缓存行开始。

1. A53 填写非零序号及形状，清理输入和请求头缓存，发送命令。
2. C906 失效请求头缓存，检查魔数、ABI、序号及张量形状。合法请求才会访问张量数据。
3. C906 失效输入缓存并执行 FP32 内核，先清理输出缓存，再将状态、耗时和完成序号写入头部并清理其缓存，最后回复邮箱。
4. A53 失效头部缓存，校验完成序号和状态后才读取失效后的输出。缓存和序号校验不能省略。

插值复用源列索引、权重及相邻两行的中间结果。网格采样复用重复的纵向位置，同时计算四个通道，保持双线性插值、零填充和 A53 的乘加顺序。模型对输入上方补 8 行，张量高度为 208。其余尺寸不在此 ABI 内。

`ticks` 使用 25 MHz 时钟，包含 C906 对输入、输出张量的缓存操作。除以 25000 得到毫秒，未包含 A53 复制、邮箱往返和 TPU 计算。计算每帧均值时应把预热调用计入分母。
