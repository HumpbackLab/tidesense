[English](#english)

# ov_SchurVINS 主机对照

用同一录制和标定比较 OpenVINS 与 `UpdaterSchurVINS`。从 SDK 根目录执行，可将 `all` 换为 `uzh`、`tum` 或 `tidesense`。

```sh
scripts/vio-compare/build.sh ov-schurvins-host
scripts/vio-compare/ov-schurvins/run-host.sh all
python3 scripts/vio-compare/ov-schurvins/evaluate.py
```

Schur 更新要求 `GLOBAL_3D`。脚本在配置副本中关闭 FEJ、相机内外参在线标定。基线也要使用同一副本。[结果与诊断](VALIDATION.md)

## English

Compare OpenVINS and `UpdaterSchurVINS` using the same recording and calibration. Run from the SDK root. Replace `all` with `uzh`, `tum` or `tidesense` for one dataset.

```sh
scripts/vio-compare/build.sh ov-schurvins-host
scripts/vio-compare/ov-schurvins/run-host.sh all
python3 scripts/vio-compare/ov-schurvins/evaluate.py
```

The Schur update requires `GLOBAL_3D`. The runner disables FEJ and online camera calibration in a configuration copy. Use that same copy for the baseline. [Results and diagnostics](VALIDATION.md)
