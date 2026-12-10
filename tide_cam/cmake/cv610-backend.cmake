if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|armv7l)$")
    message(FATAL_ERROR "CV610 requires ARM32 musl; use cmake/cv610-musl.cmake")
endif()

set(_nano "${TIDE_CAM_SDK_ROOT}/boards/tidesense_nano/preview")
set(_sdk_lib "${TIDE_CAM_SDK_ROOT}/soc/libs/musl")
if(NOT EXISTS "${_nano}/camera.c")
    message(FATAL_ERROR "TIDE_CAM_SDK_ROOT must point to the Hi3516CV610 checkout")
endif()
target_sources(tide_cam PRIVATE src/cv610/backend.c "${_nano}/camera.c" "${_nano}/camera_isp.c")
target_compile_definitions(tide_cam PRIVATE TIDE_CAM_DEFAULT_FREE_RUN)
target_include_directories(tide_cam PRIVATE "${_nano}")
target_include_directories(tide_cam SYSTEM PRIVATE
    "${TIDE_CAM_SDK_ROOT}/soc/include"
    "${TIDE_CAM_SDK_ROOT}/soc/config/gcc"
    "${TIDE_CAM_SDK_ROOT}/examples/mpp/common/sdk_init")

set(_mpi_archives)
foreach(_name IN ITEMS ss_mpi ss_mpi_sysbind ss_mpi_sysmem ss_mpi_ae ss_mpi_awb ss_mpi_isp
                      ot_mpi_isp dehaze extend_stats drc ldci bnr calcflicker ir_auto acs)
    list(APPEND _mpi_archives "${_sdk_lib}/lib${_name}.a")
endforeach()
set(_runtime)
foreach(_name IN ITEMS ot_osal ot_base ot_sys ot_vb ot_pm ot_vca ot_irq ot_vi ot_vpss ot_vgs ot_vpp ot_isp ot_sensor_i2c securec)
    list(APPEND _runtime "${_sdk_lib}/lib${_name}.so")
endforeach()
foreach(_lib IN LISTS _mpi_archives _runtime)
    if(NOT EXISTS "${_lib}")
        message(FATAL_ERROR "Missing CV610 MPP library ${_lib}")
    endif()
endforeach()
target_link_libraries(tide_cam PUBLIC
    -Wl,--start-group ${_mpi_archives} ${_runtime} -Wl,--end-group stdc++ m)
target_link_options(tide_cam INTERFACE "LINKER:-rpath-link,${_sdk_lib}")

set(_modules)
foreach(_name IN ITEMS sys_config ot_osal ot_mmz ot_base ot_user_irq ot_user_proc ot_sys ot_mipi_rx ot_user_irq_mmap)
    list(APPEND _modules "${TIDE_CAM_SDK_ROOT}/output/mpp/ko/${_name}.ko")
endforeach()
install(FILES ${_runtime} DESTINATION lib/tidesense-nano)
install(FILES ${_modules} DESTINATION lib/tidesense-nano/modules)
install(PROGRAMS "${_nano}/load-mpp" DESTINATION libexec/tidesense-nano)
install(FILES "${_nano}/ov9281-1280x800.regs" DESTINATION share/tidesense-nano)
