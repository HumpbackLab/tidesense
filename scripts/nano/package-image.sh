#!/usr/bin/env bash
# Stage the shared ISP recorder in a separate rootfs, keeping SDK images intact.
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
sdk_image="$CV610_SDK_DIR/output/tidesense_nano/image"
board_pub="$CV610_SDK_DIR/boards/tidesense_nano/pub"
suffix=
if [[ $NANO_BUILD_MODE == debug ]]; then
    suffix=debug_
fi
base="$board_pub/rootfs_${suffix}musl_arm"
board_image="$board_pub/hi3516cv610_image_${suffix}musl"
for file in boot_image.bin nor_env.bin uImage nor_burn_table.xml; do
    if ! cmp -s "$board_image/$file" "$sdk_image/$file"; then
        echo "Run the Nano sdk build with NANO_BUILD_MODE=$NANO_BUILD_MODE before packaging" >&2
        exit 1
    fi
done
recorder="$NANO_BUILD/recorder/recorder"
stage=$(mktemp -d "$NANO_BUILD/tmp/image.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
image="$stage/image"
rootfs="$stage/rootfs"
mkdir -p "$image" "$rootfs"
cp -a "$base/." "$rootfs/"
cp "$sdk_image"/{boot_image.bin,nor_env.bin,uImage,nor_burn_table.xml} "$image/"
cmake --install "$recorder/tide_cam" --prefix "$stage/camera"
for dir in lib libexec share; do
    cp -a "$stage/camera/$dir/tidesense-nano" "$rootfs/usr/$dir/"
done
cross=arm-v01c02-linux-musleabi
install -m 0755 -s --strip-program="$cross-strip" "$recorder/tidesense_record" "$rootfs/usr/bin/"
libs="$rootfs/usr/lib/tidesense-nano"
for lib in ot_venc ot_jpege ot_chnl ot_rc; do
    install -m 0644 "$CV610_SDK_DIR/soc/libs/musl/lib$lib.so" "$libs/"
done
"$cross-strip" --strip-unneeded "$libs"/*.so
for elf in "$rootfs/usr/bin/tidesense_record" "$libs"/*.so; do
    for soname in $("$cross-readelf" -d "$elf" | awk '/NEEDED/ {gsub(/[][]/,"",$NF);print $NF}'); do
        if [[ ! -f "$libs/$soname" && ! -f "$rootfs/lib/$soname" && ! -f "$rootfs/usr/lib/$soname" ]]; then
            echo "$elf requires missing $soname" >&2
            exit 1
        fi
    done
done
for script in S89gyro S90rndis S92sshd; do
    test -x "$rootfs/etc/init.d/$script"
done
test -x "$rootfs/usr/libexec/tidesense-nano/load-mpp"
test -f "$libs/modules/ot_mipi_rx.ko"
release=$(<"$CV610_SDK_DIR/open_source/linux/linux-5.10.y/include/config/kernel.release")
for module in "$libs/modules/"*.ko; do
    "$cross-readelf" -p .modinfo "$module" | grep -F "vermagic=$release " >/dev/null || {
        echo "Kernel release mismatch in $module, expected $release" >&2
        exit 1
    }
done
if command -v qemu-arm >/dev/null; then
    qemu-arm -cpu cortex-a7 -L "$rootfs" "$rootfs/lib/ld-musl-arm.so.1" --list "$rootfs/usr/bin/tidesense_record"
fi
test -s "$rootfs/usr/share/tidesense-nano/ov9281-1280x800.regs"
fakeroot mkfs.jffs2 -U -d "$rootfs" -l -e 0x10000 -o "$image/rootfs_hi3516cv610_64k.jffs2"
cd "$image"
python3 - <<'PY'
from pathlib import Path
from xml.etree import ElementTree
end = 0
for part in ElementTree.parse('nor_burn_table.xml').getroot():
    start = int(part.attrib['Start'], 0)
    limit = int(part.attrib['Length'], 0)
    path = Path(part.attrib['SelectFile'])
    size = path.stat().st_size
    if start < end or not 0 < size <= limit:
        raise SystemExit(f'Invalid NOR partition for {path} at {start:#x}, size {size}, limit {limit}')
    print(f'{path} {size}/{limit} bytes')
    end = start + limit
PY
mkimage -l uImage
dumpimage -T flat_dt -p 0 -o "$stage/board.dtb" uImage
test "$(fdtget "$stage/board.dtb" / model)" = "TideSense Nano (Hi3516CV610)"
sha256sum boot_image.bin nor_env.bin uImage rootfs_hi3516cv610_64k.jffs2 nor_burn_table.xml > SHA256SUMS
mkdir -p "$NANO_BUILD/image"
cp -a "$image/." "$NANO_BUILD/image/"
tar -czf "$NANO_BUILD/tidesense-nano-nor.tar.gz" -C "$stage" image
cd "$NANO_BUILD"
sha256sum tidesense-nano-nor.tar.gz > tidesense-nano-nor.tar.gz.sha256
