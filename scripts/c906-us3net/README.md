# C906 加速 US³Net

此扩展在 SG2002 上输出 320×200 的双目深度图。每对有效图像由 A53 降采样，C906 做双目校正，A53 编码网络输入。Linux TPU 执行 BF16 模型的 8 个 TPU 子图，FreeRTOS C906 执行 5 次双线性插值和 2 次双线性网格采样，再将视差换算成毫米。相机、VIO、模型调度和 ROS 2 发布仍在 A53 上运行。

## 启用

1. 按[固件说明](FIRMWARE.md)构建并装载 US³Net 固件，保留 Linux TPU 驱动。请勿同时运行独占 TPU 的传统 C906 匹配固件。
2. 按[深度模块说明](../schurvins/modules/README.md)编译和部署主程序。构建主机需要 GNU patch。构建过程在临时目录给两份 CPU 算子源码加上转发入口，只链接到目标程序，不修改 cviruntime 仓库或 SDK 静态库。
3. 在板上通过 `/mnt/data/c906-reload/us3net-switch.sh enable` 装载固件后，`run.sh` 会在本次启动期间默认启用 C906。若已手工装载该固件，按下例显式开启。设为 `TIDESENSE_C906_US3NET=0` 可让 A53 执行上述 C906 任务，TPU 仍执行网络子图。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
TIDESENSE_C906_US3NET=1 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

在另一个终端运行 `./run.sh --depth-ctl start 15` 启用深度。可用 `./run.sh --depth-ctl start 20` 改变目标频率，`./run.sh --depth-ctl stop` 停止深度。卸载选项由 VIO 进程读取。重载固件前须停止所有正在使用邮箱的任务。

首次握手成功会输出 `US3Net C906 mailbox ready`。该行的 `image_io=1` 表示固件声明支持图像处理。等一对有纹理、左右不同的图像处理完成后，在板上运行 `./run.sh --depth-ctl status` 检查当前会话的实际执行状态。

| 状态字段 | 含义 |
| --- | --- |
| `c906=1` | 已在 C906 成功执行插值或采样，且会话仍可用。 |
| `image_io=1` | 已在 C906 完成双目校正和视差转毫米。 |
| `tdma=1` | Linux TPU 驱动已成功搬运张量，TDMA 仍可用。 |

旧版 US³Net 固件可继续执行 7 个网络算子，校正和深度换算自动留在 A53。旧固件默认关闭 TDMA，正常状态为 `c906=1 image_io=0 tdma=0`。支持图像处理的固件默认启用 TDMA。可在启动 VIO 时用 `TIDESENSE_US3NET_TDMA=0` 关闭搬运加速，或用 `TIDESENSE_US3NET_TDMA=1` 显式开启。该选项仅在 C906 握手成功后生效。

关闭深度时日志报告各算子的调用次数、C906 累计时间和已完成的 TDMA 复制次数。纯色或左右相同的图像会被输入检查拦截。

## 验证

在 SDK 根目录构建独立模型测试，复制 `install/c906-us3net/us3_bench` 和 `scripts/c906-us3net/check-board.sh` 到板端同一目录。

```sh
scripts/c906-us3net/host-bench.sh
scripts/c906-us3net/test-host.sh --qemu
```

`test-host.sh` 在主机模拟会话重启、超时、迟到应答、缓冲区隔离、缓存同步失败、TDMA 中断及序号异常，并与参考算法逐点比较网络输入和深度换算。若未安装 QEMU，去掉 `--qemu` 可跳过 AArch64 NEON 路径复测。

停止其他 TPU 用户后，在已加载 US³Net 固件的板上执行。输出目录须是新目录。

```sh
sh check-board.sh /mnt/data/schurvins-gcc11-native-dds/us3net.cvimodel /tmp/us3-results
```

脚本分别测量两条路径的模型前向耗时与 CPU 时间，使用同一合成双目输入，预热一次后计时 30 次。它检查 C906 实际完成的 155 次插值和 62 次采样，并比较整张 320×208 FP32 视差图。该测试不计采集、VIO、模型外预处理及 ROS 通信时间。将结果取回主机后也可逐点分析误差。

```sh
python3 scripts/c906-us3net/compare.py us3-results/a53.f32 us3-results/c906.f32
```

### 从双目原图到毫米深度

按[深度模块说明](../schurvins/modules/README.md)完成支持深度的构建后，在 SDK 根目录用 Bash 单独构建板测程序。它不随 VIO 安装包发布。

```bash
sdk=$PWD
source scripts/depth/native-build.sh
core=install/schurvins-gcc11-static/core-native-dds
cmake --build "$core" --target us3net_consistency -j4
```

将 `$core/modules/us3net_consistency` 复制到板上可执行目录。加载 US³Net 固件，停止其他 TPU 和邮箱用户，然后使用本机标定与已部署的模型运行。

```sh
pkg=/mnt/data/schurvins-gcc11-native-dds
./us3net_consistency "$pkg/schurvins.yaml" "$pkg/us3net.cvimodel"
```

程序在同一线程中依次运行 A53、C906、A53、C906 四组测试，每组都使用 TPU，并在切换前释放模型和卸载会话。每组包含 14 对 640×400 合成原图，覆盖纹理平移、固定种子噪声、高反差边界、重复帧和空白帧。首次 A53 输出作为基准，其余每组逐像素比较 896000 个毫米深度值（含无效像素）。每组都检查实际卸载状态，空白或重复输入必须在前向前被拦截。所有检查通过时输出 `US3Net consistency PASS`。该测试用于验证计算一致性，无法据此推断真实场景的测距精度。

每组预热一次，仅对执行网络前向的样本统计 `US3Net::compute` 平均耗时、调用线程 CPU 时间和降采样、校正、编码、网络前向、深度换算五段 CPU 时间，单位为毫秒。新版固件的 C906 组应报告 `offload=1 image_io=1 tdma=1`。可在运行命令前加 `TIDESENSE_US3NET_TDMA=0`，单独比较搬运方式对耗时的影响。

## 内存与容错

A53 在 `/dev/cvi-rtos-cmdqu` 上排他加锁，为推理线程分配一块 2 MiB 缓存 ION 缓冲区。张量区域沿用旧版 ABI 1 的布局，额外空间存放校正表、有效掩码、深度换算表和临时数据。C906 只访问该缓冲区。主机检查 ABI、完成序号和返回值后才使用输出。网络算子仅支持指定形状和 `align_corners`，其他输入沿用原算子。

大于等于 32 KiB、紧密排列且按 64 字节缓存行对齐的 ION 张量可由 Linux TPU 驱动在模型内存和共享缓冲区之间同步复制。小张量沿用 A53 复制。TDMA 等待被信号中断时继续等待同一序号，提交或完成失败时关闭本次会话的 TDMA 并恢复 A53 复制，C906 仍可继续计算。

握手失败、邮箱超时或共享缓冲区缓存同步失败时，该会话改用 A53。正常停止模块后释放缓冲区和锁。若停止时仍有未确认命令，程序会保留这块 ION 及锁至进程退出，避免 C906 仍在访问时复用或释放。请停止应用，检查固件状态并按固件说明恢复后再试。
