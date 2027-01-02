# Link the two optional CPU function objects ahead of libcviruntime-static.
# The SDK archive stays untouched, including when running the legacy tools.
get_filename_component(_us3_host_dir "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
function(tidesense_c906_us3net target)
  get_filename_component(sdk "${_us3_host_dir}/../.." ABSOLUTE)
  set(common "${sdk}/cviruntime/src/common")
  if(NOT TARGET us3_cpu_ops)
    set(ops "${CMAKE_CURRENT_BINARY_DIR}/us3-ops")
    add_custom_command(
      OUTPUT "${ops}/interpolation.cpp" "${ops}/grid_sampler.cpp"
      COMMAND "${_us3_host_dir}/prepare-host.sh" "${ops}"
      DEPENDS "${_us3_host_dir}/prepare-host.sh" "${_us3_host_dir}/cpu-hooks.patch"
              "${common}/cpu_function/interpolation.cpp" "${common}/cpu_function/grid_sampler.cpp"
      VERBATIM)
    add_library(us3_cpu_ops OBJECT
      "${_us3_host_dir}/host.cpp" "${ops}/interpolation.cpp" "${ops}/grid_sampler.cpp")
    target_include_directories(us3_cpu_ops SYSTEM PRIVATE
      "${_us3_host_dir}" "${common}" "${sdk}/cviruntime/include"
      "${sdk}/cvi_mpi/include" "${sdk}/osdrv/interdrv/rtos_cmdqu")
    target_compile_definitions(us3_cpu_ops PRIVATE CVI_CPU_OFFLOAD)
    target_compile_options(us3_cpu_ops PRIVATE -fno-strict-aliasing)
  endif()
  target_sources(${target} PRIVATE $<TARGET_OBJECTS:us3_cpu_ops>)
  target_link_libraries(${target} PRIVATE "${sdk}/cvi_mpi/lib/libsys.a")
endfunction()
