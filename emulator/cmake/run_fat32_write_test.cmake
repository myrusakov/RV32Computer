if(NOT DEFINED EMULATOR OR NOT DEFINED ELF OR NOT DEFINED SOURCE_IMAGE OR NOT DEFINED WORK_IMAGE)
    message(FATAL_ERROR "Missing FAT32 write-test path")
endif()

file(COPY_FILE "${SOURCE_IMAGE}" "${WORK_IMAGE}" ONLY_IF_DIFFERENT)

execute_process(
    COMMAND "${EMULATOR}" "${ELF}" --disk "${WORK_IMAGE}" --disk-writeback --mhz unlimited
        --max-instructions 500000000
    RESULT_VARIABLE first_result
    OUTPUT_VARIABLE first_output
    ERROR_VARIABLE first_error
)
if(NOT first_result EQUAL 0 OR NOT first_output MATCHES "FAT32 create, multi-cluster write, replace and 1004 slots OK")
    message(FATAL_ERROR "First FAT32 write run failed:\n${first_output}\n${first_error}")
endif()

execute_process(
    COMMAND "${EMULATOR}" "${ELF}" --disk "${WORK_IMAGE}" --mhz unlimited --max-instructions 100000000
    RESULT_VARIABLE second_result
    OUTPUT_VARIABLE second_output
    ERROR_VARIABLE second_error
)
if(NOT second_result EQUAL 0 OR NOT second_output MATCHES "FAT32 persistent file and 1004 slots read OK")
    message(FATAL_ERROR "Second FAT32 persistence run failed:\n${second_output}\n${second_error}")
endif()

message(STATUS "FAT32 write and cross-process persistence OK")
