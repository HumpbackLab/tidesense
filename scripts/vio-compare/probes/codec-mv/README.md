[English](#english)

# H.264 运动向量辅助 LK

电脑端对照实验，用运动向量预测 LK 初值，保留原灰度图、完整金字塔和 FP64 后端。准备 FP64 基线、静态 OpenCV、GCC 11、FFmpeg 开发库和 NumPy。

在 SDK 根目录运行，汇总结果见 `install/openvins-codec-mv/aggregate.json`。

```sh
python3 scripts/vio-compare/probes/codec-mv/prepare.py
python3 scripts/vio-compare/probes/codec-mv/build.py

python3 scripts/vio-compare/probes/codec-mv/run.py --caps 1000 --repeat 3
/usr/bin/python3 -S scripts/vio-compare/probes/codec-mv/summarize.py
```

主机结果不能证明板端加速。[板端向量](DEVICE.md) · [浅层 LK](SHALLOW.md) · [验证](VALIDATION.md)

## English

This host experiment seeds LK with H.264 motion vectors while retaining the original images, full pyramid and FP64 backend. Prepare the FP64 baseline, static OpenCV, GCC 11, FFmpeg development libraries and NumPy.

Run from the SDK root. Read the summary in `install/openvins-codec-mv/aggregate.json`.

```sh
python3 scripts/vio-compare/probes/codec-mv/prepare.py
python3 scripts/vio-compare/probes/codec-mv/build.py

python3 scripts/vio-compare/probes/codec-mv/run.py --caps 1000 --repeat 3
/usr/bin/python3 -S scripts/vio-compare/probes/codec-mv/summarize.py
```

Host results do not establish a board speedup. [Device vectors](DEVICE.md) · [Shallow LK](SHALLOW.md) · [Validation](VALIDATION.md)
