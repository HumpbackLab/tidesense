#!/usr/bin/env bash
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
sdk=$(realpath "${1:?Hi3516CV610 SDK directory required}")
work=$(realpath -m "${2:?Build directory required}")
jpeg=$(realpath "${3:?CV610 libjpeg-turbo build directory required}")
deps=${DATASET_NANO_DEPS:-$here/../../install/schurvins-build/deps}
jobs=${JOBS:-4}
cross=${CV610_CROSS:-arm-v01c02-linux-musleabi-}
export CC=${cross}gcc CXX=${cross}g++

common=(-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX="$work/stage" -DBUILD_SHARED_LIBS=OFF)
cmake -S "$deps/yaml-cpp" -B "$work/yaml" "${common[@]}" \
    -DYAML_CPP_BUILD_TESTS=OFF -DYAML_CPP_BUILD_TOOLS=OFF -DYAML_CPP_BUILD_CONTRIB=OFF
cmake --build "$work/yaml" -j"$jobs"
cmake --install "$work/yaml"

cmake -S "$deps/opencv-3.4.20" -B "$work/opencv" "${common[@]}" \
    -DBUILD_LIST=core -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF \
    -DBUILD_opencv_apps=OFF -DBUILD_JAVA=OFF -DBUILD_opencv_python2=OFF -DBUILD_opencv_python3=OFF \
    -DWITH_IPP=OFF -DWITH_ITT=OFF -DWITH_OPENCL=OFF -DWITH_LAPACK=OFF -DWITH_PROTOBUF=OFF \
    -DWITH_CAROTENE=OFF -DWITH_QUIRC=OFF -DWITH_TENGINE=OFF -DWITH_JPEG=OFF -DWITH_PNG=OFF \
    -DWITH_TIFF=OFF -DWITH_WEBP=OFF -DWITH_JASPER=OFF -DWITH_OPENEXR=OFF -DWITH_GTK=OFF \
    -DWITH_FFMPEG=OFF -DWITH_GSTREAMER=OFF
cmake --build "$work/opencv" -j"$jobs"
cmake --install "$work/opencv"
cmake --install "$jpeg" --prefix "$work/stage"

cmake -S "$here" -B "$work/recorder" "${common[@]}" -DDATASET_CV610_SDK="$sdk" \
    -DOpenCV_DIR="$work/stage/share/OpenCV" -Dyaml-cpp_DIR="$work/stage/lib/cmake/yaml-cpp" \
    -DJPEG_LIBRARY="$jpeg/libjpeg.a" -DJPEG_INCLUDE_DIR="$work/stage/include"
cmake --build "$work/recorder" -j"$jobs"
