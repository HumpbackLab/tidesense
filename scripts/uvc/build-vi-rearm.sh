#!/usr/bin/env bash
set -euo pipefail
sdk=$(cd "$(dirname "$0")/../.." && pwd)
kernel="$sdk/linux_5.10/build/sg2002_tidesense_arm64_sd"
patch_file="$sdk/tide_cam/patches/sg2002-raw-queue-rearm.patch"
out=${TIDESENSE_VI_REARM_OUT:-"$sdk/install/tidesense-vi-rearm"}
cross=${CROSS_COMPILE:-"$sdk/host-tools/gcc/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-"}
for file in "$kernel/Module.symvers" "$sdk/osdrv/interdrv/base/Module.symvers" \
            "$sdk/osdrv/interdrv/sys/Module.symvers" "$patch_file"; do
 [[ -f "$file" ]] || { echo "Missing $file; build the TideSense SDK first." >&2; exit 1; }
done
[[ -x "${cross}gcc" ]] || { echo "Missing cross compiler: ${cross}gcc" >&2; exit 1; }

# Build an isolated copy so applying the driver patch never overwrites local SDK work.
work=$(mktemp -d "${TMPDIR:-/tmp}/tidesense-vi-rearm.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/osdrv" "$out"
cp -a "$sdk/osdrv/interdrv" "$work/osdrv/"
patch --batch --forward -d "$work" -p1 < "$patch_file"
cd "$work/osdrv/interdrv/vi"
make -C "$sdk/linux_5.10" O="$kernel" M="$PWD" ARCH=arm64 CROSS_COMPILE="$cross" \
 CVIARCH=CV181X CVIARCH_L=cv181x -j"${JOBS:-4}" modules
install -m 644 cv181x_vi.ko "$out/cv181x_vi.ko"
echo "Built $out/cv181x_vi.ko"
