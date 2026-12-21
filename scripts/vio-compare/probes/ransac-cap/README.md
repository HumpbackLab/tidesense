[English](#english)

# RANSAC 迭代上限

OpenVINS 默认沿用 OpenCV 的 1000 次上限。以下命令将单目时域和双目匹配的上限降至 200 次，保持置信度 0.999 和几何阈值不变。

```sh
OPENVINS_RANSAC_CAP_200=ON scripts/vio-compare/build.sh openvins
```

设为 `OFF` 并重新编译可恢复默认值。见[验证记录](VALIDATION.md)。

## English

OpenVINS uses the OpenCV default of 1,000 RANSAC iterations. This build caps temporal and stereo matching at 200 iterations while keeping the confidence at 0.999 and the same geometric threshold.

```sh
OPENVINS_RANSAC_CAP_200=ON scripts/vio-compare/build.sh openvins
```

Rebuild with `OFF` to restore the default. See [validation](VALIDATION.md).
