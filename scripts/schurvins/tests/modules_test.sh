#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
g++ -std=c++14 -Wall -Wextra -Werror -pthread -I. -I../depth -I../vio-depth \
  tests/modules_test.cpp modules/{control,depth}.cpp -o "$tmp/test" $(pkg-config --cflags --libs opencv4)
SCHUR_DEPTH_SOCKET="$tmp/control.sock" SCHUR_DEPTH=0 SCHUR_DEPTH_HZ=15 \
  SCHUR_DEPTH_PROFILE_CSV="$tmp/depth.csv" "$tmp/test"
test "$(wc -l < "$tmp/depth.csv")" -eq 4
