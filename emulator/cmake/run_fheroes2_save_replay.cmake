set(test_image "${WORK_DIRECTORY}/fheroes2-save-replay.img")
execute_process(
    COMMAND "${IMAGE_BUILDER}" "${test_image}" --heroes2-agg "${HEROES2_AGG}" --map "${MAP}"
    RESULT_VARIABLE image_result
    OUTPUT_QUIET
)
if(NOT image_result EQUAL 0)
    message(FATAL_ERROR "Could not create the fheroes2 replay disk: ${image_result}")
endif()

execute_process(
    COMMAND "${EMULATOR}" "${GUEST}" --disk "${test_image}" --disk-writeback
        --mhz 50 --turbo --max-instructions 3100000000 --input-replay "${SAVE_REPLAY}"
    RESULT_VARIABLE save_result
    OUTPUT_VARIABLE save_output
    ERROR_VARIABLE save_errors
    TIMEOUT 160
)
if(NOT save_result EQUAL 0 OR NOT save_output MATCHES "Selected MP2 world loaded.*Menu flow closed")
    message(FATAL_ERROR "Save replay failed (${save_result})\n${save_output}\n${save_errors}")
endif()

set(refreshed_image "${WORK_DIRECTORY}/fheroes2-save-replay-refreshed.img")
execute_process(
    COMMAND "${IMAGE_BUILDER}" --refresh-user-disk "${BASE_IMAGE}" "${test_image}" "${refreshed_image}"
    COMMAND_ERROR_IS_FATAL ANY
)

execute_process(
    COMMAND "${EMULATOR}" "${GUEST}" --disk "${refreshed_image}"
        --mhz 50 --turbo --max-instructions 2300000000 --input-replay "${LOAD_REPLAY}"
    RESULT_VARIABLE load_result
    OUTPUT_VARIABLE load_output
    ERROR_VARIABLE load_errors
    TIMEOUT 130
)
string(TOUPPER "${load_output}" normalized_load_output)
if(NOT load_result EQUAL 0 OR NOT normalized_load_output MATCHES "LOADED SAVE /FILES/SAVE/SLOT1[.]SAV.*LOADED SAVE /FILES/SAVE/SLOT1004[.]SAV.*LOADED SAVE /FILES/SAVE/QUICKSAV[.]SAV.*MENU FLOW CLOSED")
    message(FATAL_ERROR "Load replay failed (${load_result})\n${load_output}\n${load_errors}")
endif()
message(STATUS "Saved through the game UI and loaded slots 1 and 1004 and Quick Save after refreshing the disk assets.")
