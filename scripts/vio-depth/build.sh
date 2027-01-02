#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
sdk=$(cd -- "$here/../.." && pwd)
build="$sdk/install/tidesense-vio-depth-native-build"
out="$sdk/install/soc_sg2002_tidesense_arm64_sd/tidesense-vio-depth"
stage="$sdk/install/schurvins-gcc11-static/stage"
source "$sdk/scripts/depth/native-build.sh"
model=${TIDESENSE_US3NET_MODEL:-$sdk/install/us3net-experiment/us3net_cv181x_bf16.cvimodel}
if [[ ! -s "$model" ]]; then
  echo "Missing US3Net BF16 model. Set TIDESENSE_US3NET_MODEL or see scripts/vio-depth/README.md." >&2
  exit 1
fi
opts=()
for opt in HALFSAMPLE ZMSSD FAST10 ALIGN2D ALIGN2D_HESSIAN WARP_AFFINE; do
  key="SCHUR_OPT_${opt}_NEON";opts+=("-D$key=${!key:-ON}")
done
cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$native/toolchain.cmake" -DCMAKE_SKIP_RPATH=ON \
  -DCMAKE_PREFIX_PATH="$stage" -DSCHUR_STATIC=ON -DC906_DEPTH=OFF \
  -DSCHUR_OPT_WARP_TAIL2="${SCHUR_OPT_WARP_TAIL2:-ON}" "${opts[@]}"
cmake --build "$build" --target tidesense_vio_depth us3net_test -j"${JOBS:-4}"
"$sdk/scripts/schurvins/build-camera.sh"
mkdir -p "$out/bin" "$out/licenses"
cross="$sdk/host-tools/gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
"${cross}strip" --strip-unneeded -o "$out/bin/tidesense_vio_depth" "$build/tidesense_vio_depth"
"${cross}strip" --strip-unneeded -o "$out/bin/us3net_test" "$build/us3net_test"
rm -f "$out/bin/joint_depth_test"
cp "$sdk/scripts/c906-depth/plane.yaml" "$out/"
cp "$sdk/install/soc_sg2002_tidesense_arm64_sd/schurvins-gcc11-static/bin/"{schurvins_camera,fsin.sh} "$out/bin/"
cp "$sdk/scripts/schurvins/prepare-imu.sh" "$out/bin/"
cp "$sdk/scripts/schurvins/tidesense.yaml" "$out/calibration.yaml"
cp "$sdk/build/boards/cv181x/sg2002_tidesense_arm64_sd/sensor_cfg.ini" "$out/"
cp "$model" "$out/us3net.cvimodel"
cp "$here/run.sh" "$here/README.md" "$here/VALIDATION.md" "$here/receive.py" "$out/"
schur_package=schurvins-gcc11-native-dds
if [[ ${SCHUR_ROS_BACKEND:-native-dds} == none ]]; then schur_package=schurvins-gcc11-static; fi
cp -a "$(dirname "$out")/$schur_package/licenses/." "$out/licenses/"
package_depth_runtime "$out" "$out/bin/tidesense_vio_depth"
{
  printf 'MODE=vio-depth\nSOURCE=%s\n' "$(git -C "$sdk/SchurVINS" rev-parse HEAD)"
  printf '%s\n' "CAMERA=OV9281_640x400_FSIN_20Hz" "VIO=SchurVINS_A53" "DEPTH=US3NET_BF16_320x200"
  printf '%s\n' "IMU=SC7U22_200Hz_raw_si" "ROS_BACKEND=native-dds" "VIO_BUDGET=features120_seeds240_keyframes5_window4_detector_level0_FAST10" "CAMERA_CACHE_DEFAULT=1"
  for opt in HALFSAMPLE ZMSSD FAST10 ALIGN2D ALIGN2D_HESSIAN WARP_AFFINE; do
    key="SCHUR_OPT_${opt}_NEON";printf '%s=%s\n' "$key" "${!key:-ON}"
  done
  printf 'SCHUR_OPT_WARP_TAIL2=%s\n' "${SCHUR_OPT_WARP_TAIL2:-ON}"
} > "$out/BUILD-INFO"
(cd "$out" && sha256sum bin/* lib/* us3net.cvimodel plane.yaml native-env.sh run.sh calibration.yaml sensor_cfg.ini > SHA256SUMS)
tar -C "$(dirname "$out")" -cf "$out-a53.tar" "$(basename "$out")"
echo "$out-a53.tar"
