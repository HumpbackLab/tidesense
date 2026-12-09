# Built by recorder consumers after selecting the tide_cam camera backend.
add_library(tide_cam_recording STATIC recording.cpp)
add_library(tide_cam::recording ALIAS tide_cam_recording)
target_include_directories(tide_cam_recording PUBLIC include)
target_link_libraries(tide_cam_recording PUBLIC tide_cam::tide_cam yaml-cpp)
target_compile_options(tide_cam_recording PRIVATE -Wall -Wextra -Werror)

if(TIDE_CAM_BACKEND STREQUAL "CV610")
    target_sources(tide_cam_recording PRIVATE cv610/imu.cpp cv610/preview.cpp)
    if(NOT TIDE_CAM_CV610_ISP)
        target_compile_definitions(tide_cam_recording PRIVATE TIDE_CAM_CV610_RAW_PREVIEW)
    endif()
    target_compile_features(tide_cam_recording PRIVATE cxx_std_17)
    target_include_directories(tide_cam_recording SYSTEM PRIVATE
        "${TIDE_CAM_SDK_ROOT}/soc/include"
        "${TIDE_CAM_SDK_ROOT}/soc/config/gcc"
        "${TIDE_CAM_SDK_ROOT}/examples/mpp/common/sdk_init")
    foreach(_name IN ITEMS ot_venc ot_jpege ot_chnl ot_rc)
        target_link_libraries(tide_cam_recording PRIVATE
            "${TIDE_CAM_SDK_ROOT}/soc/libs/musl/lib${_name}.so")
    endforeach()
elseif(TIDE_CAM_BACKEND STREQUAL "SG2002")
    target_sources(tide_cam_recording PRIVATE sg2002/imu.cpp sg2002/live_imu.cpp sg2002/preview.cpp)
    target_include_directories(tide_cam_recording SYSTEM PRIVATE "${TIDE_CAM_SDK_ROOT}/cvi_mpi/include")
    target_compile_features(tide_cam_recording PRIVATE cxx_std_14)
else()
    message(FATAL_ERROR "Unsupported synchronized recording backend")
endif()
