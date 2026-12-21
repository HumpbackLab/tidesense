[English](#english)

# FAST 与 XFeat 匹配对比

在装有 PyTorch 和 OpenCV 的主机上运行。将 `--replay` 指向已导出的回放数据，输出 JSON 记录匹配数量和耗时。

```sh
git clone https://github.com/verlab/accelerated_features.git /tmp/tidesense-xfeat
git -C /tmp/tidesense-xfeat checkout e92685f57f8318b18725c5c8c0bd28c7fe188d9a
python3 scripts/vio-compare/probes/xfeat-fast/compare.py \
  --replay install/dataset-analysis-20260924-174756/replay \
  --xfeat /tmp/tidesense-xfeat --out install/xfeat-fast.json \
  --pairs-per-class 20 --threshold 0.70
```

在 SG2002 的实验构建中，用 `OPENVINS_XFEAT_MODEL` 指定 TPU 模型。完整回放中 XFeat 未优于默认 KLT。见[模型导出与轨迹评估](VALIDATION.md)。

## English

Run on a host with PyTorch and OpenCV. Point `--replay` at an exported dataset. The JSON output records match counts and timings.

```sh
git clone https://github.com/verlab/accelerated_features.git /tmp/tidesense-xfeat
git -C /tmp/tidesense-xfeat checkout e92685f57f8318b18725c5c8c0bd28c7fe188d9a
python3 scripts/vio-compare/probes/xfeat-fast/compare.py \
  --replay install/dataset-analysis-20260924-174756/replay \
  --xfeat /tmp/tidesense-xfeat --out install/xfeat-fast.json \
  --pairs-per-class 20 --threshold 0.70
```

In the experimental SG2002 build, set `OPENVINS_XFEAT_MODEL` to the TPU model path. XFeat did not improve on the default KLT in full replay tests. See [model export and trajectory evaluation](VALIDATION.md).
