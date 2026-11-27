if(NOT DEFINED SOURCE_IMAGE OR NOT DEFINED USER_IMAGE OR NOT DEFINED IMAGE_BUILDER)
    message(FATAL_ERROR "Missing source or user disk-image path")
endif()

if(NOT EXISTS "${SOURCE_IMAGE}")
    message(FATAL_ERROR "Base disk image does not exist: ${SOURCE_IMAGE}")
endif()

if(NOT EXISTS "${USER_IMAGE}")
    file(COPY_FILE "${SOURCE_IMAGE}" "${USER_IMAGE}")
    message(STATUS "Initialized persistent fheroes2 disk image: ${USER_IMAGE}")
else()
    set(updated_image "${USER_IMAGE}.new")
    execute_process(
        COMMAND "${IMAGE_BUILDER}" --refresh-user-disk "${SOURCE_IMAGE}" "${USER_IMAGE}" "${updated_image}"
        COMMAND_ERROR_IS_FATAL ANY
    )
    file(RENAME "${updated_image}" "${USER_IMAGE}")
    message(STATUS "Updated the fheroes2 assets while preserving the settings and saves")
endif()
