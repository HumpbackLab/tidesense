[English](#english)

# A53 双目深度基准测试

用单线程 OpenCV StereoBM 测量 CPU 深度计算耗时。主机使用 640×400 原图的 Kalibr 等距模型标定文件生成校正映射，右图无需手动旋转。

```sh
bash scripts/vio-compare/probes/stereo-bm/build.sh
python3 scripts/vio-compare/probes/stereo-bm/prepare.py stereo-camchain.yaml install/stereo-bm-a53
```

将 `stereo_bm`、`maps-*.bin`、`maps.json` 和 `run-board.sh` 复制到板端同一目录。在该目录运行以下命令，参数二为双目 PGM 数据目录。

```sh
sh run-board.sh "$PWD" /mnt/data/openvins-imu-bench-20261012-084638/input
```

深度 PNG 以校正后的右相机为参考，单位为毫米，0 表示无效。见[测试结果](results/)和[复测说明](VALIDATION.md)。

## English

Benchmark CPU depth processing with single-threaded OpenCV StereoBM. On the host, generate maps from the Kalibr equidistant calibration for raw 640×400 images. The maps account for the right camera’s rotation.

```sh
bash scripts/vio-compare/probes/stereo-bm/build.sh
python3 scripts/vio-compare/probes/stereo-bm/prepare.py stereo-camchain.yaml install/stereo-bm-a53
```

Copy `stereo_bm`, `maps-*.bin`, `maps.json` and `run-board.sh` to one directory on the board. Run the following there, passing the stereo PGM directory as the second argument.

```sh
sh run-board.sh "$PWD" /mnt/data/openvins-imu-bench-20261012-084638/input
```

Depth PNGs use the rectified right camera as the reference. Values are in millimeters, with zero indicating invalid depth. See [results](results/) and [validation](VALIDATION.md).
