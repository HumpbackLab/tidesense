#!/usr/bin/env bash
# Fetch only the projects in the Nano manifest and their pinned submodules.
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
cd "$TIDESENSE_SDK"
mkdir -p "$NANO_BUILD"/{host,home,tmp,logs,src}
export TMPDIR="$NANO_BUILD/tmp"
export PATH="$NANO_BUILD/host/usr/bin:/usr/sbin:/usr/bin:/sbin:/bin"
if ! command -v git-lfs >/dev/null; then
    (
        cd "$NANO_BUILD/host"
        apt-get download git-lfs
        dpkg-deb -x git-lfs_*.deb .
    )
fi
bash scripts/repo_clone.sh --gitclone scripts/nano.xml

test -d "$TIDE_CAM_DIR" && test ! -L "$TIDE_CAM_DIR" || {
    echo "Expected camera sources in $TIDE_CAM_DIR" >&2
    exit 1
}

# An interrupted submodule clone can have a valid HEAD but no index or files.
# Materialize missing files without overwriting any local edit.
git -C "$CV610_SDK_DIR" submodule foreach '
    if ! test -e "$(git rev-parse --git-path index)"; then
        git read-tree HEAD && git checkout-index --all
    fi
    test "$(git rev-parse HEAD)" = "$sha1" && test -f Makefile
'
git -C "$CV610_SDK_DIR" lfs install --local --skip-repo
git -C "$CV610_SDK_DIR" lfs pull
archive="$NANO_TOOLCHAIN-codesize.tgz"
printf '%s  %s\n' 16bd158a7a3f7c91f4555ecbdc51b35c2469e548ac8473ed2a00a32cbbc7f6a5 "$archive" | sha256sum -c -
if [[ ! -x "$NANO_BIN/arm-v01c02-linux-musleabi-gcc" ]]; then
    tar -xzf "$archive" -C "$CV610_SDK_DIR/prebuilts"
fi
export HOME="$NANO_BUILD/home" PYTHONNOUSERSITE=1
if [[ ! -x "$NANO_BUILD/venv/bin/python" ]]; then
    python3 -m venv "$NANO_BUILD/venv"
fi
"$NANO_BUILD/venv/bin/python" -m pip install --disable-pip-version-check pycryptodome==3.23.0 openpyxl==3.1.5
"$NANO_BIN/arm-v01c02-linux-musleabi-gcc" --version
arm-linux-gnueabihf-g++ --version
