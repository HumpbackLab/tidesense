set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES TIDE_CAM_SDK_ROOT TIDE_CAM_CV610_CC)
set(TIDE_CAM_BACKEND CV610 CACHE STRING "Hardware backend")
set(TIDE_CAM_SDK_ROOT "$ENV{CV610_SDK_DIR}" CACHE PATH "Hi3516CV610 SDK root")

find_program(TIDE_CAM_CV610_CC NAMES arm-v01c02-linux-musleabi-gcc
    HINTS "${TIDE_CAM_SDK_ROOT}/prebuilts/gcc-10.3-arm-musl-x86-linux-26.06.1/arm-v01c02-linux-musleabi-gcc/bin")
if(NOT TIDE_CAM_CV610_CC)
    message(FATAL_ERROR "CV610 musl toolchain missing; source scripts/nano/env.sh or set TIDE_CAM_CV610_CC")
endif()
set(CMAKE_C_COMPILER "${TIDE_CAM_CV610_CC}")
