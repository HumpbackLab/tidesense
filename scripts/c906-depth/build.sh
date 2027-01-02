#!/usr/bin/env bash
set -euo pipefail
sdk=$(cd "$(dirname "$0")/../.." && pwd)
out="$sdk/install/c906-depth"
mkdir -p "$out"
export C906_OUT="$out"
# Both images are needed so the board can switch back after each run.
"$sdk/scripts/c906/build.sh"
"$sdk/scripts/c906/build.sh" --depth
# Keep camera helpers for the legacy comparison isolated from production VIO.
"$sdk/scripts/schurvins/build-camera.sh"
mkdir -p "$out/bin"
cp "$sdk/install/soc_sg2002_tidesense_arm64_sd/schurvins-gcc11-static/bin/"{schurvins_camera,fsin.sh} "$out/bin/"
cp "$sdk/scripts/schurvins/prepare-imu.sh" "$out/bin/"
cp "$sdk/build/boards/cv181x/sg2002_tidesense_arm64_sd/sensor_cfg.ini" "$out/"
source "$sdk/scripts/depth/native-build.sh"
opts=(-DSCHUR_OPT_WARP_TAIL2=ON)
for opt in HALFSAMPLE ZMSSD FAST10 ALIGN2D ALIGN2D_HESSIAN WARP_AFFINE; do
    opts+=("-DSCHUR_OPT_${opt}_NEON=ON")
done
cmake -S "$sdk/scripts/vio-depth" -B "$out/native-build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$native/toolchain.cmake" -DCMAKE_SKIP_RPATH=ON \
    -DCMAKE_PREFIX_PATH="$sdk/install/schurvins-gcc11-static/stage" \
    -DSCHUR_STATIC=ON -DC906_DEPTH=ON "${opts[@]}"
cmake --build "$out/native-build" --target c906_depth_test tidesense_vio_depth -j"${JOBS:-4}"
strip="$sdk/host-tools/gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-strip"
for file in c906_depth_test tidesense_vio_depth; do
    "$strip" --strip-unneeded -o "$out/$file" "$out/native-build/$file"
done
package_depth_runtime "$out" "$out/tidesense_vio_depth"
printf 'MODE=c906-depth\nROS_BACKEND=native-dds\n' > "$out/BUILD-INFO"
cp "$sdk/scripts/c906-depth/"{run.sh,plane.yaml,README.md,VALIDATION.md} "$out/"
tar -C "$sdk/install" -cf "$sdk/install/c906-depth.tar" \
    c906-depth/{bin,sensor_cfg.ini,BUILD-INFO,README.md,VALIDATION.md,lib,licenses/native-dds,native-env.sh,run.sh,plane.yaml,c906-reload,c906_loader.ko,c906_tpu_bridge.ko,cvirtos-reload-base.bin,cvirtos-reload-depth.bin,c906_depth_test,tidesense_vio_depth}
echo "$sdk/install/c906-depth.tar"
