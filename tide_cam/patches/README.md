# SG2002 前端 RAW 队列修复

`sg2002-raw-queue-rearm.patch` 作用于完整 TideSense SDK 中的 `osdrv`，基于
HumpbackLab/osdrv 的 `93d9d25d97a48e78a78340cd7ef80edf18c3a1b3`。它仅在
`tidesense_fe_only` 的连续 RAW 路径启用：空闲的前端在缓冲归还后重新尝试启动，
并在空队列检查与缓冲归还并发时再次检查。正常 ISP 路径保持原有行为。

完整 SDK 已完成内核和 `osdrv` 构建后，可以在隔离副本中应用补丁并编译模块：

```sh
bash scripts/uvc/build-vi-rearm.sh
```

产物默认位于 `install/tidesense-vi-rearm/cv181x_vi.ko`；脚本不修改原始 `osdrv`。
模块必须与目标设备正在运行的内核及其依赖模块匹配。

运行时可从 `/sys/module/cv181x_vi/parameters/` 读取 `tidesense_starved_left`、
`tidesense_starved_right`、`tidesense_rearm_attempts_left` 和
`tidesense_rearm_attempts_right`。前两项统计前端检查时的空队列，后两项统计
归还缓冲时观察到前端空闲并尝试重新启动的次数；它们不是精确丢帧数，重载模块后归零。
实际图像缺口仍需结合 IIO 事件和帧输出计数分析。
