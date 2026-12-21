[English](#english)

# C906 独占 IVE 实验

测试灰度直方图和 ST 候选响应图。先构建 SDK，再在根目录编译配套固件和探针。

```sh
C906_OUT="$PWD/install/openvins-c906-frontend/ive-c906/tools" \
C906_FRONT_IVE_HIST=ON C906_FRONT_IVE_ST=ON C906_LK_DUAL_BATCH=ON \
scripts/c906/build.sh --frontend-probe
python3 scripts/vio-compare/probes/c906-ive/build_probe.py
```

将 `tools/`、`ive-probe.a53` 和 [with-tpu.sh](../../openvins/with-tpu.sh) 复制到板端独立目录。保留原 `tools/cvirtos-reload-base.bin` 以便恢复。

输入为无文件头的 640×480 U8 灰度图。先单独运行 Linux 参考，再由包装脚本接管 IVE 和 TPU。期间停止其他使用者。

```sh
./ive-probe.a53 st-linux 640 480 fpv-1000.raw 1 0 reference.bin
C906_TOOLS_DIR="$PWD/tools" OPENVINS_TPU_FRONTEND=1 OPENVINS_TPU_IVE=1 \
  ./with-tpu.sh ./ive-probe.a53 st 640 480 fpv-1000.raw 20 0 reference.bin
```

ST 输出仍需软件选点。[验证](VALIDATION.md) · [OpenVINS 集成](../../openvins/README-frontend.md)

## English

Test grayscale histograms and ST corner response maps. Build the SDK first, then compile the matching firmware and probe from the SDK root.

```sh
C906_OUT="$PWD/install/openvins-c906-frontend/ive-c906/tools" \
C906_FRONT_IVE_HIST=ON C906_FRONT_IVE_ST=ON C906_LK_DUAL_BATCH=ON \
scripts/c906/build.sh --frontend-probe
python3 scripts/vio-compare/probes/c906-ive/build_probe.py
```

Copy `tools/`, `ive-probe.a53` and [with-tpu.sh](../../openvins/with-tpu.sh) into a separate board directory. Keep the original `tools/cvirtos-reload-base.bin` for recovery.

Supply a headerless 640×480 U8 image. Run the Linux reference outside the wrapper. Stop other IVE and TPU users before the wrapper takes exclusive control.

```sh
./ive-probe.a53 st-linux 640 480 fpv-1000.raw 1 0 reference.bin
C906_TOOLS_DIR="$PWD/tools" OPENVINS_TPU_FRONTEND=1 OPENVINS_TPU_IVE=1 \
  ./with-tpu.sh ./ive-probe.a53 st 640 480 fpv-1000.raw 20 0 reference.bin
```

ST output still requires software point selection. [Validation](VALIDATION.md) · [OpenVINS integration](../../openvins/README-frontend.md#english)
