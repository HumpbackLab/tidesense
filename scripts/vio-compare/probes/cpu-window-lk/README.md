[English](#english)

# A53 小批量窗口 LK

测试 A53 处理 16 或 32 个时序 LK 点的成本。复用五级金字塔，计时包含窗口 Scharr 和 LK，排除原图预处理。

在 SDK 根目录先做主机自测，再交叉编译。

```sh
python3 scripts/vio-compare/probes/cpu-window-lk/build.py --arch host
install/openvins-c906-frontend/cpu-window-lk/window_lk-host --selftest
python3 scripts/vio-compare/probes/cpu-window-lk/build.py --arch a53
```

板端对照需要独占 TPU。此测试只评估耗时，混合分流后的 VIO 精度需另测。[部署与结果](VALIDATION.md)

## English

Measure the A53 cost of temporal LK for batches of 16 or 32 points. Timing includes window Scharr and LK on existing five-level pyramids, excluding image preprocessing.

From the SDK root, run the host self-test before cross-compiling.

```sh
python3 scripts/vio-compare/probes/cpu-window-lk/build.py --arch host
install/openvins-c906-frontend/cpu-window-lk/window_lk-host --selftest
python3 scripts/vio-compare/probes/cpu-window-lk/build.py --arch a53
```

Board comparisons require exclusive TPU access. This benchmark measures time. A mixed CPU/TPU schedule needs separate VIO accuracy tests. [Deployment and results](VALIDATION.md)
