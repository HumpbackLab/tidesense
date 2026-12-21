[English](#english)

# TPU 整数视差实验

这个独立实验测试 15×15 SAD 和 WTA，只输出整数视差，不含 StereoBM 的亚像素和过滤步骤。

准备 A53 OpenCV、all64 和 TPU 静态库后，在 SDK 根目录运行 `scripts/depth/tpu-match/build.sh`。把 `install/depth-tpu-match/tpu_sad_probe` 复制到板端运行。

```sh
./tpu_sad_probe --width 640 --height 400 --disparities 64 \
  --case plane --runs 10 --csv plane.csv
```

将 CSV 取回电脑，用 `python3 scripts/depth/tpu-match/analyze.py RESULTS_DIR` 汇总。[实图测试](VALIDATION.md)

## English

This standalone TPU probe tests 15×15 SAD and winner-takes-all selection. It computes integer disparity without StereoBM subpixel refinement or filtering.

With A53 OpenCV, all64 and TPU static libraries ready, run `scripts/depth/tpu-match/build.sh` from the SDK root. Copy `install/depth-tpu-match/tpu_sad_probe` to the board and run it there.

```sh
./tpu_sad_probe --width 640 --height 400 --disparities 64 \
  --case plane --runs 10 --csv plane.csv
```

Copy the CSV files back to the host and summarize them with `python3 scripts/depth/tpu-match/analyze.py RESULTS_DIR`. [Real-image tests](VALIDATION.md)
