[English](#english)

# OpenVINS 后端精度对比

常规部署保留 FP64。混合精度和全 FP32 在部分强运动序列中出现过负协方差，须检查数值异常和完整回放率。

准备 Boost、OpenCV、Ceres 和鱼眼回放适配器，在 SDK 根目录构建。电脑端对照可将 `a53` 换为 `host`。

```sh
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp64
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 mixed
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp32
```

各版本使用相同输入。只比较完整运行的耗时，失败单独记录。[精度与故障](VALIDATION.md) · [热点](PERF.md)

## English

Keep FP64 for regular deployment. Mixed precision and full FP32 have produced negative covariance during rapid motion. Check numerical failures and replay completion.

Prepare Boost, OpenCV, Ceres and the fisheye replay adapter. Build from the SDK root. Replace `a53` with `host` for a desktop comparison.

```sh
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp64
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 mixed
scripts/vio-compare/probes/backend-f32/build_variant.sh a53 fp32
```

Use identical inputs. Compare timings only for complete runs and report failures separately. [Accuracy and failures](VALIDATION.md) · [Profiling](PERF.md)
