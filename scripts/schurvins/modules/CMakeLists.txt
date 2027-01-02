set(SCHUR_TPU_SDK "${SDK_ROOT}/install/soc_sg2002_tidesense_arm64_sd/tpu_64bit/cvitek_tpu_sdk"
    CACHE PATH "CVITEK TPU runtime for the stereo depth module")
set(DEPTH_BUILD_ROS ON)
set(DEPTH_BUILD_APP OFF)
set(DEPTH_BUILD_TESTS OFF)
set(DEPTH_STEREOBM_ALL64 OFF)
add_subdirectory("${SDK_ROOT}/scripts/depth" depth EXCLUDE_FROM_ALL)
add_library(schur_depth STATIC control.cpp depth.cpp "${SDK_ROOT}/scripts/vio-depth/us3net.cpp")
target_compile_definitions(schur_depth PRIVATE TIDESENSE_US3NET_IO)
target_include_directories(schur_depth PRIVATE "${SDK_ROOT}/scripts/vio-depth")
target_compile_options(schur_depth PRIVATE -idirafter "${SCHUR_TPU_SDK}/include" -Wall -Wextra -Werror)
target_link_libraries(schur_depth PUBLIC depth_ros
  "${SCHUR_TPU_SDK}/lib/libcviruntime-static.a" "${SCHUR_TPU_SDK}/lib/libcvikernel-static.a"
  "${SCHUR_TPU_SDK}/lib/libz.a" pthread dl rt m)

include("${SDK_ROOT}/scripts/c906-us3net/consistency.cmake")
