#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
source "$TIDESENSE_SDK/scripts/schurvins/sources.lock"

# Only the small, musl OpenCV core goes into the recorder. OpenVINS uses
# a separate glibc/armhf prefix and OpenCV 4.
checkout_source() {
    local name=$1 url=$2 revision=$3 dir="$DATASET_NANO_DEPS/$1"
    if [[ ! -d "$dir/.git" ]]; then
        git init -q "$dir.tmp"
        git -C "$dir.tmp" fetch --depth=1 --no-tags "$url" "$revision"
        git -C "$dir.tmp" checkout --detach FETCH_HEAD
        mv -T "$dir.tmp" "$dir"
    fi
    if [[ $(git -C "$dir" rev-parse HEAD) != "$revision" ]]; then
        echo "Unexpected revision for $name in $dir" >&2
        exit 1
    fi
}
mkdir -p "$DATASET_NANO_DEPS" "$TIDESENSE_SDK/install/dataset-deps"
checkout_source yaml-cpp https://github.com/jbeder/yaml-cpp.git "$YAML_REV"
checkout_source "opencv-$OPENCV_VERSION" https://github.com/opencv/opencv.git 1eb1d4c3708f2bd95562cedd58d28461505c2d37
cd "$TIDESENSE_SDK/install/dataset-deps"
archive=zstd-1.5.7.tar.gz
if [[ ! -f "$archive" ]]; then
    curl -fL --retry 3 "https://github.com/facebook/zstd/releases/download/v1.5.7/$archive" -o "$archive.part"
    mv "$archive.part" "$archive"
fi
printf '%s  %s\n' eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 "$archive" | sha256sum -c -
[[ -f zstd-1.5.7/lib/zstd.h ]] || tar xf "$archive"
