# Explicit board test. Reuse the VIO binary's operator overrides, but do not
# link ROS, cameras or the estimator into the standalone test executable.
add_executable(us3net_consistency EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/test_consistency.cpp"
  "${SDK_ROOT}/scripts/vio-depth/us3net.cpp"
  $<TARGET_OBJECTS:us3_cpu_ops>)
target_compile_definitions(us3net_consistency PRIVATE TIDESENSE_US3NET_IO)
target_include_directories(us3net_consistency PRIVATE "${SDK_ROOT}/scripts/vio-depth")
target_compile_options(us3net_consistency PRIVATE -idirafter "${SCHUR_TPU_SDK}/include" -Wall -Wextra -Werror)
target_link_libraries(us3net_consistency PRIVATE depth_engine -Wl,--start-group
  "${SCHUR_TPU_SDK}/lib/libcviruntime-static.a" "${SCHUR_TPU_SDK}/lib/libcvikernel-static.a"
  "${SCHUR_TPU_SDK}/lib/libz.a" "${SDK_ROOT}/cvi_mpi/lib/libsys.a" -Wl,--end-group pthread dl rt m)
target_link_options(us3net_consistency PRIVATE -static -Wl,--gc-sections -s)
