# C906 加速 US³Net

此扩展适用于 SG2002 双目 320×200 BF16 模型。Linux TPU 执行网络的 8 个 TPU 子图，FreeRTOS C906 执行 5 次双线性插值和 2 次双线性网格采样。A53 保留相机、VIO、深度预处理、模型调度、视差到毫米转换和 ROS 2 发布。

## 启用

1. 按[固件说明](FIRMWARE.md)构建并装载 US³Net 固件，保留 Linux TPU 驱动。请勿同时运行独占 TPU 的传统 C906 匹配固件。
2. 按[深度模块说明](../schurvins/modules/README.md)编译和部署主程序。构建主机需要 GNU patch。构建过程在临时目录给两份 CPU 算子源码加上转发入口，只链接到目标程序，不修改 cviruntime 仓库或 SDK 静态库。
3. 在板上通过 `/mnt/data/c906-reload/us3net-switch.sh enable` 装载固件后，`run.sh` 会在本次启动期间默认启用 C906。若已手工装载该固件，按下例显式开启。设为 `TIDESENSE_C906_US3NET=0` 可强制使用 A53。

```sh
cd /mnt/data/schurvins-gcc11-native-dds
TIDESENSE_C906_US3NET=1 SCHUR_PREDICTION=0 ./run.sh --vio schurvins.yaml auto /mnt/data/poses.csv 0
```

在另一个终端运行 `./run.sh --depth-ctl start 15` 启用深度。可用 `./run.sh --depth-ctl start 20` 改变目标频率，`./run.sh --depth-ctl stop` 停止深度。卸载选项由 VIO 进程读取。重载固件前须停止所有正在使用邮箱的任务。

首次前向握手成功会输出 `US3Net C906 mailbox ready`。随后 `./run.sh --depth-ctl status` 中 `c906=1` 表示已至少执行过一个业务算子并且未发生回退。关闭深度时，日志报告插值、采样调用次数和 C906 累计时间。计数对应实际网络前向次数，纯色或重复输入会被输入检查拦截。

## 验证

在 SDK 根目录构建独立模型测试，复制 `install/c906-us3net/us3_bench` 和 `scripts/c906-us3net/check-board.sh` 到板端同一目录。

```sh
scripts/c906-us3net/host-bench.sh
scripts/c906-us3net/test-host.sh --qemu
```

`test-host.sh` 在主机测试会话重启、超时、迟到应答和缓冲区隔离，并与参考算法逐点比较网络输入和深度换算。若未安装 QEMU，去掉 `--qemu` 可跳过 AArch64 NEON 路径复测。

停止其他 TPU 用户后，在已加载 US³Net 固件的板上执行。输出目录须是新目录。

```sh
sh check-board.sh /mnt/data/schurvins-gcc11-native-dds/us3net.cvimodel /tmp/us3-results
```

脚本分别测量两条路径的模型前向耗时与 CPU 时间，使用同一合成双目输入，预热一次后计时 30 次。它检查 C906 实际完成的 155 次插值和 62 次采样，并比较整张 320×208 FP32 视差图。该测试不计采集、VIO、模型外预处理及 ROS 通信时间。将结果取回主机后也可逐点分析误差。

```sh
python3 scripts/c906-us3net/compare.py us3-results/a53.f32 us3-results/c906.f32
```

## 内存与容错

A53 使用每推理线程一个 1 MiB 缓存 ION 缓冲区，在 `/dev/cvi-rtos-cmdqu` 上排他加锁。首次使用先发握手。每次算子通过同一个缓冲区传入张量，检查 ABI、完成序号和返回值后才读回输出。仅支持指定形状和 `align_corners`，其他输入沿用原算子。

握手失败、邮箱超时或缓存同步错误时，该会话改用 A53。正常停止模块后释放缓冲区和锁。若停止时仍有未确认命令，程序会保留这块 ION 及锁至进程退出，避免 C906 仍在访问时复用或释放。请停止应用，检查固件状态并按固件说明恢复后再试。
