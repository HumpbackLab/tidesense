#!/usr/bin/env bash
# Compatibility build entry point. Live US3Net is a module of the native VIO package.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
export SCHUR_BUILD_DEPTH=ON
exec "$here/../schurvins/build.sh" "$@"
