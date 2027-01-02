# Select the existing IP_SYSTEM mailbox hook without building TPU ownership
# or touching the TDMA/TIU registers in the firmware.
add_compile_definitions(TIDESENSE_C906_TPU_PROBE TIDESENSE_C906_US3NET)
