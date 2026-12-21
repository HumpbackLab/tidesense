[English](#english)

# A53 LK 窗口比较

正式构建默认使用 16×15 窗口。构建时设置 `OPENVINS_LK_WINDOW_16X15=OFF` 可恢复 15×15。

以下命令构建历史混合精度实验，比较 15×15、16×15 和 16×16。

```sh
python3 scripts/vio-compare/probes/lk-window/build.py --precision mixed
python3 scripts/vio-compare/probes/lk-window/build_pairs.py
```

用 `backend-f32/prepare_configs.py` 准备配置，在板端执行 `run_a53.sh`，再用 `summarize.py` 汇总耗时和轨迹。见[实验记录](VALIDATION.md)。

## English

The standard build uses a 16×15 LK window. Set `OPENVINS_LK_WINDOW_16X15=OFF` at build time to restore 15×15.

Build the original mixed-precision experiment to compare 15×15, 16×15 and 16×16 windows.

```sh
python3 scripts/vio-compare/probes/lk-window/build.py --precision mixed
python3 scripts/vio-compare/probes/lk-window/build_pairs.py
```

Prepare configurations with `backend-f32/prepare_configs.py`, run `run_a53.sh` on the board, then use `summarize.py` to compare timings and trajectories. See the [experiment notes](VALIDATION.md).
