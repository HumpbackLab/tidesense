[English](#english)

# LK 失败点过滤

OpenVINS 默认在 RANSAC 前剔除跟踪失败或坐标非有限的点。有效匹配少于 10 个时，拒绝本组全部匹配。

要关闭过滤，需重新构建。

```sh
OPENVINS_LK_FILTER_VALID=OFF scripts/vio-compare/build.sh openvins
```

见[过滤补丁](../../patches/openvins-lk-filter.patch)和[验证记录](VALIDATION.md)。

## English

OpenVINS filters out failed tracks and non-finite coordinates before RANSAC by default. If fewer than 10 matches remain, it rejects the entire set.

Rebuild to disable filtering.

```sh
OPENVINS_LK_FILTER_VALID=OFF scripts/vio-compare/build.sh openvins
```

See the [filter patch](../../patches/openvins-lk-filter.patch) and [validation](VALIDATION.md).
